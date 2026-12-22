#include "system/motor_watchdog.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "orgasm_control.h"
#include "system/motor_output.h"
#include "util/motor_watchdog.h"

static const char* TAG = "motor_watchdog";

// The last step is noticed at a check, so the motor stops 5 to 5.25 s after it (and at most one
// more check later if the timer task was busy).
#define CHECK_PERIOD_US 250000

// esp_timer task only.
static motor_watchdog_t watchdog = MOTOR_WATCHDOG_INIT;

// esp_timer task: nothing here waits. The stop is plain stores, a short critical section and the
// motor's PWM registers (orgasm_control_stop_for).
static void on_check(void* arg) {
    (void)arg;
    uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000);
    uint32_t step_ms = (uint32_t)orgasm_control_get_last_update_ms();
    if (!motor_watchdog_check(&watchdog, now_ms, step_ms, motor_output_speed() > 0)) return;

    orgasm_control_stop_for(OC_STOP_WATCHDOG);
    // The early log takes no lock and little stack, and gets out also if the main task never runs
    // again. The main task logs and shows the stop when it does.
    ESP_EARLY_LOGE(TAG, "No control step for 5 s with the motor on: motor stopped");
}

void motor_watchdog_start(void) {
    const esp_timer_create_args_t args = { .callback = on_check, .name = "motor_wd" };
    esp_timer_handle_t timer = NULL;
    esp_err_t err = esp_timer_create(&args, &timer);
    if (err == ESP_OK) err = esp_timer_start_periodic(timer, CHECK_PERIOD_US);
    if (err != ESP_OK) ESP_LOGE(TAG, "Not running: %s", esp_err_to_name(err));
}
