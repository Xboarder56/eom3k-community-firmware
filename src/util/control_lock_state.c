#include "util/control_lock_state.h"

#include <string.h>

static void copy_cut(char* to, size_t size, const char* from) {
    if (from == NULL) from = "";
    strncpy(to, from, size - 1);
    to[size - 1] = '\0';
}

void control_lock_state_init(control_lock_state_t* s) {
    s->locked = false;
    s->reason[0] = '\0';
    s->owner[0] = '\0';
}

void control_lock_state_engage(control_lock_state_t* s, const char* reason, const char* owner) {
    s->locked = true;
    copy_cut(s->reason, sizeof(s->reason), reason);
    copy_cut(s->owner, sizeof(s->owner), owner);
}

bool control_lock_state_release(control_lock_state_t* s) {
    bool was = s->locked;
    s->locked = false;
    s->reason[0] = '\0';
    s->owner[0] = '\0';
    return was;
}

bool control_lock_state_release_if_owner(control_lock_state_t* s, const char* owner) {
    if (!s->locked || owner == NULL || owner[0] == '\0' || s->owner[0] == '\0') return false;
    // Compared as engage stored it: cut to the same length.
    if (strncmp(s->owner, owner, sizeof(s->owner) - 1) != 0) return false;
    return control_lock_state_release(s);
}
