/**
 * The motor's one owner (src/system/motor_output.c, the file itself): what goes to the motor, that
 * nothing but 0 does after a stop or during an update, whoever asks, and the pulses with their
 * timer. Its callback comes when a test says so: on time, late, or after a stop.
 */
#include "esp_timer.h"
#define esp_timer_get_time motor_test_time
static int64_t motor_test_time(void);
// The real one is in test_firmware_update.c.
#define update_mode_active motor_test_updating

#include "../../src/system/motor_output.c"

#include <unity.h>

static int64_t now;
static int64_t motor_test_time(void) {
    return now;
}

// esp_timer: one timer.
static struct esp_timer {
    void (*callback)(void*);
    int64_t at; // 0: not running
} timer;
static bool no_memory, cannot_start;

esp_err_t esp_timer_create(const esp_timer_create_args_t* args, esp_timer_handle_t* out_handle) {
    if (no_memory) return ESP_FAIL;
    timer.callback = args->callback;
    timer.at = 0;
    *out_handle = &timer;
    return ESP_OK;
}
esp_err_t esp_timer_start_once(esp_timer_handle_t t, uint64_t timeout_us) {
    TEST_ASSERT_EQUAL_INT(1, motor_lock); // set in the same step as what it is for
    TEST_ASSERT_EQUAL_INT64(0, t->at);    // esp_timer refuses one that is running
    if (cannot_start) return ESP_FAIL;
    t->at = now + (int64_t)timeout_us;
    return ESP_OK;
}
esp_err_t esp_timer_stop(esp_timer_handle_t t) {
    bool ran = t->at != 0;
    t->at = 0;
    return ran ? ESP_OK : ESP_FAIL;
}
esp_err_t esp_timer_delete(esp_timer_handle_t t) {
    return ESP_OK;
}

static uint8_t out; // the motor
static int writes;
static int writes_unlocked; // made without the lock: never
static bool updating;

void eom_hal_set_motor_speed(uint8_t speed) {
    out = speed;
    writes++;
    if (motor_lock != 1) writes_unlocked++;
}

bool motor_test_updating(void) {
    return updating;
}

static void set(uint8_t speed) {
    motor_output_lock();
    motor_output_set(speed);
    motor_output_unlock();
}

static void stop(void) {
    motor_output_lock();
    motor_output_stop();
    motor_output_unlock();
}

static void allow(void) {
    motor_output_lock();
    motor_output_allow();
    motor_output_unlock();
}

static void pulses(int bpm, int duty) {
    TEST_ASSERT_TRUE(motor_output_pulse_ready());
    motor_output_lock();
    motor_output_set_pulse(bpm, duty);
    motor_output_unlock();
}

static void end_pulses(void) {
    motor_output_lock();
    motor_output_end_pulse();
    motor_output_unlock();
}

static void control_step(void) {
    motor_output_lock();
    motor_output_poll();
    motor_output_unlock();
}

// The timer's callback, `late` after it was due.
static void ring(int64_t late) {
    TEST_ASSERT_TRUE(timer.at != 0);
    if (timer.at + late > now) now = timer.at + late;
    timer.at = 0;
    timer.callback(NULL);
}

static void fresh(void) {
    updating = no_memory = cannot_start = false;
    stop();
    allow();
    now += 1000000;
    writes = writes_unlocked = 0;
}

void test_motor_output_passes_speeds(void) {
    fresh();
    for (int speed = 0; speed <= 255; speed++) {
        set((uint8_t)speed);
        TEST_ASSERT_EQUAL_UINT8(speed, out);
        TEST_ASSERT_EQUAL_UINT8(speed, motor_output_speed());
        TEST_ASSERT_EQUAL_UINT8(speed, motor_output_told_speed());
    }
    TEST_ASSERT_EQUAL_INT(256, writes);
    TEST_ASSERT_EQUAL_INT64(0, timer.at);
    control_step(); // without pulses: nothing
    TEST_ASSERT_EQUAL_INT(256, writes);
    TEST_ASSERT_EQUAL_INT(0, writes_unlocked);
    TEST_ASSERT_EQUAL_INT(0, motor_lock); // given back every time
}

void test_motor_output_stop_has_the_last_word(void) {
    fresh();
    set(200);
    stop();
    TEST_ASSERT_EQUAL_UINT8(0, out);
    TEST_ASSERT_TRUE(motor_output_stopped());
    // A step, a plugin or a mode change that was under way, on whatever task.
    for (int i = 0; i < 5; i++) {
        set((uint8_t)(50 * i + 55));
        TEST_ASSERT_EQUAL_UINT8(0, out);
        TEST_ASSERT_EQUAL_UINT8(0, motor_output_speed());
    }
    // A second stop, then the user's action: the motor stays off until something sets it.
    stop();
    allow();
    TEST_ASSERT_FALSE(motor_output_stopped());
    TEST_ASSERT_EQUAL_UINT8(0, out);
    set(120);
    TEST_ASSERT_EQUAL_UINT8(120, out);
    TEST_ASSERT_EQUAL_INT(0, writes_unlocked);
}

void test_motor_output_off_during_an_update(void) {
    fresh();
    set(90);
    updating = true;
    set(91);
    TEST_ASSERT_EQUAL_UINT8(0, out);
    set(0);
    TEST_ASSERT_EQUAL_UINT8(0, out);
    updating = false;
    set(92);
    TEST_ASSERT_EQUAL_UINT8(92, out);
}

void test_motor_output_pulses_switch_the_speed_set(void) {
    fresh();
    pulses(120, 40); // 200 ms on, 300 off
    TEST_ASSERT_EQUAL_INT(120, motor_output_pulse().bpm);
    TEST_ASSERT_EQUAL_INT(40, motor_output_pulse().duty);
    TEST_ASSERT_EQUAL_UINT8(0, out); // pulses alone start nothing
    TEST_ASSERT_EQUAL_INT64(0, timer.at);
    set(100);
    TEST_ASSERT_EQUAL_UINT8(100, out);
    TEST_ASSERT_EQUAL_INT64(now + 200000, timer.at);
    now += 50000;
    set(150); // the ramp goes on in a beat
    TEST_ASSERT_EQUAL_UINT8(150, out);
    TEST_ASSERT_EQUAL_INT64(now + 150000, timer.at);
    ring(0);
    TEST_ASSERT_EQUAL_UINT8(0, out);
    TEST_ASSERT_EQUAL_UINT8(150, motor_output_speed()); // what readers get does not flicker
    TEST_ASSERT_EQUAL_UINT8(60, motor_output_told_speed());
    now += 10000;
    set(160); // and in a break
    TEST_ASSERT_EQUAL_UINT8(0, out);
    ring(0);
    TEST_ASSERT_EQUAL_UINT8(160, out);
    // The motor off: at once, and the timer with it.
    now += 1000;
    set(0);
    TEST_ASSERT_EQUAL_UINT8(0, out);
    TEST_ASSERT_EQUAL_INT64(0, timer.at);
    TEST_ASSERT_EQUAL_UINT8(0, motor_output_told_speed());
    TEST_ASSERT_EQUAL_INT(120, motor_output_pulse().bpm); // the pulses stay set
    // On again: a new beat.
    now += 500000;
    set(80);
    TEST_ASSERT_EQUAL_UINT8(80, out);
    // Ended by the plugin: steadily on.
    end_pulses();
    TEST_ASSERT_EQUAL_UINT8(80, out);
    TEST_ASSERT_EQUAL_INT64(0, timer.at);
    TEST_ASSERT_EQUAL_INT(0, motor_output_pulse().bpm);
    TEST_ASSERT_EQUAL_UINT8(80, motor_output_told_speed());
    TEST_ASSERT_EQUAL_INT(0, writes_unlocked);
}

// The callback was called, and waited for the lock while a stop had it: at every moment of a beat.
void test_motor_output_late_callback_after_a_stop(void) {
    for (int64_t at = 0; at < 60000; at += 500) {
        for (int hand = 0; hand < 2; hand++) {
            fresh();
            pulses(1000, 50);
            set(255);
            int64_t end = now + at;
            while (timer.at != 0 && timer.at <= end) ring(0);
            now = end;
            void (*callback)(void*) = timer.callback;
            if (hand) set(0); else stop(); // the device's STOP button sets 0 by hand
            TEST_ASSERT_EQUAL_UINT8(0, out);
            TEST_ASSERT_EQUAL_INT64(0, timer.at);
            for (int late = 0; late < 5; late++) {
                callback(NULL);
                control_step();
                TEST_ASSERT_EQUAL_UINT8(0, out);
                TEST_ASSERT_EQUAL_INT64(0, timer.at); // and it does not set itself again
                now += 7000;
            }
        }
    }
}

void test_motor_output_stop_ends_the_pulses(void) {
    fresh();
    pulses(300, 50);
    set(255);
    stop();
    TEST_ASSERT_EQUAL_INT(0, motor_output_pulse().bpm);
    allow();
    now += 1000000;
    set(100); // the next session has none
    TEST_ASSERT_EQUAL_UINT8(100, out);
    TEST_ASSERT_EQUAL_INT64(0, timer.at);
}

// No timer calls: the control step makes the edges, a step late at most.
void test_motor_output_control_step_makes_late_edges(void) {
    fresh();
    cannot_start = true;
    pulses(100, 50); // 300 and 300 ms
    set(255);
    int64_t since = now, longest = 0;
    int edges = 0;
    uint8_t was = out;
    for (int i = 0; i < 1000; i++) {
        now += 28000;
        control_step();
        if (out != was) {
            if (now - since > longest) longest = now - since;
            since = now;
            was = out;
            edges++;
        }
    }
    TEST_ASSERT_TRUE(edges > 80);
    TEST_ASSERT_TRUE(longest <= 300000 + 28000);
}

void test_motor_output_no_memory_no_pulses(void) {
    // The first plugin that asks makes the timer; a second one finds it.
    esp_timer_handle_t made = pulse_timer;
    pulse_timer = NULL;
    no_memory = true;
    TEST_ASSERT_FALSE(motor_output_pulse_ready());
    no_memory = false;
    TEST_ASSERT_TRUE(motor_output_pulse_ready());
    no_memory = true;
    TEST_ASSERT_TRUE(motor_output_pulse_ready());
    no_memory = false;
    if (made != NULL) pulse_timer = made;
}

void test_motor_output_held_while_the_main_task_waits(void) {
    allow();
    set(100);
    motor_output_lock();
    motor_output_hold(true);
    motor_output_unlock();
    TEST_ASSERT_TRUE(motor_output_held());
    TEST_ASSERT_EQUAL_UINT8(100, out); // it writes nothing itself
    set(120);
    TEST_ASSERT_EQUAL_UINT8(0, out);
    TEST_ASSERT_EQUAL_UINT8(0, motor_output_speed());
    stop();
    allow(); // ends the stop, not the hold
    set(120);
    TEST_ASSERT_EQUAL_UINT8(0, out);
    motor_output_lock();
    motor_output_hold(false);
    motor_output_unlock();
    TEST_ASSERT_EQUAL_UINT8(0, out); // nothing comes back by itself
    set(120);
    TEST_ASSERT_EQUAL_UINT8(120, out);
    set(0);
}

// The same device for test_motor_control.c: its clock, with the timer called when it is due, and
// the motor.
int64_t motor_test_clock(void) {
    return now;
}
void motor_test_run_us(int64_t us) {
    int64_t end = now + us;
    while (timer.at != 0 && timer.at <= end) ring(0);
    now = end;
}
// A callback that comes however late, whatever the timer is set to.
void motor_test_late_callback(void) {
    if (timer.callback != NULL) timer.callback(NULL);
}
uint8_t motor_test_out(void) {
    return out;
}
