/**
 * The SD writer's queue (src/util/sd_jobs.c): order, latest content wins for a waiting file, a file
 * being written is never replaced, a full queue refuses.
 */
#include "../../src/util/sd_jobs.c"

#include <unity.h>

static sd_job_t job(const char* path, const char* data) {
    sd_job_t j = { .kind = SD_JOB_TEXT, .path = (char*)path, .data = (void*)data, .len = 1 };
    return j;
}

void test_sd_jobs_run_in_order(void) {
    sd_jobs_t q;
    sd_job_t out, replaced;
    sd_jobs_init(&q);
    TEST_ASSERT_FALSE(sd_jobs_take(&q, &out));
    sd_job_t a = job("/sd/a", "1"), b = job("/sd/b", "2");
    TEST_ASSERT_EQUAL(SD_JOBS_ADDED, sd_jobs_put(&q, &a, &replaced));
    TEST_ASSERT_EQUAL(SD_JOBS_ADDED, sd_jobs_put(&q, &b, &replaced));
    TEST_ASSERT_TRUE(sd_jobs_take(&q, &out));
    TEST_ASSERT_EQUAL_STRING("/sd/a", out.path);
    TEST_ASSERT_TRUE(sd_jobs_take(&q, &out));
    TEST_ASSERT_EQUAL_STRING("/sd/b", out.path);
    TEST_ASSERT_FALSE(sd_jobs_take(&q, &out));
}

void test_sd_jobs_latest_content_wins_while_waiting(void) {
    sd_jobs_t q;
    sd_job_t out, replaced;
    sd_jobs_init(&q);
    sd_job_t a1 = job("/sd/plugincfg/a.json", "old"), b = job("/sd/b", "b");
    sd_job_t a2 = job("/sd/plugincfg/a.json", "new");
    sd_jobs_put(&q, &a1, &replaced);
    sd_jobs_put(&q, &b, &replaced);
    TEST_ASSERT_EQUAL(SD_JOBS_REPLACED, sd_jobs_put(&q, &a2, &replaced));
    // The old job is handed back to be freed; the new one keeps the old one's place.
    TEST_ASSERT_EQUAL_STRING("old", replaced.data);
    TEST_ASSERT_EQUAL_size_t(2, q.count);
    TEST_ASSERT_TRUE(sd_jobs_take(&q, &out));
    TEST_ASSERT_EQUAL_STRING("new", out.data);
    TEST_ASSERT_TRUE(sd_jobs_take(&q, &out));
    TEST_ASSERT_EQUAL_STRING("/sd/b", out.path);
}

void test_sd_jobs_a_file_being_written_is_not_replaced(void) {
    sd_jobs_t q;
    sd_job_t out, replaced;
    sd_jobs_init(&q);
    sd_job_t a1 = job("/sd/a", "first"), a2 = job("/sd/a", "second");
    sd_jobs_put(&q, &a1, &replaced);
    TEST_ASSERT_TRUE(sd_jobs_take(&q, &out)); // the writer has it now
    TEST_ASSERT_EQUAL(SD_JOBS_ADDED, sd_jobs_put(&q, &a2, &replaced));
    TEST_ASSERT_TRUE(sd_jobs_take(&q, &out));
    TEST_ASSERT_EQUAL_STRING("second", out.data);
}

void test_sd_jobs_full_queue_refuses_new_files_only(void) {
    sd_jobs_t q;
    sd_job_t out, replaced;
    static const char* const paths[] = { "/sd/0", "/sd/1", "/sd/2", "/sd/3", "/sd/4" };
    sd_jobs_init(&q);
    for (int i = 0; i < SD_JOBS_SLOTS; i++) {
        sd_job_t j = job(paths[i], "x");
        TEST_ASSERT_EQUAL(SD_JOBS_ADDED, sd_jobs_put(&q, &j, &replaced));
    }
    sd_job_t extra = job(paths[SD_JOBS_SLOTS], "x");
    TEST_ASSERT_EQUAL(SD_JOBS_FULL, sd_jobs_put(&q, &extra, &replaced));
    TEST_ASSERT_EQUAL_size_t(SD_JOBS_SLOTS, q.count);
    // A newer version of a waiting file still gets in.
    sd_job_t again = job(paths[1], "y");
    TEST_ASSERT_EQUAL(SD_JOBS_REPLACED, sd_jobs_put(&q, &again, &replaced));
    // Taking one makes room; the ring wraps.
    TEST_ASSERT_TRUE(sd_jobs_take(&q, &out));
    TEST_ASSERT_EQUAL(SD_JOBS_ADDED, sd_jobs_put(&q, &extra, &replaced));
    for (int i = 1; i <= SD_JOBS_SLOTS; i++) {
        TEST_ASSERT_TRUE(sd_jobs_take(&q, &out));
        TEST_ASSERT_EQUAL_STRING(paths[i], out.path);
    }
    TEST_ASSERT_FALSE(sd_jobs_take(&q, &out));
}
