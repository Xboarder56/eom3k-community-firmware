/**
 * The control lock's owner (src/util/control_lock_state.c): turning a plugin off releases the
 * lock only if that plugin was the last to engage it.
 */
#include "../../src/util/control_lock_state.c"

#include <unity.h>

void test_control_lock_owner_turned_off_unlocks(void) {
    control_lock_state_t s;
    control_lock_state_init(&s);
    control_lock_state_engage(&s, "smart-lock: Session", "smart-lock");
    TEST_ASSERT_TRUE(s.locked);
    TEST_ASSERT_EQUAL_STRING("smart-lock: Session", s.reason);
    TEST_ASSERT_TRUE(control_lock_state_release_if_owner(&s, "smart-lock"));
    TEST_ASSERT_FALSE(s.locked);
    TEST_ASSERT_EQUAL_STRING("", s.reason);
    // Once is enough: nothing left to release.
    TEST_ASSERT_FALSE(control_lock_state_release_if_owner(&s, "smart-lock"));
}

void test_control_lock_other_plugin_turned_off_keeps_lock(void) {
    control_lock_state_t s;
    control_lock_state_init(&s);
    control_lock_state_engage(&s, "a: x", "plugin-a");
    TEST_ASSERT_FALSE(control_lock_state_release_if_owner(&s, "plugin-b"));
    TEST_ASSERT_FALSE(control_lock_state_release_if_owner(&s, "plugin"));
    TEST_ASSERT_FALSE(control_lock_state_release_if_owner(&s, "Plugin-A"));
    TEST_ASSERT_FALSE(control_lock_state_release_if_owner(&s, ""));
    TEST_ASSERT_FALSE(control_lock_state_release_if_owner(&s, NULL));
    TEST_ASSERT_TRUE(s.locked);
    // The last engager wins.
    control_lock_state_engage(&s, "b: y", "plugin-b");
    TEST_ASSERT_FALSE(control_lock_state_release_if_owner(&s, "plugin-a"));
    TEST_ASSERT_TRUE(s.locked);
    TEST_ASSERT_TRUE(control_lock_state_release_if_owner(&s, "plugin-b"));
    TEST_ASSERT_FALSE(s.locked);
}

void test_control_lock_without_owner_never_released_by_owner(void) {
    control_lock_state_t s;
    control_lock_state_init(&s);
    control_lock_state_engage(&s, "plugin-a: x", "plugin-a");
    // setLock after the plugin: the lock is no longer the plugin's.
    control_lock_state_engage(&s, "Remote lock", NULL);
    TEST_ASSERT_FALSE(control_lock_state_release_if_owner(&s, "plugin-a"));
    TEST_ASSERT_TRUE(s.locked);
    control_lock_state_engage(&s, "Remote lock", "");
    TEST_ASSERT_FALSE(control_lock_state_release_if_owner(&s, "plugin-a"));
    TEST_ASSERT_TRUE(s.locked);
}

void test_control_lock_escape_clears_owner(void) {
    control_lock_state_t s;
    control_lock_state_init(&s);
    control_lock_state_engage(&s, "plugin-a: x", "plugin-a");
    // BACK+OK held (and unlock_controls, setLock false): control_lock_release.
    TEST_ASSERT_TRUE(control_lock_state_release(&s));
    TEST_ASSERT_FALSE(s.locked);
    TEST_ASSERT_EQUAL_STRING("", s.owner);
    TEST_ASSERT_FALSE(control_lock_state_release(&s));
    // Locked again by setLock: turning plugin-a off now leaves it.
    control_lock_state_engage(&s, "Remote lock", NULL);
    TEST_ASSERT_FALSE(control_lock_state_release_if_owner(&s, "plugin-a"));
    TEST_ASSERT_TRUE(s.locked);
}

void test_control_lock_long_names_compare_cut(void) {
    control_lock_state_t s;
    control_lock_state_init(&s);
    // 40 bytes: kept as 32, and compared as 32 on the other side too.
    const char* name = "a-plugin-with-a-rather-long-name-0123456";
    control_lock_state_engage(&s, "r", name);
    TEST_ASSERT_EQUAL_size_t(CONTROL_LOCK_OWNER_MAX - 1, strlen(s.owner));
    TEST_ASSERT_TRUE(control_lock_state_release_if_owner(&s, name));
    TEST_ASSERT_FALSE(s.locked);
}

// The reason goes into WebSocket messages, which must be valid UTF-8: a cut never splits a character.
void test_control_lock_reason_is_never_cut_inside_a_character(void) {
    control_lock_state_t s;
    control_lock_state_init(&s);
    char reason[CONTROL_LOCK_REASON_MAX + 8];
    // Two bytes at 62 and 63: the second does not fit.
    memset(reason, 'a', sizeof(reason));
    strcpy(reason + 62, "\xC3\xA9!");
    control_lock_state_engage(&s, reason, NULL);
    TEST_ASSERT_EQUAL_size_t(62, strlen(s.reason));
    // Four bytes at 60 to 63.
    strcpy(reason + 60, "\xF0\x9F\x94\x92!");
    control_lock_state_engage(&s, reason, NULL);
    TEST_ASSERT_EQUAL_size_t(60, strlen(s.reason));
    // At 59 to 62 it fits.
    strcpy(reason + 59, "\xF0\x9F\x94\x92!");
    control_lock_state_engage(&s, reason, NULL);
    TEST_ASSERT_EQUAL_size_t(63, strlen(s.reason));
    control_lock_state_engage(&s, NULL, NULL);
    TEST_ASSERT_EQUAL_STRING("", s.reason);
}

// The owner's name stays cut by bytes, so that it compares equal when it is cut inside a character.
void test_control_lock_owner_cut_inside_a_character_still_matches(void) {
    control_lock_state_t s;
    control_lock_state_init(&s);
    const char* name = "0123456789012345678901234567890\xC3\xA9-lock"; // 31 bytes, then 2
    control_lock_state_engage(&s, "r", name);
    TEST_ASSERT_TRUE(control_lock_state_held_by(&s, name));
    TEST_ASSERT_TRUE(control_lock_state_release_if_owner(&s, name));
}

// Every change moves seq on; a release that unlocked nothing does not.
void test_control_lock_seq_moves_on_each_change(void) {
    control_lock_state_t s;
    control_lock_state_init(&s);
    uint32_t seq = s.seq;
    control_lock_state_engage(&s, "a: x", "a");
    TEST_ASSERT_TRUE(s.seq != seq);
    seq = s.seq;
    control_lock_state_engage(&s, "a: x", "a"); // locked again: reported again
    TEST_ASSERT_TRUE(s.seq != seq);
    seq = s.seq;
    TEST_ASSERT_FALSE(control_lock_state_release_if_owner(&s, "b"));
    TEST_ASSERT_EQUAL_UINT32(seq, s.seq);
    TEST_ASSERT_TRUE(control_lock_state_release(&s));
    TEST_ASSERT_TRUE(s.seq != seq);
    seq = s.seq;
    TEST_ASSERT_FALSE(control_lock_state_release(&s));
    TEST_ASSERT_EQUAL_UINT32(seq, s.seq);
}

void test_control_lock_held_by(void) {
    control_lock_state_t s;
    control_lock_state_init(&s);
    TEST_ASSERT_FALSE(control_lock_state_held_by(&s, "a"));
    control_lock_state_engage(&s, "a: x", "a");
    TEST_ASSERT_TRUE(control_lock_state_held_by(&s, "a"));
    TEST_ASSERT_FALSE(control_lock_state_held_by(&s, "A"));
    TEST_ASSERT_FALSE(control_lock_state_held_by(&s, "b"));
    TEST_ASSERT_FALSE(control_lock_state_held_by(&s, NULL));
    // setLock with a reason that looks like a plugin's: no plugin holds it.
    control_lock_state_engage(&s, "a: x", NULL);
    TEST_ASSERT_FALSE(control_lock_state_held_by(&s, "a"));
}

// The snapshot is a copy: a change after it leaves it as it was (the event's reason).
void test_control_lock_snapshot_is_a_copy(void) {
    control_lock_state_t s;
    control_lock_snapshot_t snap;
    control_lock_state_init(&s);
    control_lock_state_engage(&s, "a: Session", "a");
    control_lock_state_snapshot(&s, &snap);
    control_lock_state_release(&s);
    control_lock_state_engage(&s, "Remote lock", NULL);
    TEST_ASSERT_TRUE(snap.locked);
    TEST_ASSERT_EQUAL_STRING("a: Session", snap.reason);
    TEST_ASSERT_TRUE(snap.seq != s.seq);
}

// Two tasks' reports, interleaved: the state as shared, and what went out, in order.
typedef struct {
    control_lock_state_t state;
    control_lock_snapshot_t sent[8];
    int count;
    // Run once, inside the next send: the other task changes the state and reports it first.
    void (*other)(void);
} publish_sim_t;

static publish_sim_t _sim;

static uint32_t sim_seq(void* ctx) {
    (void)ctx;
    return _sim.state.seq;
}

static void sim_take(control_lock_snapshot_t* out, void* ctx) {
    (void)ctx;
    control_lock_state_snapshot(&_sim.state, out);
}

static void sim_send(const control_lock_snapshot_t* snap, void* ctx) {
    (void)ctx;
    if (_sim.other != NULL) {
        void (*other)(void) = _sim.other;
        _sim.other = NULL;
        other();
    }
    TEST_ASSERT_TRUE(_sim.count < 8);
    _sim.sent[_sim.count++] = *snap;
}

static void other_engages(void) {
    control_lock_snapshot_t b;
    control_lock_state_engage(&_sim.state, "b: Session", "b");
    control_lock_state_snapshot(&_sim.state, &b);
    control_lock_publish(&b, sim_seq, sim_take, sim_send, NULL);
}

// Release on task A, engage on task B, B's report out before A's: A reports again, so the last
// lock_changed says locked, with B's reason (before: unlocked while locked).
void test_control_lock_publish_last_report_is_the_state(void) {
    memset(&_sim, 0, sizeof(_sim));
    control_lock_state_init(&_sim.state);
    control_lock_state_engage(&_sim.state, "a: x", "a");

    control_lock_snapshot_t a;
    TEST_ASSERT_TRUE(control_lock_state_release(&_sim.state));
    control_lock_state_snapshot(&_sim.state, &a);
    _sim.other = other_engages;
    control_lock_publish(&a, sim_seq, sim_take, sim_send, NULL);

    TEST_ASSERT_EQUAL_INT(3, _sim.count);
    TEST_ASSERT_TRUE(_sim.sent[0].locked); // B's
    TEST_ASSERT_FALSE(_sim.sent[1].locked); // A's, now stale
    TEST_ASSERT_TRUE(_sim.sent[2].locked); // A again, the state
    TEST_ASSERT_EQUAL_STRING("b: Session", _sim.sent[2].reason);
    TEST_ASSERT_EQUAL_UINT32(_sim.state.seq, _sim.sent[2].seq);
}

// No change meanwhile: one report.
void test_control_lock_publish_once_when_unchanged(void) {
    memset(&_sim, 0, sizeof(_sim));
    control_lock_state_init(&_sim.state);
    control_lock_snapshot_t a;
    control_lock_state_engage(&_sim.state, "a: x", "a");
    control_lock_state_snapshot(&_sim.state, &a);
    control_lock_publish(&a, sim_seq, sim_take, sim_send, NULL);
    TEST_ASSERT_EQUAL_INT(1, _sim.count);
    TEST_ASSERT_TRUE(_sim.sent[0].locked);
    TEST_ASSERT_EQUAL_STRING("a: x", _sim.sent[0].reason);
}
