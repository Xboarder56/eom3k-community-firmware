/**
 * Phone Link (doc/BLE.md): frames, Info, Live, Live writes, advertising, the lease, errors and
 * the command allow-list against test/ble_vectors/vectors.json, plus the bond store policy and
 * the pairing gate (src/util/phone_frame.c, phone_wire.c, phone_lease.c, phone_policy.c).
 *
 * Runs on the real cJSON compiled in test_config_rename.c. cJSON_GetObjectItem there is renamed
 * (test_config_schema.c has a stand-in of that name), so this file only uses the case-sensitive
 * lookup.
 */
#include "../../src/util/phone_frame.c"
#include "../../src/util/phone_lease.c"
#include "../../src/util/phone_policy.c"
#include "../../src/util/phone_wire.c"

#define __native_stub_cJSON_h
#include "../vendor/cjson/cJSON.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unity.h>

static cJSON* _vectors = NULL;

static cJSON* _v(const char* section) {
    if (_vectors == NULL) {
        // This file is test/test_native/test_phone_link.c; the vectors are in test/ble_vectors.
        const char* me = __FILE__;
        const char* cut = strstr(me, "test_native/test_phone_link.c");
        TEST_ASSERT_NOT_NULL(cut);
        char path[512];
        snprintf(path, sizeof(path), "%.*sble_vectors/vectors.json", (int)(cut - me), me);
        FILE* f = fopen(path, "rb");
        TEST_ASSERT_NOT_NULL_MESSAGE(f, path);
        fseek(f, 0, SEEK_END);
        long n = ftell(f);
        fseek(f, 0, SEEK_SET);
        char* buf = malloc((size_t)n + 1);
        TEST_ASSERT_NOT_NULL(buf);
        TEST_ASSERT_EQUAL((size_t)n, fread(buf, 1, (size_t)n, f));
        buf[n] = 0;
        fclose(f);
        _vectors = cJSON_Parse(buf);
        free(buf);
        TEST_ASSERT_NOT_NULL(_vectors);
    }
    cJSON* s = cJSON_GetObjectItemCaseSensitive(_vectors, section);
    TEST_ASSERT_NOT_NULL_MESSAGE(s, section);
    return s;
}

static cJSON* _get(const cJSON* o, const char* key) {
    return cJSON_GetObjectItemCaseSensitive(o, key);
}

static int _int(const cJSON* o, const char* key) {
    cJSON* i = _get(o, key);
    TEST_ASSERT_NOT_NULL_MESSAGE(i, key);
    return (int)i->valuedouble;
}

static const char* _str(const cJSON* o, const char* key) {
    cJSON* i = _get(o, key);
    TEST_ASSERT_TRUE_MESSAGE(cJSON_IsString(i), key);
    return i->valuestring;
}

static size_t _unhex(const char* hex, uint8_t* out, size_t cap) {
    size_t n = strlen(hex) / 2;
    TEST_ASSERT_TRUE(n <= cap);
    for (size_t i = 0; i < n; i++) {
        unsigned b;
        sscanf(hex + 2 * i, "%2x", &b);
        out[i] = (uint8_t)b;
    }
    return n;
}

static void _assert_hex(const char* hex, const uint8_t* got, size_t len, const char* what) {
    static uint8_t want[600];
    size_t n = _unhex(hex, want, sizeof(want));
    TEST_ASSERT_EQUAL_MESSAGE(n, len, what);
    TEST_ASSERT_EQUAL_HEX8_ARRAY_MESSAGE(want, got, n, what);
}

/* ---- Frames ---- */

void test_phone_frame_size(void) {
    TEST_ASSERT_EQUAL(20, phone_frame_size(23, true));
    TEST_ASSERT_EQUAL(253, phone_frame_size(256, true));
    TEST_ASSERT_EQUAL(512, phone_frame_size(517, true));
    TEST_ASSERT_EQUAL(244, phone_frame_size(256, false));
    TEST_ASSERT_EQUAL(20, phone_frame_size(23, false));
}

void test_phone_frame_encode_vectors(void) {
    cJSON* c;
    int cases = 0;
    cJSON_ArrayForEach(c, _get(_v("framing"), "encode")) {
        const char* name = _str(c, "name");
        bool inbound = strcmp(_str(c, "direction"), "in") == 0;
        size_t f = phone_frame_size((uint16_t)_int(c, "mtu"), inbound);
        const char* msg = _str(c, "message");
        uint8_t counter = (uint8_t)_int(c, "counterStart");
        phone_frame_tx_t tx;
        phone_frame_tx_begin(&tx, (const uint8_t*)msg, strlen(msg));
        cJSON* want;
        uint8_t frame[PHONE_FRAME_MAX_FRAME_IN];
        cJSON_ArrayForEach(want, _get(c, "frames")) {
            size_t n = phone_frame_tx_build(&tx, counter, f, frame);
            TEST_ASSERT_TRUE_MESSAGE(n > 0, name);
            // Built again before the commit: the same bytes (a frame the stack refused).
            uint8_t again[PHONE_FRAME_MAX_FRAME_IN];
            TEST_ASSERT_EQUAL(n, phone_frame_tx_build(&tx, counter, f, again));
            TEST_ASSERT_EQUAL_MEMORY(frame, again, n);
            _assert_hex(want->valuestring, frame, n, name);
            phone_frame_tx_commit(&tx, &counter, n);
        }
        TEST_ASSERT_TRUE_MESSAGE(phone_frame_tx_done(&tx), name);
        TEST_ASSERT_EQUAL_MESSAGE(0, phone_frame_tx_build(&tx, counter, f, frame), name);
        TEST_ASSERT_EQUAL_MESSAGE(_int(c, "counterNext"), counter, name);
        cases++;
    }
    TEST_ASSERT_TRUE(cases >= 10);
}

static const char* _out_name(phone_frame_out_t o) {
    switch (o) {
        case PHONE_FRAME_OUT_MESSAGE: return "message";
        case PHONE_FRAME_OUT_KEEPALIVE: return "keepalive";
        case PHONE_FRAME_OUT_FRAME_ERROR: return "ble_frame_error";
        case PHONE_FRAME_OUT_TOO_LARGE: return "frame_too_large";
        default: return "no_memory";
    }
}

void test_phone_frame_decode_vectors(void) {
    cJSON* c;
    int cases = 0;
    cJSON_ArrayForEach(c, _get(_v("framing"), "decode")) {
        const char* name = _str(c, "name");
        size_t max = (size_t)_int(c, "maxMessage");
        phone_frame_rx_t rx = PHONE_FRAME_RX_INIT;
        uint32_t now = 1000;
        cJSON* step;
        cJSON_ArrayForEach(step, _get(c, "steps")) {
            phone_frame_result_t r;
            memset(&r, 0, sizeof(r));
            cJSON* w = _get(step, "write");
            if (w) {
                static uint8_t data[PHONE_FRAME_MAX_FRAME_IN];
                size_t n = _unhex(w->valuestring, data, sizeof(data));
                phone_frame_rx_write(&rx, data, n, now, max, &r);
            } else {
                now += (uint32_t)_int(step, "waitMs");
                if (phone_frame_rx_poll(&rx, now)) r.out[r.count++] = PHONE_FRAME_OUT_FRAME_ERROR;
            }
            cJSON* outs = _get(step, "out");
            TEST_ASSERT_EQUAL_MESSAGE(cJSON_GetArraySize(outs), r.count, name);
            for (int i = 0; i < r.count; i++) {
                cJSON* o = cJSON_GetArrayItem(outs, i);
                cJSON* m = _get(o, "message");
                cJSON* e = _get(o, "error");
                if (m) {
                    TEST_ASSERT_EQUAL_STRING_MESSAGE("message", _out_name(r.out[i]), name);
                    TEST_ASSERT_EQUAL_MESSAGE(strlen(m->valuestring), r.message_len, name);
                    TEST_ASSERT_EQUAL_STRING_MESSAGE(m->valuestring, (char*)r.message, name);
                } else if (e) {
                    TEST_ASSERT_EQUAL_STRING_MESSAGE(e->valuestring, _out_name(r.out[i]), name);
                } else {
                    TEST_ASSERT_TRUE_MESSAGE(cJSON_IsTrue(_get(o, "keepalive")), name);
                    TEST_ASSERT_EQUAL_STRING_MESSAGE("keepalive", _out_name(r.out[i]), name);
                }
            }
            free(r.message);
        }
        phone_frame_rx_reset(&rx);
        cases++;
    }
    TEST_ASSERT_TRUE(cases >= 15);
}

void test_phone_frame_round_trip_every_mtu(void) {
    static uint8_t msg[PHONE_FRAME_MAX_MESSAGE_IN];
    for (size_t i = 0; i < sizeof(msg); i++) msg[i] = (uint8_t)('a' + i % 26);
    for (uint16_t mtu = 23; mtu <= 260; mtu += 7) {
        size_t f = phone_frame_size(mtu, true);
        phone_frame_tx_t tx;
        phone_frame_rx_t rx = PHONE_FRAME_RX_INIT;
        uint8_t counter = 60; // runs across the wrap
        phone_frame_tx_begin(&tx, msg, sizeof(msg));
        phone_frame_result_t r = { 0 };
        uint8_t frame[PHONE_FRAME_MAX_FRAME_IN];
        while (!phone_frame_tx_done(&tx)) {
            size_t n = phone_frame_tx_build(&tx, counter, f, frame);
            phone_frame_tx_commit(&tx, &counter, n);
            phone_frame_rx_write(&rx, frame, n, 0, PHONE_FRAME_MAX_MESSAGE_IN, &r);
        }
        TEST_ASSERT_EQUAL(1, r.count);
        TEST_ASSERT_EQUAL(PHONE_FRAME_OUT_MESSAGE, r.out[0]);
        TEST_ASSERT_EQUAL_MEMORY(msg, r.message, sizeof(msg));
        TEST_ASSERT_FALSE(phone_frame_rx_busy(&rx));
        free(r.message);
    }
}

void test_phone_frame_reset_frees_a_message_in_progress(void) {
    phone_frame_rx_t rx = PHONE_FRAME_RX_INIT;
    const uint8_t first[] = { 0x80, 0x14, 0x00, '{' };
    phone_frame_result_t r;
    phone_frame_rx_write(&rx, first, sizeof(first), 0, 2048, &r);
    TEST_ASSERT_TRUE(phone_frame_rx_busy(&rx));
    phone_frame_rx_reset(&rx);
    TEST_ASSERT_FALSE(phone_frame_rx_busy(&rx));
    // A continuation after the reset is ignored, as after a drop (rule 3.1).
    const uint8_t next[] = { 0x41, '}' };
    phone_frame_rx_write(&rx, next, sizeof(next), 0, 2048, &r);
    TEST_ASSERT_EQUAL(0, r.count);
}

/* ---- Info, Live, Live writes, advertising ---- */

void test_phone_info_vectors(void) {
    cJSON* c;
    cJSON_ArrayForEach(c, _v("info")) {
        cJSON* fl = _get(c, "fields");
        uint8_t out[PHONE_INFO_LEN];
        phone_wire_info(out, (uint16_t)_int(fl, "mtu"), (uint32_t)_int(fl, "leaseMs"), (uint8_t)_int(fl, "linkState"));
        _assert_hex(_str(c, "hex"), out, sizeof(out), _str(c, "name"));
    }
}

static uint8_t _run_mode(const char* s) {
    if (strcmp(s, "automatic") == 0) return PHONE_LIVE_RUN_AUTOMATIC;
    if (strcmp(s, "plugin") == 0) return PHONE_LIVE_RUN_PLUGIN;
    TEST_ASSERT_EQUAL_STRING("manual", s);
    return PHONE_LIVE_RUN_MANUAL;
}

static uint8_t _ctl(const char* s) {
    if (strcmp(s, "cooldown") == 0) return PHONE_LIVE_CTL_COOLDOWN;
    if (strcmp(s, "resuming") == 0) return PHONE_LIVE_CTL_RESUMING;
    TEST_ASSERT_EQUAL_STRING("running", s);
    return PHONE_LIVE_CTL_RUNNING;
}

void test_phone_live_vectors(void) {
    static const struct {
        const char* name;
        uint8_t bit;
    } FLAGS[] = {
        { "stopLatched", PHONE_LIVE_F_STOP_LATCHED },   { "phoneDrives", PHONE_LIVE_F_PHONE_DRIVES },
        { "recording", PHONE_LIVE_F_RECORDING },         { "locked", PHONE_LIVE_F_LOCKED },
        { "rhythmic", PHONE_LIVE_F_RHYTHMIC },           { "broadcastDropped", PHONE_LIVE_F_BROADCAST_DROPPED },
        { "linkStop", PHONE_LIVE_F_LINK_STOP },          { "sensorFault", PHONE_LIVE_F_SENSOR_FAULT },
    };
    cJSON* c;
    int cases = 0;
    cJSON_ArrayForEach(c, _v("live")) {
        cJSON* rd = _get(c, "reading");
        phone_live_t r = { 0 };
        r.seq = (uint32_t)_get(rd, "seq")->valuedouble;
        r.sample_ms = (uint64_t)_get(rd, "sampleMs")->valuedouble;
        r.pressure = _int(rd, "pressure");
        r.arousal = _int(rd, "arousal");
        r.threshold = _int(rd, "threshold");
        r.motor = _int(rd, "motor");
        r.run_mode = _run_mode(_str(rd, "runMode"));
        r.ctl = _ctl(_str(rd, "ctl"));
        r.denials = (uint32_t)_get(rd, "denials")->valuedouble;
        r.ctl_left_ms = (uint32_t)_get(rd, "ctlLeftMs")->valuedouble;
        cJSON* f;
        cJSON_ArrayForEach(f, _get(rd, "flags")) {
            bool known = false;
            for (size_t i = 0; i < sizeof(FLAGS) / sizeof(FLAGS[0]); i++) {
                if (strcmp(FLAGS[i].name, f->string) == 0) {
                    known = true;
                    if (cJSON_IsTrue(f)) r.flags |= FLAGS[i].bit;
                }
            }
            TEST_ASSERT_TRUE_MESSAGE(known, f->string);
        }
        uint8_t out[PHONE_LIVE_LEN];
        phone_wire_live(out, &r);
        _assert_hex(_str(c, "hex"), out, sizeof(out), _str(c, "name"));
        cases++;
    }
    TEST_ASSERT_TRUE(cases >= 5);
}

void test_phone_live_write_vectors(void) {
    cJSON* c;
    cJSON_ArrayForEach(c, _v("liveWrite")) {
        uint8_t data[8];
        size_t n = _unhex(_str(c, "write"), data, sizeof(data));
        uint8_t rate = 0;
        int rc = phone_wire_live_write(data, n, &rate);
        cJSON* err = _get(c, "attError");
        if (err) {
            TEST_ASSERT_EQUAL_MESSAGE((int)strtol(err->valuestring, NULL, 16), rc, _str(c, "write"));
        } else {
            cJSON* res = _get(c, "result");
            TEST_ASSERT_EQUAL(0, rc);
            TEST_ASSERT_EQUAL(_int(res, "rateHz"), rate);
            TEST_ASSERT_EQUAL(PHONE_LIVE_FORMAT, _int(res, "format"));
        }
    }
}

void test_phone_advertising_vectors(void) {
    cJSON* adv = _v("advertising");
    uint8_t out[31];
    size_t n = phone_wire_adv_data(out);
    TEST_ASSERT_TRUE(n <= 31);
    _assert_hex(_str(adv, "advData"), out, n, "advData");
    cJSON* c;
    cJSON_ArrayForEach(c, _get(adv, "scanResponse")) {
        n = phone_wire_scan_response(_str(c, "name"), out);
        TEST_ASSERT_TRUE(n <= 31);
        _assert_hex(_str(c, "hex"), out, n, _str(c, "name"));
    }
}

void test_phone_uuids_match_the_vectors(void) {
    static const struct {
        const char* key;
        uint16_t id;
    } U[] = { { "service", 1 }, { "info", 2 }, { "rx", 3 }, { "tx", 4 }, { "stop", 5 }, { "live", 6 } };
    for (size_t i = 0; i < sizeof(U) / sizeof(U[0]); i++) {
        uint8_t le[16];
        phone_wire_uuid(U[i].id, le);
        char text[37];
        // Text form: most significant byte first, dashes after 4, 6, 8 and 10 bytes.
        char* p = text;
        for (int b = 15; b >= 0; b--) {
            p += sprintf(p, "%02x", le[b]);
            if (b == 12 || b == 10 || b == 8 || b == 6) *p++ = '-';
        }
        *p = 0;
        TEST_ASSERT_EQUAL_STRING(_str(_v("uuids"), U[i].key), text);
    }
}

/* ---- Lease ---- */

void test_phone_lease_vectors(void) {
    cJSON* c;
    int cases = 0;
    cJSON_ArrayForEach(c, _v("lease")) {
        const char* name = _str(c, "name");
        uint32_t lease = phone_lease_ms(_int(c, "leaseMs"));
        phone_lease_t l;
        phone_lease_connect(&l, 0);
        phone_motor_t motor = { .manual = true }; // the device's counters, as orgasm_control keeps them
        cJSON* events = _get(c, "events");
        int last_t = 0;
        cJSON* e;
        cJSON_ArrayForEach(e, events) last_t = _int(e, "t");

        long stop_at = -1;
        int next = 0;
        int n = cJSON_GetArraySize(events);
        // One millisecond at a time: the events of that time, then the 250 ms check on its grid.
        for (uint32_t now = 0; now <= (uint32_t)last_t + 15000 && stop_at < 0; now++) {
            while (next < n && _int(cJSON_GetArrayItem(events, next), "t") == (int)now) {
                e = cJSON_GetArrayItem(events, next++);
                const char* ev = _str(e, "ev");
                if (strcmp(ev, "phoneSetMotor") == 0) {
                    phone_lease_write(&l, now);
                    motor.manual = true;
                    motor.speeds++;
                    phone_lease_phone_motor(&l, _int(e, "speed"), &motor);
                } else if (strcmp(ev, "phoneSetMode") == 0) {
                    phone_lease_write(&l, now);
                    motor.manual = strcmp(_str(e, "mode"), "manual") == 0;
                    phone_lease_phone_mode(&l, motor.manual);
                } else if (strcmp(ev, "write") == 0) {
                    phone_lease_write(&l, now);
                } else if (strcmp(ev, "linkLost") == 0) {
                    if (phone_lease_link_lost(&l)) stop_at = now;
                } else if (strcmp(ev, "deviceSetMotor") == 0 || strcmp(ev, "otherSetMotor") == 0) {
                    motor.speeds++;
                } else if (strcmp(ev, "deviceSetMode") == 0) {
                    motor.manual = strcmp(_str(e, "mode"), "manual") == 0;
                } else if (strcmp(ev, "stop") == 0) {
                    motor.stops++;
                } else {
                    TEST_ASSERT_EQUAL_STRING("deviceInput", ev); // the lease is not told
                }
            }
            phone_lease_seen(&l, &motor); // the main loop's pass
            if (stop_at < 0 && now % PHONE_LEASE_TICK_MS == 0 && phone_lease_tick(&l, now, lease)) {
                stop_at = now;
            }
        }
        cJSON* ex = _get(c, "expect");
        if (cJSON_IsTrue(_get(ex, "stop"))) {
            TEST_ASSERT_EQUAL_STRING("link", _str(ex, "source"));
            TEST_ASSERT_TRUE_MESSAGE(stop_at >= _int(ex, "notBeforeMs"), name);
            TEST_ASSERT_TRUE_MESSAGE(stop_at <= _int(ex, "notAfterMs"), name);
        } else {
            TEST_ASSERT_EQUAL_MESSAGE(-1, stop_at, name);
        }
        cases++;
    }
    TEST_ASSERT_TRUE(cases >= 8);
}

void test_phone_lease_time_is_held_to_its_range(void) {
    TEST_ASSERT_EQUAL(2000, phone_lease_ms(0));
    TEST_ASSERT_EQUAL(2000, phone_lease_ms(-5));
    TEST_ASSERT_EQUAL(3000, phone_lease_ms(3000));
    TEST_ASSERT_EQUAL(10000, phone_lease_ms(60000));
}

void test_phone_lease_not_connected_never_stops(void) {
    phone_lease_t l = { 0 };
    phone_lease_phone_motor(&l, 200, &(phone_motor_t){ .manual = true });
    TEST_ASSERT_FALSE(l.drives);
    TEST_ASSERT_FALSE(phone_lease_tick(&l, 100000, 3000));
    TEST_ASSERT_FALSE(phone_lease_link_lost(&l));
}

// The counters are read before the lease is compared with them. A setMotor of the phone that came in
// between, from automatic mode here, must keep its lease: without it the motor runs on when the
// phone is gone.
void test_phone_lease_old_counters_do_not_end_a_new_setmotor(void) {
    phone_lease_t l;
    phone_lease_connect(&l, 0);
    phone_motor_t before = { .manual = false, .stops = 4, .speeds = 7 };
    phone_motor_t after = { .manual = true, .stops = 5, .speeds = 8 };
    phone_lease_phone_motor(&l, 200, &after);
    phone_lease_seen(&l, &before);
    TEST_ASSERT_TRUE(l.drives);
    before.speeds = 0xFFFFFFFF; // the counter wraps
    after.speeds = 0;
    phone_lease_phone_motor(&l, 200, &after);
    phone_lease_seen(&l, &before);
    TEST_ASSERT_TRUE(l.drives);
    phone_lease_seen(&l, &after);
    TEST_ASSERT_TRUE(l.drives);
    // Anything after it ends it: a mode, a stop, a speed.
    phone_motor_t mode = after, stop = after, speed = after;
    mode.manual = false;
    stop.stops++;
    speed.speeds++;
    const phone_motor_t* each[] = { &mode, &stop, &speed };
    for (size_t i = 0; i < 3; i++) {
        phone_lease_phone_motor(&l, 200, &after);
        phone_lease_seen(&l, each[i]);
        TEST_ASSERT_FALSE(l.drives);
        TEST_ASSERT_FALSE(phone_lease_link_lost(&(phone_lease_t){ .connected = true, .drives = l.drives }));
    }
}

void test_phone_lease_stops_once(void) {
    phone_lease_t l;
    phone_lease_connect(&l, 0);
    phone_lease_phone_motor(&l, 10, &(phone_motor_t){ .manual = true });
    TEST_ASSERT_TRUE(phone_lease_tick(&l, 3000, 3000));
    TEST_ASSERT_FALSE(phone_lease_tick(&l, 3250, 3000));
    TEST_ASSERT_FALSE(phone_lease_link_lost(&l));
}

/* ---- Errors, commands, access ---- */

void test_phone_error_texts_match_the_vectors(void) {
    static const struct {
        const char* code;
        const char* json;
    } E[] = {
        { "ble_frame_error", PHONE_ERR_FRAME }, { "frame_too_large", PHONE_ERR_TOO_LARGE },
        { "ble_busy", PHONE_ERR_BUSY },         { "reply_too_large", PHONE_ERR_REPLY_TOO_LARGE },
        { "no_memory", PHONE_ERR_NO_MEMORY },   { "stopped", PHONE_ERR_STOPPED },
    };
    cJSON* c;
    int seen = 0;
    cJSON_ArrayForEach(c, _v("errors")) {
        for (size_t i = 0; i < sizeof(E) / sizeof(E[0]); i++) {
            if (strcmp(E[i].code, _str(c, "code")) == 0) {
                TEST_ASSERT_EQUAL_STRING(_str(c, "json"), E[i].json);
                seen++;
            }
        }
    }
    TEST_ASSERT_EQUAL(6, seen);
    // The not_over_ble texts, from the commands vectors.
    cJSON_ArrayForEach(c, _v("commands")) {
        const char* reply = _str(c, "reply");
        if (strstr(reply, PHONE_ERR_NOT_OVER_BLE_CODE)) {
            TEST_ASSERT_NOT_NULL(strstr(reply, "\"error\":\"" PHONE_ERR_NOT_OVER_BLE_TEXT "\""));
        }
    }
}

void test_phone_command_allow_list(void) {
    cJSON* c;
    cJSON_ArrayForEach(c, _v("commands")) {
        cJSON* req = cJSON_Parse(_str(c, "request"));
        TEST_ASSERT_NOT_NULL(req);
        const char* cmd = req->child->string;
        bool refused = strstr(_str(c, "reply"), PHONE_ERR_NOT_OVER_BLE_CODE) != NULL;
        if (refused) TEST_ASSERT_FALSE_MESSAGE(phone_policy_command_allowed(cmd), cmd);
        cJSON_Delete(req);
    }
    static const char* const YES[] = { "stop", "info", "getState", "time", "setTime", "setMotor", "setMode",
        "streamEvents", "streamReadings", "resetDenials", "mark", "calibrate", "recordingStart",
        "recordingStop", "logList", "configList", "configSet", "configSave", "configSchema", "pluginList",
        "pluginConfig", "pluginConfigSet", "pluginEvent", "getDevices", "getSDStatus", "getWiFiStatus",
        "clientList", "setLock", "restart", "serialCmd", "phoneName" };
    for (size_t i = 0; i < sizeof(YES) / sizeof(YES[0]); i++) {
        TEST_ASSERT_TRUE_MESSAGE(phone_policy_command_allowed(YES[i]), YES[i]);
    }
    static const char* const NO[] = { "logGet", "pluginInstall", "pluginRemove", "panicTest", "fooBar", "", "Stop",
        "firmwareInfo", "firmwareOnline", "firmwareUpload" };
    for (size_t i = 0; i < sizeof(NO) / sizeof(NO[0]); i++) {
        TEST_ASSERT_FALSE_MESSAGE(phone_policy_command_allowed(NO[i]), NO[i]);
    }
    TEST_ASSERT_FALSE(phone_policy_command_allowed(NULL));
}

void test_phone_stop_access_vectors(void) {
    cJSON* c;
    cJSON_ArrayForEach(c, _v("stop")) {
        cJSON* ls = _get(c, "linkState");
        uint8_t state = ls ? (uint8_t)ls->valuedouble : PHONE_LINK_ALLOWED;
        cJSON* err = _get(c, "attError");
        int want = cJSON_IsString(err) ? (int)strtol(err->valuestring, NULL, 16) : 0;
        TEST_ASSERT_EQUAL_MESSAGE(want, phone_policy_write_access(state), _str(c, "name"));
        TEST_ASSERT_EQUAL_STRING(want ? "none" : "stop", _str(c, "effect"));
    }
    TEST_ASSERT_EQUAL(0x81, phone_policy_write_access(PHONE_LINK_REFUSED));
}

/* ---- Bond store policy ---- */

void test_phone_store_full_refuses_phones_and_trims_for_toys(void) {
    TEST_ASSERT_EQUAL(PHONE_FULL_REFUSE, phone_policy_store_full(PHONE_ROLE_PERIPHERAL));
    TEST_ASSERT_EQUAL(PHONE_FULL_REFUSE, phone_policy_store_full(PHONE_ROLE_NONE));
    TEST_ASSERT_EQUAL(PHONE_FULL_TRIM_TOY, phone_policy_store_full(PHONE_ROLE_CENTRAL));
}

void test_phone_toy_trim_picks_the_oldest_unconnected_toy(void) {
    // Store order: toy A, phone, toy B, toy C, phone.
    bool is_phone[] = { false, true, false, false, true };
    bool connected[] = { false, false, false, false, false };
    // Before a fourth toy pairs: three toy bonds is the share, nothing to make room for yet...
    TEST_ASSERT_EQUAL(-1, phone_policy_toy_trim(5, is_phone, connected, 3));
    // ...but before a new toy's pairing, the caller keeps 2 so the new one is the third.
    TEST_ASSERT_EQUAL(0, phone_policy_toy_trim(5, is_phone, connected, 2));
    connected[0] = true;
    TEST_ASSERT_EQUAL(2, phone_policy_toy_trim(5, is_phone, connected, 2));
    connected[2] = connected[3] = true;
    TEST_ASSERT_EQUAL(-1, phone_policy_toy_trim(5, is_phone, connected, 2));
}

void test_phone_toy_trim_never_picks_a_phone(void) {
    bool is_phone[] = { true, true, false, false, false, false };
    bool connected[] = { false, false, true, false, false, false };
    // Four toy bonds (after a toy that encrypted by itself), keep 3: the oldest unconnected toy.
    TEST_ASSERT_EQUAL(3, phone_policy_toy_trim(6, is_phone, connected, 3));
    bool all_phones[] = { true, true };
    bool none[] = { false, false };
    TEST_ASSERT_EQUAL(-1, phone_policy_toy_trim(2, all_phones, none, 0));
    TEST_ASSERT_EQUAL(-1, phone_policy_toy_trim(0, NULL, NULL, 0));
}

/* ---- Pairing gate ---- */

void test_phone_gate_connect(void) {
    TEST_ASSERT_TRUE(phone_policy_connect_ok(true, false));
    TEST_ASSERT_TRUE(phone_policy_connect_ok(false, true));
    TEST_ASSERT_FALSE(phone_policy_connect_ok(false, false));
}

void test_phone_gate_security_timer(void) {
    TEST_ASSERT_FALSE(phone_policy_security_expired(false, false, 1000, 10999));
    TEST_ASSERT_TRUE(phone_policy_security_expired(false, false, 1000, 11000));
    TEST_ASSERT_FALSE(phone_policy_security_expired(true, false, 1000, 60000));
    // While the window is open the link waits for the window to close.
    TEST_ASSERT_FALSE(phone_policy_security_expired(false, true, 1000, 59000));
    // Wraps of the millisecond clock.
    TEST_ASSERT_TRUE(phone_policy_security_expired(false, false, 0xFFFFF000u, 0x2000u + 10000u));
}

void test_phone_gate_after_encryption(void) {
    phone_gate_in_t ok = { .encrypted = true, .key_size = 16, .bonded = true, .sc = true,
                           .had_bond = true, .on_list = true };
    TEST_ASSERT_EQUAL(PHONE_LINK_ALLOWED, phone_policy_after_encryption(&ok));

    // A new bond: waiting only with the window open and nobody else waiting.
    phone_gate_in_t fresh = ok;
    fresh.had_bond = false;
    fresh.on_list = false;
    TEST_ASSERT_EQUAL(PHONE_LINK_REFUSED, phone_policy_after_encryption(&fresh));
    fresh.window_open = true;
    TEST_ASSERT_EQUAL(PHONE_LINK_WAITING, phone_policy_after_encryption(&fresh));
    fresh.other_waiting = true;
    TEST_ASSERT_EQUAL(PHONE_LINK_REFUSED, phone_policy_after_encryption(&fresh));

    // An old bond that is on no list gives no rights: refused, and with the window open asked about like a
    // new one. (It was refused then too: a computer whose bond was left over could never pair again.)
    phone_gate_in_t left_over = ok;
    left_over.on_list = false;
    TEST_ASSERT_EQUAL(PHONE_LINK_REFUSED, phone_policy_after_encryption(&left_over));
    left_over.window_open = true;
    TEST_ASSERT_EQUAL(PHONE_LINK_WAITING, phone_policy_after_encryption(&left_over));
    left_over.other_waiting = true;
    TEST_ASSERT_EQUAL(PHONE_LINK_REFUSED, phone_policy_after_encryption(&left_over));

    // Weak links are refused whatever the list says.
    phone_gate_in_t weak = ok;
    weak.sc = false;
    TEST_ASSERT_EQUAL(PHONE_LINK_REFUSED, phone_policy_after_encryption(&weak));
    weak = ok;
    weak.key_size = 7;
    TEST_ASSERT_EQUAL(PHONE_LINK_REFUSED, phone_policy_after_encryption(&weak));
    weak = ok;
    weak.bonded = false;
    TEST_ASSERT_EQUAL(PHONE_LINK_REFUSED, phone_policy_after_encryption(&weak));
    weak = ok;
    weak.encrypted = false;
    TEST_ASSERT_EQUAL(PHONE_LINK_REFUSED, phone_policy_after_encryption(&weak));
}

void test_phone_gate_repeat_pairing(void) {
    // An old bond may be replaced only with Pair a Phone open, and never a listed phone's.
    TEST_ASSERT_TRUE(phone_policy_repeat_pairing_ok(true, false, false));
    TEST_ASSERT_FALSE(phone_policy_repeat_pairing_ok(false, false, false));
    TEST_ASSERT_FALSE(phone_policy_repeat_pairing_ok(true, true, false));
    TEST_ASSERT_FALSE(phone_policy_repeat_pairing_ok(false, true, false));
    // Encrypted: "Allow this phone?" may be on the screen, about the bond this link has.
    TEST_ASSERT_FALSE(phone_policy_repeat_pairing_ok(true, false, true));
}

void test_phone_gate_refuses_a_new_pairing_with_a_listed_identity(void) {
    // A device with no bond at CONNECT pairs during the window and hands out the identity of a
    // phone on the list: refused, never asked about, window open or not.
    phone_gate_in_t spoof = { .encrypted = true, .key_size = 16, .bonded = true, .sc = true,
                              .had_bond = false, .on_list = true, .window_open = true };
    TEST_ASSERT_EQUAL(PHONE_LINK_REFUSED, phone_policy_after_encryption(&spoof));
    spoof.window_open = false;
    TEST_ASSERT_EQUAL(PHONE_LINK_REFUSED, phone_policy_after_encryption(&spoof));

    // Its bond is deleted only if it created one; the listed phone's own bond is never touched.
    TEST_ASSERT_FALSE(phone_policy_delete_bond(false, false)); // its write was refused
    TEST_ASSERT_TRUE(phone_policy_delete_bond(true, false));   // made one, not allowed
    TEST_ASSERT_FALSE(phone_policy_delete_bond(true, true));   // allowed with the knob
    TEST_ASSERT_FALSE(phone_policy_delete_bond(false, true));  // a listed phone that came back
}

void test_phone_store_guard(void) {
    // A first pairing writes its keys.
    TEST_ASSERT_TRUE(phone_policy_store_write_ok(false, false, false));
    // Never over an existing record: a device that pairs and hands out a stored identity (a
    // phone's or a toy's) keeps nothing of its own, and the other device's keys stay.
    TEST_ASSERT_FALSE(phone_policy_store_write_ok(true, false, false));
    // Never for a listed phone's identity, record or not. This covers a device that advertises
    // as a toy with a listed phone's address: the toy path (central role) deletes and re-pairs,
    // and even with the record gone the write is refused.
    TEST_ASSERT_FALSE(phone_policy_store_write_ok(false, true, false));
    TEST_ASSERT_FALSE(phone_policy_store_write_ok(true, true, false));
    // A turned-away connection writes nothing (13.2 rule 7).
    TEST_ASSERT_FALSE(phone_policy_store_write_ok(false, false, true));
    TEST_ASSERT_FALSE(phone_policy_store_write_ok(true, false, true));
}

void test_phone_store_delete_guard(void) {
    // A listed phone's bond is never deleted by the store (a toy's repeat pairing, a toy whose key
    // the peer refused, the toy trim): Forget takes it off the list first.
    TEST_ASSERT_FALSE(phone_policy_store_delete_ok(true));
    TEST_ASSERT_TRUE(phone_policy_store_delete_ok(false));
}

void test_phone_addr_eq(void) {
    phone_addr_t a = { 0, { 1, 2, 3, 4, 5, 6 } };
    phone_addr_t b = a;
    TEST_ASSERT_TRUE(phone_addr_eq(&a, &b));
    b.type = 1;
    TEST_ASSERT_FALSE(phone_addr_eq(&a, &b));
    b = a;
    b.val[5] = 7;
    TEST_ASSERT_FALSE(phone_addr_eq(&a, &b));
}

static void _name_is(const char* want, const char* raw) {
    char out[PHONE_NAME_MAX + 1];
    memset(out, 'x', sizeof(out));
    size_t n = phone_policy_name(raw, out);
    TEST_ASSERT_EQUAL_STRING(want, out);
    TEST_ASSERT_EQUAL(strlen(want), n);
}

void test_phone_name_plain(void) {
    _name_is("Mac", "Mac");
    _name_is("Windows PC", "Windows PC");
    _name_is("Pixel 8", "  Pixel 8 ");
    _name_is("moto g(60)", "moto  g(60)");
}

void test_phone_name_untrusted(void) {
    _name_is("", NULL);
    _name_is("", "");
    _name_is("", " \t\r\n ");
    _name_is("", "\xe6\x89\x8b\xe6\x9c\xba");
    _name_is("Two lines", "Two\nlines");
    // The menu draws a first byte below 0x10 as a check box.
    _name_is("Mac", "\x07Mac\x7f\x1b");
    _name_is("%s%n", "%s%n");
}

void test_phone_name_is_cut(void) {
#define N30 "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123"
    _name_is(N30 "45", N30 "45");
    _name_is(N30 "45", N30 "456789");
    // Not cut right after a space, nor inside a character.
    _name_is(N30 "4", N30 "4 56");
    _name_is(N30 " 5", N30 " 56");
    _name_is(N30 "\xc3\xa9", N30 "\xc3\xa9z");
    _name_is(N30 "4", N30 "4\xc3\xa9");
}

void test_phone_name_utf8(void) {
    // Typographic apostrophe, quotes and dashes; a no-break space.
    _name_is("Kim's MacBook Pro", "Kim\xe2\x80\x99s MacBook Pro");
    _name_is("\"Den\" - Mac", "\xe2\x80\x9c" "Den\xe2\x80\x9d \xe2\x80\x93 Mac");
    _name_is("MacBook de Kim", "MacBook\xc2\xa0" "de\xe2\x80\xaf" "Kim");
    // The font has Western European letters; a combining accent, an emoji and Japanese go.
    _name_is("Zo\xc3\xab", "Zo\xc3\xab");
    _name_is("Zoe", "Zoe\xcc\x88");
    _name_is("Kitchen", "\xf0\x9f\x93\xb1 Kitchen \xe5\x8f\xb0\xe6\x89\x80");
    // Not UTF-8, cut inside a character, an overlong form, a control character of U+0080 to U+009F.
    _name_is("Mac", "M\xff" "ac\xe2\x80");
    _name_is("Mac", "Mac\xc3");
    _name_is("Mac", "Mac\xc0\xaf\xc2\x85");
}

void test_phone_name_generic(void) {
    TEST_ASSERT_TRUE(phone_policy_name_generic("Android"));
    TEST_ASSERT_TRUE(phone_policy_name_generic("iPhone"));
    TEST_ASSERT_TRUE(phone_policy_name_generic("IPAD"));
    TEST_ASSERT_FALSE(phone_policy_name_generic(""));
    TEST_ASSERT_FALSE(phone_policy_name_generic("iPhon"));
    TEST_ASSERT_FALSE(phone_policy_name_generic("Kim's iPhone"));
    TEST_ASSERT_FALSE(phone_policy_name_generic("iPhone 2"));
}

void test_phone_name_order(void) {
    phone_name_t n = { 0 };
    // The page's name first, then the one read.
    TEST_ASSERT_TRUE(phone_name_take(&n, 7, "Mac", false));
    TEST_ASSERT_FALSE(phone_name_take(&n, 7, "Mac", false));
    TEST_ASSERT_TRUE(phone_name_take(&n, 7, "Kitchen Mac", true));
    TEST_ASSERT_FALSE(phone_name_take(&n, 7, "Kitchen Mac", true));
    // The page's never replaces it, nor does an empty or generic answer.
    TEST_ASSERT_FALSE(phone_name_take(&n, 7, "Mac", false));
    TEST_ASSERT_FALSE(phone_name_take(&n, 7, "", false));
    TEST_ASSERT_FALSE(phone_name_take(&n, 7, "", true));
    TEST_ASSERT_FALSE(phone_name_take(&n, 7, "iPhone", true));
    TEST_ASSERT_EQUAL_STRING("Kitchen Mac", phone_name_of(&n, 7));
    // Renamed on the phone.
    TEST_ASSERT_TRUE(phone_name_take(&n, 7, "Den Mac", true));
    TEST_ASSERT_EQUAL_STRING("Den Mac", phone_name_of(&n, 7));
    // The same text read after the page said it counts as read.
    memset(&n, 0, sizeof(n));
    TEST_ASSERT_TRUE(phone_name_take(&n, 7, "Pixel 8", false));
    TEST_ASSERT_TRUE(phone_name_take(&n, 7, "Pixel 8", true));
    TEST_ASSERT_FALSE(phone_name_take(&n, 7, "Other", false));
}

void test_phone_name_belongs_to_its_entry(void) {
    phone_name_t n = { 0 };
    TEST_ASSERT_TRUE(phone_name_take(&n, 7, "Kitchen Mac", true));
    TEST_ASSERT_TRUE(phone_name_keep(&n, 7));
    // Another phone in its place, paired since.
    TEST_ASSERT_EQUAL_STRING("", phone_name_of(&n, 8));
    TEST_ASSERT_FALSE(phone_name_keep(&n, 8));
    TEST_ASSERT_TRUE(phone_name_take(&n, 8, "Pixel 8", false));
    TEST_ASSERT_EQUAL_STRING("Pixel 8", phone_name_of(&n, 8));
}

void test_phone_name_is_not_asked_for_without_end(void) {
    phone_name_t n = { 0 };
    TEST_ASSERT_TRUE(phone_name_may_ask(&n, 7));
    // Two links in a row that ended with the question open.
    TEST_ASSERT_TRUE(phone_name_asked(&n, 7, PHONE_ASK_LINK_LOST));
    TEST_ASSERT_TRUE(phone_name_may_ask(&n, 7));
    TEST_ASSERT_TRUE(phone_name_asked(&n, 7, PHONE_ASK_ANSWERED));
    TEST_ASSERT_FALSE(phone_name_asked(&n, 7, PHONE_ASK_ANSWERED));
    phone_name_asked(&n, 7, PHONE_ASK_LINK_LOST);
    phone_name_asked(&n, 7, PHONE_ASK_LINK_LOST);
    TEST_ASSERT_FALSE(phone_name_may_ask(&n, 7));
    // Kept, also without a name; gone with the pairing.
    TEST_ASSERT_TRUE(phone_name_keep(&n, 7));
    TEST_ASSERT_TRUE(phone_name_may_ask(&n, 8));
    // A time-out has already cost the link: once is enough. The page's name still counts.
    TEST_ASSERT_TRUE(phone_name_asked(&n, 8, PHONE_ASK_TIMEOUT));
    TEST_ASSERT_FALSE(phone_name_may_ask(&n, 8));
    TEST_ASSERT_TRUE(phone_name_take(&n, 8, "Mac", false));
    TEST_ASSERT_FALSE(phone_name_may_ask(&n, 8));
}
