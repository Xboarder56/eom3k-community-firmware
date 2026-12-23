#include "util/firmware_job.h"

_Static_assert(FIRMWARE_ERASE_STEP % FIRMWARE_SECTOR == 0, "a step is whole sectors");

static void _end(firmware_job_t* job, const firmware_flash_t* flash, const char* why) {
    if (job->open) flash->abort(flash->ctx);
    job->open = false;
    job->result = why;
    job->state = FIRMWARE_JOB_ENDING;
}

bool firmware_job_start(firmware_job_t* job, firmware_image_t* image, uint32_t client, uint32_t now_ms) {
    if (job->state != FIRMWARE_JOB_IDLE) return false;
    *job = (firmware_job_t){
        .state = FIRMWARE_JOB_PREPARING,
        .upload = image != NULL,
        .client = client,
        .last_ms = now_ms,
        .size = image != NULL ? image->size : 0,
        .image = image,
    };
    return true;
}

bool firmware_job_take(firmware_job_t* job) {
    if (job->state != FIRMWARE_JOB_PREPARING || job->taken) return false;
    job->taken = true;
    return true;
}

void firmware_job_prepared(
    firmware_job_t* job, const firmware_flash_t* flash, const char* error, uint32_t now_ms
) {
    if (job->state != FIRMWARE_JOB_PREPARING) return;
    // A client that cancelled or left meanwhile: job->result has said which already.
    if (job->cancelled) {
        _end(job, flash, job->result);
    } else if (error != NULL) {
        _end(job, flash, error);
    } else if (!job->upload) {
        job->state = FIRMWARE_JOB_DOWNLOADING;
    } else {
        // Never 0, which the flash's begin would take for "all of the partition": an image has
        // bytes.
        uint32_t first = firmware_job_erase_len(0, job->size, FIRMWARE_ERASE_STEP);
        if (first == 0 || !flash->begin(flash->ctx, first)) {
            _end(job, flash, "flash_failed");
        } else {
            job->open = true;
            job->erased = first;
            job->last_ms = now_ms;
            job->state = FIRMWARE_JOB_RECEIVING;
        }
    }
}

uint32_t firmware_job_erase_len(uint32_t erased, uint32_t size, uint32_t step) {
    // In 64 bits: no size or place can wrap them.
    uint64_t limit = ((uint64_t)size + FIRMWARE_SECTOR - 1) / FIRMWARE_SECTOR * FIRMWARE_SECTOR;
    uint64_t end = ((uint64_t)erased / step + 1) * step;
    if (end > limit) end = limit;
    return end > erased ? (uint32_t)(end - erased) : 0;
}

const char* firmware_job_piece(
    firmware_job_t* job, const firmware_flash_t* flash, uint32_t client, uint32_t offset,
    const uint8_t* data, size_t len, uint32_t now_ms
) {
    if (job->state != FIRMWARE_JOB_RECEIVING || job->client != client) return "no_upload";
    if (offset != job->done) return "bad_offset";
    if (len == 0 || len > FIRMWARE_PIECE_MAX || len > job->size - job->done) return "invalid_argument";

    // Before it is written: nothing of another file gets into the flash.
    if (!firmware_image_follow(job->image, offset, data, len)) {
        _end(job, flash, "verify_failed");
        return job->result;
    }
    // A step ahead: the pieces that follow find their flash erased. The piece ends within the
    // image (checked above), so within its sectors: there is a step to erase (0 would never end
    // this).
    while (job->erased < job->done + (uint32_t)len) {
        uint32_t step = firmware_job_erase_len(job->erased, job->size, FIRMWARE_ERASE_STEP);
        if (step == 0 || !flash->erase(flash->ctx, job->erased, step)) {
            _end(job, flash, "flash_failed");
            return job->result;
        }
        job->erased += step;
    }
    if (!flash->write(flash->ctx, data, len)) {
        _end(job, flash, "flash_failed");
        return job->result;
    }
    job->done += (uint32_t)len;
    job->last_ms = now_ms;
    if (job->done == job->size) job->state = FIRMWARE_JOB_VERIFYING;
    return NULL;
}

bool firmware_job_cancel(
    firmware_job_t* job, const firmware_flash_t* flash, uint32_t client, const char* why
) {
    if (job->upload && job->client != client) return false;
    switch (job->state) {
    case FIRMWARE_JOB_RECEIVING: _end(job, flash, why); return true;
    case FIRMWARE_JOB_PREPARING:
    case FIRMWARE_JOB_DOWNLOADING:
        job->cancelled = true;
        job->result = why;
        return true;
    default: return false;
    }
}

void firmware_job_poll(firmware_job_t* job, const firmware_flash_t* flash, uint32_t now_ms) {
    if (job->state == FIRMWARE_JOB_RECEIVING && now_ms - job->last_ms >= FIRMWARE_IDLE_MS) {
        _end(job, flash, "timeout");
    }
}

const char* firmware_job_install(const firmware_flash_t* flash) {
    if (!flash->finish(flash->ctx)) return "verify_failed";
    return flash->set_boot(flash->ctx) ? NULL : "flash_failed";
}

bool firmware_job_downloaded(firmware_job_t* job) {
    if (job->state != FIRMWARE_JOB_DOWNLOADING || job->cancelled) return false;
    job->state = FIRMWARE_JOB_VERIFYING;
    return true;
}

void firmware_job_installed(firmware_job_t* job, const char* error) {
    if (job->state != FIRMWARE_JOB_VERIFYING && job->state != FIRMWARE_JOB_DOWNLOADING) return;
    job->open = false; // finish ended the writing, whatever it found
    // A cancelled download ends with an error of its own; job->result has said why already.
    if (error == NULL || !job->cancelled) job->result = error;
    job->state = error == NULL ? FIRMWARE_JOB_RESTARTING : FIRMWARE_JOB_ENDING;
}

void firmware_job_left(firmware_job_t* job) {
    if (job->state != FIRMWARE_JOB_ENDING) return;
    job->state = FIRMWARE_JOB_IDLE;
    job->image = NULL;
}

const char* firmware_job_state_name(firmware_job_state_t state) {
    static const char* const names[] = { "idle",      "preparing",  "receiving", "downloading",
                                         "verifying", "restarting", "ending" };
    return names[state];
}
