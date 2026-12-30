/* Settings saves, events, translations, updates: no-ops. The event names are the firmware's own. */
#include "host.h"
#include "system/event_manager.h"
#include "system/sd_format.h"
#include "update_manager.h"
EVENTS(EVENT_DEFINE);
/* Events go nowhere; the turns of the knob that would reach the plugins are counted. */
int host_knob_events, host_knob_steps;
WEAK void event_manager_dispatch(const char* event, EVENT_HANDLER_ARG_TYPE ptr, int value) { (void)ptr; if (event == EVT_KNOB_TURN) { host_knob_events++; host_knob_steps += value; } }
/* What counts the denials (pages/edging_stats.c), for host_deny(). */
static event_handler_t denial_handler;
WEAK event_handler_node_t* event_manager_register_handler(const char* event, event_handler_t handler, EVENT_HANDLER_ARG_TYPE arg) { static event_handler_node_t node; if (event == EVT_ORGASM_DENIAL) denial_handler = handler; return &node; }
void host_deny(void) { if (denial_handler) denial_handler(EVT_ORGASM_DENIAL, NULL, 0, NULL); }
/* The settings saver (system/config_saver.h), without its task: render.c says how a save ended. */
int host_save_ended;
WEAK bool config_saver_take_changed(esp_err_t* result) { int e = host_save_ended; host_save_ended = 0; *result = e < 0 ? ESP_FAIL : ESP_OK; return e != 0; }
WEAK bool config_saver_flush(uint32_t timeout_ms) { return true; }
WEAK bool sd_writer_flush(uint32_t timeout_ms) { return true; }
WEAK const char* _(const char* s) { return s; }
/* No update is ever found, unless render.c says otherwise. */
int host_online_update = UM_UPDATE_NOT_AVAILABLE;
WEAK um_update_status_t update_manager_check_online_updates(void) { return (um_update_status_t)host_online_update; }
/* Format SD Card, without the card: render.c sets what the task would say, host_card being what it finds. */
sd_format_view_t host_card = { .state = SD_FORMAT_FOUND, .sectors = 62333952 }, host_format;
int host_format_starts, host_restarts;
WEAK bool sd_format_possible(void) { return true; }
WEAK void sd_format_look(void) { host_format = (sd_format_view_t){ .state = SD_FORMAT_LOOKING }; }
WEAK void sd_format_start(void) { host_format_starts++; host_format = (sd_format_view_t){ .state = SD_FORMAT_RUNNING, .sectors = host_card.sectors }; }
WEAK sd_format_view_t sd_format_view(void) { return host_format; }
WEAK void esp_restart(void) { host_restarts++; }
