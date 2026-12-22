#include "config.h"
#include "esp_log.h"
#include "vibration_mode_controller.h"

static const char* TAG = "ramp_stop_controller";

static struct {
    float motor_speed;
    uint16_t arousal;
} state;

// The config check keeps Motor Min Speed <= Motor Max Speed (util/motor_speed_range.h). A minimum
// above the maximum that got past it (a replay's --set, a future write path) would make the ramp
// step negative: the motor would fall from the maximum to 0 and stay off, with no denial to restart
// it. Ramp from the lower of the two instead, as Pattern does.
static uint8_t min_speed(void) {
    return Config.motor_min_speed <= Config.motor_max_speed ? Config.motor_min_speed
                                                            : Config.motor_max_speed;
}

static float start(void) {
    state.motor_speed = min_speed();
    return min_speed();
}

static float increment(void) {
    float motor_increment =
        calculate_increment(min_speed(), Config.motor_max_speed, Config.motor_ramp_time_s);

    // Motor Min Speed raised in a session holds at once.
    if (state.motor_speed < min_speed()) state.motor_speed = min_speed();

    if (state.motor_speed < (Config.motor_max_speed - motor_increment)) {
        return state.motor_speed + motor_increment;
    } else {
        return Config.motor_max_speed;
    }
}

static void tick(float motor_speed, uint16_t arousal) {
    state.motor_speed = motor_speed;
    state.arousal = arousal;
}

static float stop(void) {
    state.motor_speed = 0.0f;
    return 0.0f;
}

static float on_edge(void) {
    return 0;
}

const vibration_mode_controller_t RampStopController = {
    .start = start,
    .increment = increment,
    .stop = stop,
    .on_edge = on_edge,
    .tick = tick,
};