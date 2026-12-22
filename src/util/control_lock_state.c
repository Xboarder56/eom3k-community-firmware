#include "util/control_lock_state.h"
#include "util/name_cut.h"

#include <string.h>

// By bytes, wherever that falls: control_lock_state_held_by() compares the owner's name so.
static void copy_cut(char* to, size_t size, const char* from) {
    if (from == NULL) from = "";
    strncpy(to, from, size - 1);
    to[size - 1] = '\0';
}

void control_lock_state_init(control_lock_state_t* s) {
    s->locked = false;
    s->reason[0] = '\0';
    s->owner[0] = '\0';
    s->seq = 0;
}

void control_lock_state_engage(control_lock_state_t* s, const char* reason, const char* owner) {
    s->locked = true;
    // Shown and sent to clients: never cut inside a character.
    name_cut(s->reason, sizeof(s->reason), reason);
    copy_cut(s->owner, sizeof(s->owner), owner);
    s->seq++;
}

bool control_lock_state_release(control_lock_state_t* s) {
    bool was = s->locked;
    s->locked = false;
    s->reason[0] = '\0';
    s->owner[0] = '\0';
    if (was) s->seq++;
    return was;
}

bool control_lock_state_held_by(const control_lock_state_t* s, const char* owner) {
    if (!s->locked || owner == NULL || owner[0] == '\0' || s->owner[0] == '\0') return false;
    // Compared as engage stored it: cut to the same length.
    return strncmp(s->owner, owner, sizeof(s->owner) - 1) == 0;
}

bool control_lock_state_release_if_owner(control_lock_state_t* s, const char* owner) {
    if (!control_lock_state_held_by(s, owner)) return false;
    return control_lock_state_release(s);
}

void control_lock_state_snapshot(const control_lock_state_t* s, control_lock_snapshot_t* out) {
    out->locked = s->locked;
    memcpy(out->reason, s->reason, sizeof(out->reason));
    out->seq = s->seq;
}

void control_lock_publish(
    control_lock_snapshot_t* snap,
    uint32_t (*seq_now)(void* ctx),
    void (*take)(control_lock_snapshot_t* out, void* ctx),
    void (*send)(const control_lock_snapshot_t* snap, void* ctx),
    void* ctx
) {
    for (;;) {
        send(snap, ctx);
        if (seq_now(ctx) == snap->seq) return;
        take(snap, ctx);
    }
}
