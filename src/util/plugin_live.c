#include "util/plugin_live.h"

const char* plugin_live_code(plugin_live_result_t result) {
    switch (result) {
    case PLUGIN_LIVE_LOADED: return NULL;
    case PLUGIN_LIVE_LOW_MEMORY: return "low_memory";
    case PLUGIN_LIVE_SESSION_ACTIVE: return "session_active";
    case PLUGIN_LIVE_IN_USE: return "in_use";
    case PLUGIN_LIVE_LOAD_FAILED: return "load_failed";
    case PLUGIN_LIVE_BUSY: return "busy";
    case PLUGIN_LIVE_UPDATING: return "updating";
    case PLUGIN_LIVE_PENDING: return "pending";
    }
    return "load_failed";
}

uint32_t plugin_live_heap_needed(uint32_t file_size, uint32_t largest_part) {
    // A file is at most 48 KB (TRANSFER_PLUGIN_MAX_BYTES); saturate anyway rather than wrap.
    uint64_t peak = largest_part == 0
                        ? (uint64_t)PLUGIN_LIVE_WHOLE_FACTOR * file_size
                        : (uint64_t)file_size + (uint64_t)PLUGIN_LIVE_PART_FACTOR * largest_part;
    uint64_t need = (uint64_t)PLUGIN_LIVE_RESERVE_BYTES + peak + PLUGIN_LIVE_SLACK_BYTES;
    return need > UINT32_MAX ? UINT32_MAX : (uint32_t)need;
}

uint32_t plugin_live_block_needed(uint32_t file_size, uint32_t largest_part) {
    uint64_t text = (largest_part == 0 ? (uint64_t)file_size : (uint64_t)largest_part) + 64u;
    if (text < PLUGIN_LIVE_MIN_BLOCK_BYTES) text = PLUGIN_LIVE_MIN_BLOCK_BYTES;
    return text > UINT32_MAX ? UINT32_MAX : (uint32_t)text;
}

bool plugin_live_heap_ok(
    uint32_t free_heap, uint32_t largest_block, uint32_t file_size, uint32_t largest_part
) {
    return free_heap >= plugin_live_heap_needed(file_size, largest_part) &&
           largest_block >= plugin_live_block_needed(file_size, largest_part);
}

bool plugin_live_busy(const plugin_live_box_t* box) {
    return box->state != PLUGIN_LIVE_IDLE;
}

bool plugin_live_post(plugin_live_box_t* box) {
    if (box->state != PLUGIN_LIVE_IDLE) return false;
    box->state = PLUGIN_LIVE_POSTED;
    box->abandoned = false;
    box->result = PLUGIN_LIVE_LOADED;
    return true;
}

bool plugin_live_take(plugin_live_box_t* box) {
    if (box->state != PLUGIN_LIVE_POSTED) return false;
    box->state = PLUGIN_LIVE_RUNNING;
    return true;
}

bool plugin_live_finish(plugin_live_box_t* box, plugin_live_result_t result) {
    if (box->state != PLUGIN_LIVE_RUNNING) return false;
    if (box->abandoned) {
        box->state = PLUGIN_LIVE_IDLE;
        box->abandoned = false;
        return false;
    }
    box->result = result;
    box->state = PLUGIN_LIVE_DONE;
    return true;
}

bool plugin_live_withdraw(plugin_live_box_t* box) {
    if (box->state != PLUGIN_LIVE_POSTED) return false;
    box->state = PLUGIN_LIVE_IDLE;
    return true;
}

void plugin_live_abandon(plugin_live_box_t* box) {
    if (box->state == PLUGIN_LIVE_RUNNING) {
        box->abandoned = true;
    } else if (box->state == PLUGIN_LIVE_DONE || box->state == PLUGIN_LIVE_POSTED) {
        // Finished meanwhile, or never taken: nothing will collect it.
        box->state = PLUGIN_LIVE_IDLE;
        box->abandoned = false;
    }
}

bool plugin_live_collect(plugin_live_box_t* box, plugin_live_result_t* result) {
    if (box->state != PLUGIN_LIVE_DONE) return false;
    *result = box->result;
    box->state = PLUGIN_LIVE_IDLE;
    return true;
}
