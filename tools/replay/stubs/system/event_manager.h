#ifndef __system__event_manager_h
#define __system__event_manager_h
// The firmware's header defines every event name in each file that includes it and leaves the
// linker to merge them (common symbols). WebAssembly has no common symbols, so the names are
// declared here and defined once, in host.c. They are still the firmware's own list
// (system/events.h), and the control code only dispatches.
#include "system/events.h"

#define EVENT_DECL(evt) extern const char* evt
#define EVENT_DEFINE(evt) const char* evt = #evt
#define EVENT_HANDLER_ARG_TYPE void*

extern const char* EVT_ALL;
EVENTS(EVENT_DECL);

void event_manager_dispatch(
    const char* event, EVENT_HANDLER_ARG_TYPE event_arg_ptr, int event_arg_int
);

#endif
