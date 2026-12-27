/* Settings saves, events, translations, updates: no-ops. The event names are the firmware's own. */
#include "host.h"
#include "system/event_manager.h"
#include "update_manager.h"
EVENTS(EVENT_DEFINE);
/* Events go nowhere; the turns of the knob that would reach the plugins are counted. */
int host_knob_events, host_knob_steps;
WEAK void event_manager_dispatch(const char* event, EVENT_HANDLER_ARG_TYPE ptr, int value) { (void)ptr; if (event == EVT_KNOB_TURN) { host_knob_events++; host_knob_steps += value; } }
/* The settings saver (system/config_saver.h), without its task: render.c says how a save ended. */
int host_save_ended;
WEAK bool config_saver_take_changed(esp_err_t* result) { int e = host_save_ended; host_save_ended = 0; *result = e < 0 ? ESP_FAIL : ESP_OK; return e != 0; }
WEAK const char* _(const char* s) { return s; }
/* No update is ever found, unless render.c says otherwise. */
int host_online_update = UM_UPDATE_NOT_AVAILABLE;
WEAK um_update_status_t update_manager_check_online_updates(void) { return (um_update_status_t)host_online_update; }
