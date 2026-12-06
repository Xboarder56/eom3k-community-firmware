/* Settings saves, events, translations, updates: no-ops. The event names are the firmware's own. */
#include "host.h"
#include "system/event_manager.h"
#include "update_manager.h"
EVENTS(EVENT_DEFINE);
WEAK const char* _(const char* s) { return s; }
/* No update is ever found. */
WEAK um_update_status_t update_manager_check_online_updates(void) { return UM_UPDATE_NOT_AVAILABLE; }
