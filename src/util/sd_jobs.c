#include "util/sd_jobs.h"
#include <string.h>

void sd_jobs_init(sd_jobs_t* q) {
    memset(q, 0, sizeof(*q));
}

sd_jobs_put_t sd_jobs_put(sd_jobs_t* q, const sd_job_t* job, sd_job_t* replaced) {
    for (size_t i = 0; i < q->count; i++) {
        sd_job_t* waiting = &q->slot[(q->head + i) % SD_JOBS_SLOTS];
        if (waiting->path != NULL && job->path != NULL && strcmp(waiting->path, job->path) == 0) {
            *replaced = *waiting;
            *waiting = *job;
            return SD_JOBS_REPLACED;
        }
    }
    if (q->count >= SD_JOBS_SLOTS) return SD_JOBS_FULL;
    q->slot[(q->head + q->count) % SD_JOBS_SLOTS] = *job;
    q->count++;
    return SD_JOBS_ADDED;
}

bool sd_jobs_take(sd_jobs_t* q, sd_job_t* job) {
    if (q->count == 0) return false;
    *job = q->slot[q->head];
    memset(&q->slot[q->head], 0, sizeof(sd_job_t));
    q->head = (q->head + 1) % SD_JOBS_SLOTS;
    q->count--;
    return true;
}
