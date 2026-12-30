#pragma once
/* What the stubs share with render.c: the pretend device's state. */
#include "eom-hal.h"
#include <stdbool.h>
#include <stdint.h>
#define WEAK __attribute__((weak))
extern int64_t host_clock_us;
extern u8g2_t host_display;
extern eom_hal_button_callback_t host_button_cb;
extern eom_hal_encoder_callback_t host_encoder_cb;
extern uint8_t host_motor;
extern uint8_t host_buttons;   /* the buttons that are down (eom_hal_button_t bits) */
extern uint16_t host_pressure;
extern void (*host_on_draw)(void); /* called as a frame is about to go out (the bus is asked for) */
extern int host_online_update;   /* what the online update check answers (um_update_status_t) */
extern char host_wait_text[257];  /* the message on screen at the last wait of the main task */
extern const char* host_sd_root; /* the folder that is the SD card */
extern int host_save_ended;       /* a settings save has ended: 1 written, -1 failed; 0: none has */
extern int host_pause_ms;        /* automatic mode waits after a stop: ms left; -1: it does not */
extern bool host_sensor_fault;   /* the pressure sensor gives no readings */
extern bool host_arousal_still; /* the control loop reports nothing new: arousal and motor stand still */
extern int host_inflation_percent, host_inflation_status; /* the at-rest pressure and its mark, as orgasm_control.h */
extern int host_sensitivity;      /* the gain last written to the sensor, -1: none */
extern int host_led_brightness;   /* the knob light's, -1: none */
extern int host_toy;              /* the speed toys and wired accessories were told last */
extern int host_waits, host_wait_toy; /* waits of the main task, and the highest host_toy at one */
void host_wait(void);
extern bool host_bt_linked;       /* a toy is connected */
extern void (*host_toy_found)(void* peer, void* arg); /* where the running Bluetooth search's results go */
extern void* host_toy_found_arg;
extern uint32_t host_phone_question; /* the phone that asks "Allow this device?", 0: none does */
extern const char* host_phone_names[2]; /* the paired phones: "" is one without a name, NULL none */
extern int host_phone_connected;  /* which of them is connected, -1: none */
extern int host_phone_answer;     /* what it was answered: 1 allowed, 0 refused, -1 nothing */
extern int host_arousal;
extern int host_mode;          /* orgasm_output_mode_t */
extern int host_mode_motor;    /* the motor when the mode was last set, before the plugins hear of it; -1: it was not */
extern int host_stop_cause;    /* the last stop's (orgasm_stop_cause_t), -1: none */
bool host_stop_holds(void);    /* a stop holds: plugins are kept from the motor */
void host_stop_reset(void);
bool host_plugin_takes(void);  /* a plugin asks for the motor and runs it at 200; false: refused, a stop holds */
extern int host_knob_events, host_knob_steps; /* turns of the knob sent to the plugins (EVT_KNOB_TURN) */
extern int host_pulse_bpm;     /* a plugin pulses the motor, 0: none */
extern bool host_recording;
extern bool host_auto_recording; /* it was started by record_auto_sessions */
void host_deny(void);          /* automatic mode stops at the limit: a denial for the main screen to count */
extern bool host_wifi_connected;
extern int host_wifi_error, host_wifi_failure; /* what a connect returns (esp_err_t), and why (wifi_join_failure_t) */
extern int host_plugins;       /* pretend plugins loaded (stubs/plugins.c) */
extern int host_list_error, host_list_updates, host_run_ends, host_loads_fail; /* Update Plugins (stubs/plugins.c) */
extern size_t host_free_heap;
/* WiFi Setup's pretended device (stubs/radio.c): what the firmware's rules are told when they ask. */
typedef struct {
    bool no_card, bt_running, bt_stays; /* no SD card; Bluetooth runs; it cannot be turned off */
    bool bt_no_room;                    /* Bluetooth does not fit when it is to come back */
    bool scan_holds, ap_fails, ap_up;   /* a scan does not report; the setup network does not open; it is open */
    int phones;                         /* connected to the setup network */
    bool sta_up; int sta_failure;       /* the home network is joined; why not (WS_FAIL_*) */
    char ip[32];                        /* the address there, "" for 192.168.1.20 */
    bool offer_spent;                   /* the offer at the first start was answered, or a network was there */
    int random_at, scans, tries, saves, ap_closes, restores, bt_restores;
} host_ws_t;
extern host_ws_t host_ws;
