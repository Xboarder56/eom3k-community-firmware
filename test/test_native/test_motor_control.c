/**
 * Who has the motor: the control code (src/orgasm_control.c, the file itself) with the motor's
 * module and its timer (test_motor_output.c). What a plugin's pulses may do and what ends them, with
 * the motor off; and a plugin on another task that takes the motor in the middle of a control step.
 */
// Headers that need the display and the web server's library: what the control code uses of them.
#define __ui__ui_h
#define __websocket_handler_h
static void ui_redraw_all(void) {}
// The clock, the events and "no update runs" are this file's. The others are names that
// test_detection.c has too.
#define esp_timer_get_time control_test_time
#define event_manager_dispatch control_test_event
#define update_mode_active control_test_updating
#define orgasm_control_get_tick_seconds control_test_tick_seconds
#define orgasm_control_get_detector_gate_base control_test_gate_base
#define orgasm_control_get_cal_scale_permille control_test_cal_scale
#define orgasm_control_get_output_mode control_test_mode
#define orgasm_control_get_motor_speed control_test_speed

#include "../../src/orgasm_control.c"
#include "../../src/util/running_average.c"

// The report of a stop (src/system/stop_report.c) with it, and what that asks of others.
#define __api_index_h
#define __calibration_h
static bool client_set_0, button_ended; // a setMotor 0 or the STOP button ended a session
static bool api_edging_take_remote_stop(void) { bool was = client_set_0; client_set_0 = false; return was; }
static bool ui_take_stop_button(void) { bool was = button_ended; button_ended = false; return was; }
static void calibration_stop_motor(void) {}
#include "../../src/system/stop_report.c"

#include <unity.h>

int64_t motor_test_clock(void);
void motor_test_run_us(int64_t us);
void motor_test_late_callback(void);
uint8_t motor_test_out(void);

// What another task does while the control code works: called at the control code's next look at
// the clock, which in automatic mode's step comes between its look at the mode and its new speed.
static void (*meanwhile)(void);

int64_t control_test_time(void) {
    void (*action)(void) = meanwhile;
    meanwhile = NULL;
    if (action != NULL) action();
    return motor_test_clock();
}

static int told;  // speed_change: what the toys have
static int tells; // how often
static int sessions, last_session = -1; // session_start
static int rounds, rounds_after_pause; // round_start
static uint8_t round_out;              // the motor when it came
static void (*on_round)(void);
static int alive_calls, alive_speed, alive_tells; // accessory_driver_alive: the last one's speed, and tells then
static uint32_t alive_ms;
static bool release_asked; // accessory_driver_release, for the next report
static int releases;       // 0s reported with it
static int modes, last_mode = -1;  // mode_set
static int user_stops; // user_stop
static const char* stopped_by_whom;
static void (*on_event)(const char* event, int arg); // a plugin that hears of a stop
void control_test_event(const char* event, EVENT_HANDLER_ARG_TYPE ptr, int arg) {
    if (on_event != NULL) on_event(event, arg);
    if (event == EVT_USER_STOP) {
        user_stops++;
        stopped_by_whom = ptr;
        return;
    }
    if (event == EVT_MODE_SET) {
        modes++;
        last_mode = arg;
        return;
    }
    if (event == EVT_SESSION_START) {
        sessions++;
        last_session = arg;
        return;
    }
    if (event == EVT_ROUND_START) {
        rounds++;
        rounds_after_pause += arg;
        round_out = motor_test_out();
        if (on_round != NULL) on_round();
        return;
    }
    if (event != EVT_SPEED_CHANGE) return;
    told = arg;
    tells++;
    if (arg == 0 && release_asked) releases++;
    release_asked = false;
}

void accessory_driver_alive(uint8_t speed, uint32_t now_ms) {
    alive_calls++;
    alive_speed = speed;
    alive_ms = now_ms;
    alive_tells = tells;
}

void accessory_driver_release(void) {
    release_asked = true;
}

// Not under test here.
const vibration_mode_controller_t DepletionController = { 0 }, EnhancementController = { 0 };
uint16_t eom_hal_get_pressure_reading(void) {
    return 1000;
}
bool control_test_updating(void) {
    return false;
}
bool control_lock_is_locked(void) {
    return false;
}
void config_enqueue_save(long save_at_ms) {}
void data_logger_tick(unsigned long tick_ms) {}
void data_logger_step_begins(void) {}
void data_logger_start_recording(void) {}
void data_logger_stop_recording(void) {}
bool data_logger_is_recording(void) {
    return false;
}

static int a, b; // two plugins: their holders

static void steps(int n) {
    for (int i = 0; i < n; i++) {
        motor_test_run_us(28000);
        orgasm_control_tick();
    }
}

static config_t saved;
static void begin(void) {
    saved = Config;
    Config.motor_min_speed = 200;
    Config.motor_max_speed = 200;
    Config.motor_ramp_time_s = 30;
    Config.vibration_mode = RampStop;
    Config.sensitivity_threshold = 600;
    Config.update_frequency_hz = 50;
    Config.pressure_smoothing = 5;
    Config.cooldown_delay_ms = 5000;
    Config.cooldown_random_ms = 0;
    Config.arousal_holdoff_ms = 0;
    static bool ready;
    if (!ready) orgasm_control_init();
    ready = true;
    meanwhile = NULL;
    orgasm_control_stop();
    steps(2);
    orgasm_control_user_input(STOP_INPUT_BUTTON, 0); // ends the stop
    orgasm_control_set_output_mode(OC_MANUAL_CONTROL);
    orgasm_control_set_motor_speed(0);
    output_state.control_state = OC_STATE_RUNNING; // no pause left from the test before
    steps(2);
    orgasm_control_take_stop_cause();
    TEST_ASSERT_EQUAL_UINT8(0, motor_test_out());
}
static void done(void) {
    orgasm_control_stop();
    steps(1);
    orgasm_control_user_input(STOP_INPUT_BUTTON, 0);
    Config = saved;
    TEST_ASSERT_EQUAL_UINT8(0, motor_test_out());
}

static void automatic(void) {
    orgasm_control_set_output_mode(OC_AUTOMAITC_CONTROL);
    steps(5);
    TEST_ASSERT_EQUAL_UINT8(200, motor_output_speed());
}
static bool pulses_of(const void* holder) {
    return orgasm_control_set_motor_pulse(holder == &a ? "a" : "b", holder, 100, 50);
}
static const char* pulsed_by(void) {
    static char name[40];
    orgasm_control_get_pulse_owner(name, sizeof(name));
    return name;
}
// To a moment of the beat, 0 to 599 ms after it began.
static void to_moment(int ms) {
    for (int i = 0; i < 700 && motor_test_out() > 0; i++) motor_test_run_us(1000);
    for (int i = 0; i < 700 && motor_test_out() == 0; i++) motor_test_run_us(1000);
    TEST_ASSERT_EQUAL_UINT8(200, motor_test_out());
    motor_test_run_us(ms * 1000);
}
// Off now, whatever comes late, and for good. No pulses are left.
static void check_off(void) {
    TEST_ASSERT_EQUAL_UINT8(0, motor_test_out());
    TEST_ASSERT_EQUAL_UINT8(0, motor_output_speed());
    TEST_ASSERT_EQUAL_INT(0, motor_output_pulse().bpm);
    TEST_ASSERT_EQUAL_STRING("", pulsed_by());
    for (int i = 0; i < 40; i++) {
        motor_test_late_callback();
        TEST_ASSERT_EQUAL_UINT8(0, motor_test_out());
        steps(1);
        TEST_ASSERT_EQUAL_UINT8(0, motor_test_out());
    }
    TEST_ASSERT_EQUAL_INT(0, told);
}

void test_motor_control_who_may_pulse(void) {
    begin();
    TEST_ASSERT_FALSE(pulses_of(&a)); // manual mode
    TEST_ASSERT_FALSE(orgasm_control_set_motor_pulse("?", NULL, 100, 50));
    automatic();
    TEST_ASSERT_TRUE(pulses_of(&a)); // automatic mode: any plugin, the last one counts
    TEST_ASSERT_EQUAL_STRING("a", pulsed_by());
    TEST_ASSERT_TRUE(pulses_of(&b));
    TEST_ASSERT_EQUAL_STRING("b", pulsed_by());
    TEST_ASSERT_TRUE(orgasm_control_pulsed_by("B")); // names as in "enabled"
    TEST_ASSERT_FALSE(orgasm_control_pulsed_by("a"));
    TEST_ASSERT_TRUE(orgasm_control_request_plugin_control("b", &b));
    TEST_ASSERT_FALSE(pulses_of(&a)); // plugin mode: the one that has the motor
    TEST_ASSERT_TRUE(pulses_of(&b));
    orgasm_control_stop();
    TEST_ASSERT_FALSE(pulses_of(&b)); // after a stop none
    TEST_ASSERT_FALSE(pulses_of(&a));
    check_off();
    done();
}

void test_motor_control_every_stop_ends_pulses(void) {
    for (int way = 0; way < 7; way++) {
        for (int ms = 0; ms < 600; ms += 97) {
            begin();
            automatic();
            pulses_of(&a);
            to_moment(ms);
            switch (way) {
            case 0: orgasm_control_stop(); break;
            case 1: orgasm_control_stop_for(OC_STOP_WATCHDOG); break;
            case 2: orgasm_control_stop_for(OC_STOP_PHONE_LOST); break;
            case 3: orgasm_control_stop_for(OC_STOP_BUTTON); break; // the device's STOP button
            case 4: orgasm_control_set_output_mode(OC_MANUAL_CONTROL); break; // the MANUAL button
            case 5: orgasm_control_stop_before_wait(); break;                 // a menu that waits
            case 6: orgasm_control_plugin_gone(&a); break;
            }
            check_off();
            // The next speed is steady.
            orgasm_control_user_input(STOP_INPUT_KNOB, 1);
            orgasm_control_set_motor_speed(90);
            for (int i = 0; i < 40; i++) {
                steps(1);
                TEST_ASSERT_EQUAL_UINT8(90, motor_test_out());
            }
            done();
        }
    }
}

void test_motor_control_manual_mode_keeps_a_steady_speed(void) {
    begin();
    automatic();
    orgasm_control_set_output_mode(OC_MANUAL_CONTROL); // no pulses: as always
    TEST_ASSERT_EQUAL_UINT8(200, motor_test_out());
    // A plugin that gives the motor back: at the speed it set last, 0 if it pulsed.
    orgasm_control_request_plugin_control("a", &a);
    orgasm_control_set_motor_speed_direct(&a, 120);
    TEST_ASSERT_TRUE(orgasm_control_release_plugin_control(&a));
    TEST_ASSERT_EQUAL_UINT8(120, motor_test_out());
    orgasm_control_request_plugin_control("a", &a);
    TEST_ASSERT_TRUE(pulses_of(&a));
    steps(30);
    TEST_ASSERT_TRUE(orgasm_control_release_plugin_control(&a));
    check_off();
    done();
}

void test_motor_control_another_plugin_takes_a_pulsed_motor(void) {
    begin();
    automatic();
    pulses_of(&a);
    to_moment(20);
    // The one that pulses it may take it, and keeps its pulses.
    TEST_ASSERT_TRUE(orgasm_control_request_plugin_control("a", &a));
    TEST_ASSERT_EQUAL_INT(100, motor_output_pulse().bpm);
    TEST_ASSERT_EQUAL_UINT8(200, motor_output_speed());
    // Another one: off, until that one sets a speed.
    TEST_ASSERT_TRUE(orgasm_control_request_plugin_control("b", &b));
    check_off();
    TEST_ASSERT_EQUAL_INT(OC_PLUGIN_SPEED_OK, orgasm_control_set_motor_speed_direct(&b, 70));
    steps(1);
    TEST_ASSERT_EQUAL_UINT8(70, motor_test_out());
    done();
}

void test_motor_control_a_pulsing_plugin_that_fails(void) {
    begin();
    automatic();
    pulses_of(&a);
    for (int i = 0; i < 100; i++) { // 2.8 s: others' errors do not count, and its own not yet
        orgasm_control_plugin_error(&b);
        if (i % 2) orgasm_control_plugin_error(&a);
        steps(1);
    }
    TEST_ASSERT_EQUAL_INT(100, motor_output_pulse().bpm);
    int more = 0;
    while (motor_output_pulse().bpm != 0 && more++ < 200) {
        orgasm_control_plugin_error(&a);
        steps(1);
    }
    TEST_ASSERT_INT_WITHIN(20, 80, more); // 5 s in all
    TEST_ASSERT_EQUAL_INT(OC_STOP_PLUGIN_ERRORS, orgasm_control_take_stop_cause());
    check_off();
    done();
}

void test_motor_control_a_plugin_ends_its_pulses(void) {
    begin();
    automatic();
    pulses_of(&a);
    to_moment(20);
    orgasm_control_end_motor_pulse(&b); // not its own
    TEST_ASSERT_EQUAL_INT(100, motor_output_pulse().bpm);
    orgasm_control_end_motor_pulse(&a);
    for (int i = 0; i < 40; i++) {
        steps(1);
        TEST_ASSERT_EQUAL_UINT8(200, motor_test_out()); // steady: it said so itself
    }
    TEST_ASSERT_EQUAL_STRING("", pulsed_by());
    done();
}

void test_motor_control_toys_get_the_average(void) {
    begin();
    automatic();
    TEST_ASSERT_EQUAL_INT(200, told);
    pulses_of(&a);
    steps(1);
    TEST_ASSERT_EQUAL_INT(100, told);
    TEST_ASSERT_EQUAL_UINT8(200, motor_output_speed());
    tells = 0;
    steps(400); // 18 beats
    TEST_ASSERT_EQUAL_INT(0, tells);
    Config.motor_min_speed = 20; // a scale does not go below it
    orgasm_control_set_motor_scale("a", &a, 50);
    steps(1);
    TEST_ASSERT_EQUAL_INT(50, told);
    TEST_ASSERT_EQUAL_INT(1, tells);
    done();
}

// ---- another task in the middle of the control step ----

static void b_takes_it(void) {
    TEST_ASSERT_TRUE(orgasm_control_request_plugin_control("b", &b));
}
static void b_stops_it(void) {
    b_takes_it();
    TEST_ASSERT_EQUAL_INT(OC_PLUGIN_SPEED_OK, orgasm_control_set_motor_speed_direct(&b, 0));
}
static void client_sets_plugin_mode(void) {
    orgasm_control_set_output_mode(OC_PLUGIN_CONTROL); // no plugin has the motor: off
}

void test_motor_control_a_plugins_stop_in_a_control_step_counts(void) {
    void (*const others[])(void) = { b_stops_it, client_sets_plugin_mode };
    for (int state = 0; state < 3; state++) {
        for (int other = 0; other < 2; other++) {
            begin();
            automatic();
            if (state > 0) { // the pause after a denial, over at this step
                output_state.control_state = OC_STATE_COOLDOWN;
                output_state.cooldown_jitter_ms = 0;
                output_state.cooldown_start_ms = (unsigned long)(motor_test_clock() / 1000);
                steps(1);
                TEST_ASSERT_EQUAL_UINT8(0, motor_test_out());
                output_state.cooldown_start_ms -= 6000;
            }
            if (state == 2) { // and automatic mode is started then, on this task
                orgasm_control_set_output_mode(OC_MANUAL_CONTROL);
                meanwhile = others[other];
                orgasm_control_set_output_mode(OC_AUTOMAITC_CONTROL);
            } else {
                motor_test_run_us(28000);
                meanwhile = others[other];
                orgasm_control_updateMotorSpeed();
            }
            TEST_ASSERT_NULL(meanwhile); // it was in the middle
            steps(1);
            TEST_ASSERT_EQUAL_UINT8(0, motor_test_out());
            // Given back: at 0, in manual mode, and nothing starts it again.
            if (other == 0) TEST_ASSERT_TRUE(orgasm_control_release_plugin_control(&b));
            check_off();
            done();
        }
    }
}

void test_motor_control_session_start(void) {
    begin();
    sessions = 0;
    orgasm_control_start_session(false);
    TEST_ASSERT_EQUAL_INT(OC_AUTOMAITC_CONTROL, orgasm_control_get_output_mode());
    TEST_ASSERT_EQUAL_INT(1, sessions);
    TEST_ASSERT_EQUAL_INT(0, last_session);
    steps(5);
    orgasm_control_start_session(true);
    TEST_ASSERT_EQUAL_INT_MESSAGE(1, sessions, "on already");

    // A plugin's rest and its own start: no session of a person's.
    TEST_ASSERT_TRUE(orgasm_control_request_plugin_control("a", &a));
    steps(2);
    TEST_ASSERT_TRUE(orgasm_control_start_automatic_control());
    steps(2);
    TEST_ASSERT_EQUAL_INT_MESSAGE(1, sessions, "a plugin starts automatic mode");

    // From a plugin's turn, by a person.
    TEST_ASSERT_TRUE(orgasm_control_request_plugin_control("a", &a));
    orgasm_control_start_session(true);
    TEST_ASSERT_EQUAL_INT_MESSAGE(2, sessions, "a person ends a plugin's turn with AUTO");
    TEST_ASSERT_EQUAL_INT(1, last_session);
    orgasm_control_set_output_mode(OC_MANUAL_CONTROL);
    TEST_ASSERT_TRUE(orgasm_control_start_automatic_control());
    TEST_ASSERT_EQUAL_INT_MESSAGE(2, sessions, "a plugin starts it from manual mode");
    done();
}

// Signs of life to a wired accessory come from every control step, in each mode, with the speed that is
// reported, and before it: the accessory's watch is on when its motor starts.
void test_motor_control_accessory_alive(void) {
    begin();
    uint32_t before_ms = alive_ms;
    int calls = alive_calls, reports = tells;
    orgasm_control_set_motor_speed(90);
    steps(1);
    TEST_ASSERT_EQUAL_INT(calls + 1, alive_calls);
    TEST_ASSERT_EQUAL_INT(90, alive_speed);
    TEST_ASSERT_EQUAL_INT(reports + 1, tells);
    TEST_ASSERT_EQUAL_INT_MESSAGE(reports, alive_tells, "before the speed");
    TEST_ASSERT_EQUAL_UINT32(before_ms + 28, alive_ms);
    steps(100); // nothing new to report
    TEST_ASSERT_EQUAL_INT(calls + 101, alive_calls);
    TEST_ASSERT_EQUAL_INT(90, alive_speed);

    orgasm_control_stop();
    steps(1);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, alive_speed, "STOP");
    orgasm_control_user_input(STOP_INPUT_BUTTON, 0);

    orgasm_control_start_session(false);
    calls = alive_calls;
    steps(50);
    TEST_ASSERT_EQUAL_INT_MESSAGE(calls + 50, alive_calls, "automatic mode");
    TEST_ASSERT_EQUAL_INT(told, alive_speed);
    TEST_ASSERT_TRUE(told > 0);

    TEST_ASSERT_TRUE(orgasm_control_request_plugin_control("a", &a));
    TEST_ASSERT_EQUAL_INT(OC_PLUGIN_SPEED_OK, orgasm_control_set_motor_speed_direct(&a, 70));
    calls = alive_calls;
    steps(50);
    TEST_ASSERT_EQUAL_INT_MESSAGE(calls + 50, alive_calls, "a plugin has the motor");
    TEST_ASSERT_EQUAL_INT(70, alive_speed);
    done();
}

// A wired accessory that stopped by itself when its cable was out takes speeds again only after a stop or
// a 0 set by hand: not after the 0 of an edge, nor after a plugin's that gives the motor back and starts
// automatic mode later.
void test_motor_control_accessory_release(void) {
    begin();
    orgasm_control_start_session(false);
    steps(50);
    TEST_ASSERT_TRUE(told > 0);
    releases = 0;
    output_state.control_state = OC_STATE_COOLDOWN; // as an edge leaves it
    output_state.cooldown_start_ms = motor_test_clock() / 1000;
    output_state.motor_speed = 0;
    steps(10);
    TEST_ASSERT_EQUAL_INT(0, told);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, releases, "an edge");

    // 0 and the motor back in one handler, then its own start.
    TEST_ASSERT_TRUE(orgasm_control_request_plugin_control("a", &a));
    TEST_ASSERT_EQUAL_INT(OC_PLUGIN_SPEED_OK, orgasm_control_set_motor_speed_direct(&a, 90));
    steps(3);
    TEST_ASSERT_EQUAL_INT(90, told);
    TEST_ASSERT_EQUAL_INT(OC_PLUGIN_SPEED_OK, orgasm_control_set_motor_speed_direct(&a, 0));
    TEST_ASSERT_TRUE(orgasm_control_release_plugin_control(&a));
    steps(3);
    TEST_ASSERT_EQUAL_INT(0, told);
    TEST_ASSERT_TRUE(orgasm_control_start_automatic_control());
    steps(50);
    TEST_ASSERT_TRUE(told > 0);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, releases, "a plugin");

    orgasm_control_stop();
    steps(1);
    TEST_ASSERT_EQUAL_INT_MESSAGE(1, releases, "STOP");
    orgasm_control_stop(); // off already: pressed again, sent again
    steps(1);
    TEST_ASSERT_EQUAL_INT_MESSAGE(2, releases, "STOP again");
    orgasm_control_user_input(STOP_INPUT_BUTTON, 0);
    orgasm_control_set_motor_speed(80);
    steps(2);
    orgasm_control_set_motor_speed(0);
    steps(2);
    TEST_ASSERT_EQUAL_INT_MESSAGE(3, releases, "the knob");
    orgasm_control_set_motor_speed(80);
    steps(2);
    orgasm_control_stop_before_wait();
    TEST_ASSERT_EQUAL_INT_MESSAGE(4, releases, "a menu that waits");
    done();
}

static void check_rounds(int all, int after_pause, const char* when) {
    TEST_ASSERT_EQUAL_INT_MESSAGE(all, rounds, when);
    TEST_ASSERT_EQUAL_INT_MESSAGE(after_pause, rounds_after_pause, when);
}
// As a denial leaves it.
static void pause_begins(void) {
    output_state.control_state = OC_STATE_COOLDOWN;
    output_state.cooldown_start_ms = motor_test_clock() / 1000;
    output_state.cooldown_jitter_ms = 0;
    output_state.motor_speed = 0;
    motor_output_lock();
    motor_output_set(0);
    motor_output_unlock();
}
void test_motor_control_round_start(void) {
    begin();
    on_round = NULL;
    rounds = rounds_after_pause = 0;
    orgasm_control_set_motor_speed(120);
    steps(10);
    check_rounds(0, 0, "manual mode");
    orgasm_control_set_output_mode(OC_AUTOMAITC_CONTROL);
    check_rounds(0, 0, "before the control step");
    steps(1);
    check_rounds(1, 0, "automatic mode on");
    TEST_ASSERT_EQUAL_UINT8(200, round_out); // the motor runs when it comes
    steps(50);
    orgasm_control_set_output_mode(OC_AUTOMAITC_CONTROL);
    steps(5);
    check_rounds(1, 0, "once, also when automatic mode is set again");

    pause_begins();
    steps(100); // 2.8 s of 5
    check_rounds(1, 0, "in the pause");
    steps(100);
    check_rounds(2, 1, "the pause is over");
    TEST_ASSERT_EQUAL_UINT8(200, round_out);

    pause_begins();
    steps(20);
    orgasm_control_set_output_mode(OC_MANUAL_CONTROL);
    steps(5);
    orgasm_control_set_output_mode(OC_AUTOMAITC_CONTROL);
    steps(20);
    check_rounds(2, 1, "MANUAL and AUTO in a pause: it goes on");
    steps(200);
    check_rounds(3, 2, "and ends");

    // Stopped, or taken by a plugin, before the control step: no round.
    orgasm_control_set_output_mode(OC_MANUAL_CONTROL);
    orgasm_control_set_output_mode(OC_AUTOMAITC_CONTROL);
    orgasm_control_stop();
    steps(5);
    orgasm_control_user_input(STOP_INPUT_BUTTON, 0);
    steps(5);
    check_rounds(3, 2, "a stop before the first step");
    orgasm_control_set_output_mode(OC_AUTOMAITC_CONTROL);
    TEST_ASSERT_TRUE(orgasm_control_request_plugin_control("a", &a));
    steps(5);
    check_rounds(3, 2, "a plugin before the first step");
    TEST_ASSERT_TRUE(orgasm_control_start_automatic_control());
    steps(5);
    check_rounds(4, 2, "a plugin starts automatic mode");

    // A handler that stops, or takes the motor, at once.
    on_round = orgasm_control_stop;
    pause_begins();
    steps(200);
    check_rounds(5, 3, "a stop in its handler");
    check_off();
    on_round = NULL;
    done();
}

void test_motor_control_a_pulsed_motor_taken_in_a_control_step_is_off(void) {
    begin();
    automatic();
    pulses_of(&a);
    to_moment(20);
    meanwhile = b_takes_it;
    orgasm_control_updateMotorSpeed();
    TEST_ASSERT_NULL(meanwhile);
    check_off();
    done();
}

// ---- the device's STOP button (ui_stop_button in ui.c makes this stop) ----

static bool plugin_gets_the_motor(void) {
    bool got = orgasm_control_request_plugin_control("a", &a);
    got |= orgasm_control_set_motor_speed_direct(&a, 150) == OC_PLUGIN_SPEED_OK;
    got |= orgasm_control_start_automatic_control();
    steps(1);
    return got || motor_test_out() > 0 || output_state.output_mode != OC_MANUAL_CONTROL;
}
static int asked_at_mode, asked_at_speed;
static void plugin_asks_when_it_hears(const char* event, int arg) {
    if (arg != 0 || (event != EVT_MODE_SET && event != EVT_SPEED_CHANGE)) return;
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(0, motor_test_out(), "off before a plugin hears of the stop");
    TEST_ASSERT_FALSE(orgasm_control_request_plugin_control("a", &a));
    TEST_ASSERT_EQUAL_INT(OC_PLUGIN_SPEED_STOPPED, orgasm_control_set_motor_speed_direct(&a, 150));
    TEST_ASSERT_FALSE(orgasm_control_start_automatic_control());
    TEST_ASSERT_FALSE(orgasm_control_release_plugin_control(&a)); // it has nothing to give back
    if (event == EVT_MODE_SET) asked_at_mode++;
    if (event == EVT_SPEED_CHANGE) asked_at_speed++;
}

void test_motor_control_stop_button_holds(void) {
    for (int from = 0; from < 3; from++) { // manual at a speed, automatic, a plugin
        for (int end = 0; end < 4; end++) {
            begin();
            if (from == 0) orgasm_control_set_motor_speed(90);
            if (from == 1) automatic();
            if (from == 2) {
                TEST_ASSERT_TRUE(orgasm_control_request_plugin_control("a", &a));
                orgasm_control_set_motor_speed_direct(&a, 150);
            }
            steps(3);
            TEST_ASSERT_TRUE(motor_test_out() > 0);
            uint32_t all, own, all_after, own_after;
            orgasm_control_stop_counts(&all, &own);
            modes = releases = asked_at_mode = asked_at_speed = 0;
            on_event = plugin_asks_when_it_hears;

            orgasm_control_stop_for(OC_STOP_BUTTON);
            // At once, before the control loop's next pass, and with no plugin asked.
            TEST_ASSERT_EQUAL_UINT8(0, motor_test_out());
            TEST_ASSERT_EQUAL_INT(OC_MANUAL_CONTROL, output_state.output_mode);
            TEST_ASSERT_TRUE(orgasm_control_stop_latched());
            TEST_ASSERT_EQUAL_INT(0, modes);
            steps(1);
            on_event = NULL;
            // Then plugins, toys and accessories hear of it, once.
            TEST_ASSERT_EQUAL_INT(1, asked_at_mode);
            TEST_ASSERT_EQUAL_INT(1, asked_at_speed);
            TEST_ASSERT_EQUAL_INT(1, modes);
            TEST_ASSERT_EQUAL_INT(OC_MANUAL_CONTROL, last_mode);
            TEST_ASSERT_EQUAL_INT(0, told);
            TEST_ASSERT_EQUAL_INT(1, releases); // as with every stop
            // Counted, but not as a client's, and with nothing to say on the screen.
            orgasm_control_stop_counts(&all_after, &own_after);
            TEST_ASSERT_EQUAL_UINT32(all + 1, all_after);
            TEST_ASSERT_EQUAL_UINT32(own + 1, own_after);
            TEST_ASSERT_EQUAL_INT(OC_STOP_USER, orgasm_control_take_stop_cause());
            TEST_ASSERT_EQUAL_INT(OC_STOP_BUTTON, orgasm_control_last_stop_cause());

            // A plugin that keeps asking gets nothing, and neither the button's release nor another STOP
            // changes that.
            for (int i = 0; i < 50; i++) TEST_ASSERT_FALSE(plugin_gets_the_motor());
            orgasm_control_user_input(STOP_INPUT_STOP_BUTTON, 0);
            TEST_ASSERT_FALSE(plugin_gets_the_motor());
            orgasm_control_stop_for(OC_STOP_BUTTON);
            steps(1);
            TEST_ASSERT_EQUAL_INT(2, modes); // told again: a toy may have missed the first
            TEST_ASSERT_FALSE(plugin_gets_the_motor());

            // The user's next action works at once, and ends it.
            if (end == 0) {
                orgasm_control_user_input(STOP_INPUT_BUTTON, 0);
                orgasm_control_start_session(false);
                TEST_ASSERT_EQUAL_INT(OC_AUTOMAITC_CONTROL, output_state.output_mode);
                steps(5);
                TEST_ASSERT_EQUAL_UINT8(200, motor_test_out());
            } else if (end == 1) {
                orgasm_control_user_input(STOP_INPUT_KNOB, 1);
                orgasm_control_set_motor_speed(5);
                TEST_ASSERT_EQUAL_UINT8(5, motor_test_out());
            } else {
                orgasm_control_user_input(end == 2 ? STOP_INPUT_BUTTON : STOP_INPUT_KNOB, -1);
            }
            TEST_ASSERT_FALSE(orgasm_control_stop_latched());
            TEST_ASSERT_TRUE(orgasm_control_request_plugin_control("a", &a));
            done();
        }
    }
}

void test_motor_control_only_a_stop_holds(void) {
    begin();
    // A plugin's 0, and the motor given back.
    TEST_ASSERT_TRUE(orgasm_control_request_plugin_control("a", &a));
    orgasm_control_set_motor_speed_direct(&a, 0);
    steps(2);
    TEST_ASSERT_TRUE(orgasm_control_release_plugin_control(&a));
    TEST_ASSERT_FALSE(orgasm_control_stop_latched());
    // The pause after a denial.
    automatic();
    output_state.control_state = OC_STATE_COOLDOWN;
    output_state.cooldown_start_ms = (unsigned long)(motor_test_clock() / 1000);
    output_state.motor_speed = 0;
    steps(3);
    TEST_ASSERT_EQUAL_UINT8(0, motor_test_out());
    TEST_ASSERT_FALSE(orgasm_control_stop_latched());
    // MANUAL, the knob down to 0, and a menu that waits.
    orgasm_control_set_output_mode(OC_MANUAL_CONTROL);
    TEST_ASSERT_FALSE(orgasm_control_stop_latched());
    orgasm_control_set_motor_speed(0);
    TEST_ASSERT_FALSE(orgasm_control_stop_latched());
    orgasm_control_stop_before_wait();
    TEST_ASSERT_FALSE(orgasm_control_stop_latched());
    TEST_ASSERT_TRUE(orgasm_control_request_plugin_control("a", &a));
    done();
}

// The device's own stop keeps its message if STOP is pressed before the main loop has shown it.
void test_motor_control_stop_button_keeps_the_devices_message(void) {
    begin();
    orgasm_control_stop_for(OC_STOP_WATCHDOG);
    orgasm_control_stop_for(OC_STOP_BUTTON);
    TEST_ASSERT_EQUAL_INT(OC_STOP_WATCHDOG, orgasm_control_take_stop_cause());
    TEST_ASSERT_EQUAL_INT(OC_STOP_USER, orgasm_control_take_stop_cause());
    done();
}

// The main task waits for a toy or the accessory port (system/accessory_link.c): no control step runs.
void test_motor_control_nothing_starts_while_the_main_task_waits(void) {
    begin();
    orgasm_control_set_output_mode(OC_AUTOMAITC_CONTROL);
    steps(5);
    TEST_ASSERT_TRUE(motor_test_out() > 0);
    orgasm_control_hold_starts(true);
    TEST_ASSERT_TRUE(motor_test_out() > 0); // it stops nothing by itself
    TEST_ASSERT_TRUE(orgasm_control_session_running());
    orgasm_control_stop_before_wait();
    check_off();
    TEST_ASSERT_EQUAL_INT(0, told);

    // Everyone who can start something.
    orgasm_control_set_motor_speed(120);
    check_off();
    orgasm_control_start_session(true);
    TEST_ASSERT_EQUAL_INT(OC_MANUAL_CONTROL, orgasm_control_get_output_mode());
    orgasm_control_set_output_mode(OC_PLUGIN_CONTROL);
    TEST_ASSERT_EQUAL_INT(OC_MANUAL_CONTROL, orgasm_control_get_output_mode());
    TEST_ASSERT_FALSE(orgasm_control_start_automatic_control());
    TEST_ASSERT_FALSE(orgasm_control_request_plugin_control("a", &a));
    TEST_ASSERT_EQUAL_INT(OC_PLUGIN_SPEED_NOT_HOLDER, orgasm_control_set_motor_speed_direct(&a, 120));
    TEST_ASSERT_FALSE(orgasm_control_set_motor_pulse("a", &a, 60, 50));
    check_off();
    TEST_ASSERT_FALSE(orgasm_control_session_running());

    // The wait is over: nothing of it was kept for now.
    TEST_ASSERT_EQUAL_UINT8(0, orgasm_control_get_motor_speed());
    orgasm_control_hold_starts(false);
    steps(20);
    check_off();
    TEST_ASSERT_FALSE(orgasm_control_session_running());
    orgasm_control_set_motor_speed(120);
    steps(2);
    TEST_ASSERT_EQUAL_UINT8(120, motor_test_out());

    // A stop during the wait holds as always, and so do a 0 and manual mode.
    orgasm_control_hold_starts(true);
    orgasm_control_set_motor_speed(0);
    check_off();
    orgasm_control_set_output_mode(OC_MANUAL_CONTROL);
    orgasm_control_stop();
    orgasm_control_hold_starts(false);
    steps(2);
    TEST_ASSERT_TRUE(orgasm_control_stop_latched());
    TEST_ASSERT_FALSE(orgasm_control_request_plugin_control("a", &a));
    check_off();
    done();
}

// ---- a stop just before the main task waits (menu_stop_before_wait, accessory_link_poll) ----

static orgasm_stop_cause_t shown;
static int shows;
static void show(orgasm_stop_cause_t cause) {
    shown = cause;
    shows++;
}
// The main loop's pass, up to what may wait.
static void look(void) {
    stop_report(show);
}
static void press_stop(void) { // ui_stop_button()
    button_ended = orgasm_control_session_running();
    orgasm_control_stop_for(OC_STOP_BUTTON);
}
static void client_sets_0(void) { // cmd_edging_set_motor()
    client_set_0 = true;
    orgasm_control_set_output_mode(OC_MANUAL_CONTROL);
    orgasm_control_set_motor_speed(0);
}
static void phone_lost(void) {
    orgasm_control_stop_for(OC_STOP_PHONE_LOST);
}
static void held_up(void) {
    orgasm_control_stop_for(OC_STOP_WATCHDOG);
}

// Plugins, and so toys with patterns of their own, hear of a stop before a wait that follows it, not after:
// whether the main loop had looked for stops already in that pass or not.
void test_motor_control_a_stop_is_told_before_a_wait(void) {
    static const struct {
        void (*stop)(void);
        const char* by; // NULL: no user's
    } c[] = { { orgasm_control_stop, "remote" }, { press_stop, "button" }, { client_sets_0, "remote" }, { phone_lost, "link" }, { held_up, NULL } };
    for (size_t i = 0; i < sizeof(c) / sizeof(c[0]); i++) {
        for (int looked = 0; looked < 2; looked++) {
            begin();
            stop_report_init();
            automatic();
            look();
            steps(1);
            shows = 0;
            if (looked) look();
            c[i].stop();
            TEST_ASSERT_EQUAL(c[i].stop != client_sets_0, orgasm_control_stop_due());
            modes = user_stops = releases = 0;
            told = 200;
            TEST_ASSERT_EQUAL_INT(OC_MANUAL_CONTROL, output_state.output_mode);

            stop_report_before_wait();
            if (c[i].stop != client_sets_0) { // that one has said so itself, on the server's task
                TEST_ASSERT_EQUAL_INT_MESSAGE(1, modes, "mode_set before the wait");
                TEST_ASSERT_EQUAL_INT(OC_MANUAL_CONTROL, last_mode);
            }
            TEST_ASSERT_EQUAL_INT_MESSAGE(0, told, "toys told before the wait");
            TEST_ASSERT_EQUAL_INT_MESSAGE(c[i].by != NULL, user_stops, "user_stop before the wait");
            if (c[i].by != NULL) TEST_ASSERT_EQUAL_STRING(c[i].by, stopped_by_whom);
            TEST_ASSERT_FALSE(orgasm_control_stop_due());
            TEST_ASSERT_EQUAL_INT_MESSAGE(0, shows, "its message would be gone with the wait's");

            // After it nothing more, but the reason of the device's own stop, once.
            modes = user_stops = 0;
            look();
            steps(1);
            look();
            TEST_ASSERT_EQUAL_INT(0, modes);
            TEST_ASSERT_EQUAL_INT(0, user_stops);
            bool own = c[i].stop == phone_lost || c[i].stop == held_up;
            TEST_ASSERT_EQUAL_INT(own, shows);
            if (own) TEST_ASSERT_EQUAL_INT(c[i].stop == held_up ? OC_STOP_WATCHDOG : OC_STOP_PHONE_LOST, shown);
            done();
        }
    }
}

// A menu that ends the session for its wait: no user's stop, and a client's stop during the wait ends
// nothing any more. It holds afterwards, and plugins hear of it then.
void test_motor_control_a_wait_ends_the_session_itself(void) {
    for (int stopped = 0; stopped < 2; stopped++) {
        begin();
        stop_report_init();
        TEST_ASSERT_TRUE(orgasm_control_request_plugin_control("a", &a));
        orgasm_control_set_motor_speed_direct(&a, 150);
        steps(2);
        look();
        modes = user_stops = 0;
        stop_report_before_wait();
        TEST_ASSERT_EQUAL_UINT8(0, motor_test_out());
        TEST_ASSERT_EQUAL_INT(1, modes);
        TEST_ASSERT_EQUAL_INT(0, told);
        TEST_ASSERT_FALSE(orgasm_control_stop_latched());
        if (stopped) orgasm_control_stop();
        look();
        steps(1);
        look();
        TEST_ASSERT_EQUAL_INT(0, user_stops);
        TEST_ASSERT_EQUAL_INT(1 + stopped, modes);
        TEST_ASSERT_EQUAL_INT(stopped, orgasm_control_stop_latched());
        done();
    }
}

// What a user did after the stop, before the wait: the wait ends it, and everybody is told once.
void test_motor_control_a_stop_and_a_new_start_before_a_wait(void) {
    begin();
    stop_report_init();
    automatic();
    look();
    orgasm_control_stop();
    orgasm_control_user_input(STOP_INPUT_SET_MODE, 1);
    orgasm_control_start_session(true);
    modes = user_stops = 0;
    stop_report_before_wait();
    TEST_ASSERT_EQUAL_UINT8(0, motor_test_out());
    TEST_ASSERT_EQUAL_INT(OC_MANUAL_CONTROL, output_state.output_mode);
    TEST_ASSERT_EQUAL_INT(1, modes);
    TEST_ASSERT_EQUAL_INT(1, user_stops); // the client's stop
    TEST_ASSERT_EQUAL_INT(0, told);
    done();
}
