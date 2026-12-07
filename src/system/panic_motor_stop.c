/**
 * A crash halts the CPU (CONFIG_ESP_SYSTEM_PANIC_PRINT_HALT), but the motor's PWM is hardware
 * (eom-hal pwm_control.c: LEDC channel 0 on GPIO 15, active high) and kept its last duty: the
 * motor ran on with the buttons dead until the power was pulled. Every panic goes through
 * esp_panic_handler (an exception, abort(), a failed assert, the interrupt watchdog; the task
 * watchdog only logs, CONFIG_ESP_TASK_WDT_PANIC is off). Linked with
 * -Wl,--wrap=esp_panic_handler (src/CMakeLists.txt), this runs first: it takes GPIO 15 from the
 * LEDC and drives it low, and then the usual panic handling (print, core dump, halt) follows.
 *
 * Panic context: interrupts off, the flash cache possibly off, the other core stopped. So IRAM
 * code and register writes only: no driver call, no lock, no log.
 */
#include "esp_attr.h"
#include "soc/gpio_reg.h"
#include "soc/gpio_sig_map.h"
#include "soc/soc.h"

// eom-hal pwm_control.c: the vibration motor's PWM pin.
#define PANIC_MOTOR_GPIO 15

void __real_esp_panic_handler(void* info);
void __wrap_esp_panic_handler(void* info);

void IRAM_ATTR __wrap_esp_panic_handler(void* info) {
    // Low first, then hand the pin from the LEDC signal to that plain output (enable taken from
    // GPIO_ENABLE): it goes from PWM straight to low.
    REG_WRITE(GPIO_OUT_W1TC_REG, 1UL << PANIC_MOTOR_GPIO);
    REG_WRITE(GPIO_ENABLE_W1TS_REG, 1UL << PANIC_MOTOR_GPIO);
    REG_WRITE(GPIO_FUNC0_OUT_SEL_CFG_REG + 4 * PANIC_MOTOR_GPIO, SIG_GPIO_OUT_IDX | GPIO_FUNC0_OEN_SEL);
    __real_esp_panic_handler(info);
}
