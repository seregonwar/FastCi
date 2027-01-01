/* FastCi - unit tests for the distributed scheduler state machine. */
#include "fastci/dist_archive.h"
#include "fastci/dist_sched.h"
#include "fastci/err.h"
#include "fastci/os.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_failures = 0;

#define EXPECT_TRUE(cond)                                                        \
    do {                                                                         \
        if (!(cond)) {                                                           \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);      \
            g_failures++;                                                        \
        }                                                                        \
    } while (0)

#define EXPECT_EQ_U64(a, b) EXPECT_TRUE((uint64_t)(a) == (uint64_t)(b))
#define EXPECT_RC(call, expected) EXPECT_EQ_U64((uint64_t)(call), (uint64_t)(expected))

static void make_caps(fci_dist_caps_t *caps, const char *os, const char *arch,
                      const char *compiler_id) {
    memset(caps, 0, sizeof(*caps));
    (void)snprintf(caps->os, sizeof(caps->os), "%s", os);
    (void)snprintf(caps->arch, sizeof(caps->arch), "%s", arch);
    (void)snprintf(caps->compiler_id, sizeof(caps->compiler_id), "%s", compiler_id);
}

static void make_key(char out[FCI_DIST_KEY_CAP], char c) {
    memset(out, c, 64U);
    out[64] = '\0';
}

static fci_dist_sched_t *make_sched(uint32_t jobs, uint32_t workers,
                                    uint64_t job_ttl, uint64_t worker_ttl) {
    fci_dist_sched_t *s = NULL;
    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64((uint64_t)fci_dist_sched_create(jobs, workers, job_ttl, worker_ttl,
                                                 &s, &err),
                  (uint64_t)FCI_OK);
    return s;
}

static void test_lifecycle(void) {
    fci_dist_sched_t *s = make_sched(8U, 4U, 10000U, 5000U);
    EXPECT_TRUE(s != NULL);
    if (s == NULL) return;
    fci_dist_caps_t caps;
    make_caps(&caps, "linux", "x86_64", "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa");
    char req[FCI_DIST_KEY_CAP], in[FCI_DIST_KEY_CAP], obj[FCI_DIST_KEY_CAP];
    make_key(req, '1');
    make_key(in, '2');
    make_key(obj, '3');
    EXPECT_RC(fci_dist_sched_register_worker(s, "w1", &caps, 1U, 0), FCI_DIST_OK);
    uint64_t id = 0;
    EXPECT_RC(fci_dist_sched_submit(s, &caps, req, in, 1000U, 0, &id), FCI_DIST_OK);
    EXPECT_TRUE(id != 0U);
    fci_dist_job_view_t view;
    EXPECT_RC(fci_dist_sched_get(s, id, 0, &view), FCI_DIST_OK);
    EXPECT_EQ_U64(view.state, FCI_DIST_JOB_PENDING);
    EXPECT_RC(fci_dist_sched_next_job(s, "w1", 1, &view), FCI_DIST_OK);
    EXPECT_EQ_U64(view.id, id);
    EXPECT_EQ_U64(view.state, FCI_DIST_JOB_RUNNING);
    EXPECT_RC(fci_dist_sched_complete(s, "w1", id, obj, 0, 2), FCI_DIST_OK);
    EXPECT_RC(fci_dist_sched_get(s, id, 2, &view), FCI_DIST_OK);
    EXPECT_EQ_U64(view.state, FCI_DIST_JOB_DONE);
    EXPECT_EQ_U64(view.exit_code, 0U);
    EXPECT_TRUE(strcmp(view.object_key, obj) == 0);
    EXPECT_RC(fci_dist_sched_complete(s, "w1", id, obj, 0, 3), FCI_DIST_DUPLICATE);
    fci_dist_job_view_t none;
    EXPECT_RC(fci_dist_sched_next_job(s, "w1", 3, &none), FCI_DIST_NO_JOB);
    EXPECT_EQ_U64(fci_dist_sched_job_count(s), 1U);
    uint32_t je = 0U, we = 0U;
    EXPECT_RC(fci_dist_sched_reap(s, 10000U + 11000U, &je, &we), FCI_DIST_OK);
    EXPECT_EQ_U64(fci_dist_sched_job_count(s), 0U);
    EXPECT_TRUE(je <= 1U);
    fci_dist_sched_destroy(s);
}

static void test_capability_mismatch(void) {
    fci_dist_sched_t *s = make_sched(4U, 2U, 0U, 0U);
    EXPECT_TRUE(s != NULL);
    if (s == NULL) return;
    fci_dist_caps_t a, b;
    make_caps(&a, "linux", "x86_64", "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa");
    make_caps(&b, "linux", "aarch64", "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa");
    char req[FCI_DIST_KEY_CAP], in[FCI_DIST_KEY_CAP];
    make_key(req, 'a');
    make_key(in, 'b');
    EXPECT_RC(fci_dist_sched_register_worker(s, "w1", &a, 1U, 0), FCI_DIST_OK);
    uint64_t id = 0;
    EXPECT_RC(fci_dist_sched_submit(s, &b, req, in, 1000U, 0, &id), FCI_DIST_OK);
    fci_dist_job_view_t view;
    EXPECT_RC(fci_dist_sched_next_job(s, "w1", 1, &view), FCI_DIST_NO_JOB);
    fci_dist_sched_destroy(s);
}

static void test_slots_and_fifo(void) {
    fci_dist_sched_t *s = make_sched(8U, 2U, 0U, 0U);
    EXPECT_TRUE(s != NULL);
    if (s == NULL) return;
    fci_dist_caps_t c;
    make_caps(&c, "linux", "x86_64", "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb");
    char r1[FCI_DIST_KEY_CAP], r2[FCI_DIST_KEY_CAP], in[FCI_DIST_KEY_CAP];
    make_key(r1, '1');
    make_key(r2, '2');
    make_key(in, '3');
    EXPECT_RC(fci_dist_sched_register_worker(s, "w1", &c, 1U, 0), FCI_DIST_OK);
    uint64_t id1 = 0, id2 = 0;
    EXPECT_RC(fci_dist_sched_submit(s, &c, r1, in, 5000U, 0, &id1), FCI_DIST_OK);
    EXPECT_RC(fci_dist_sched_submit(s, &c, r2, in, 5000U, 0, &id2), FCI_DIST_OK);
    EXPECT_TRUE(id1 < id2);
    fci_dist_job_view_t v;
    EXPECT_RC(fci_dist_sched_next_job(s, "w1", 1, &v), FCI_DIST_OK);
    EXPECT_EQ_U64(v.id, id1);
    EXPECT_RC(fci_dist_sched_next_job(s, "w1", 1, &v), FCI_DIST_NO_JOB);
    char obj[FCI_DIST_KEY_CAP];
    make_key(obj, '4');
    EXPECT_RC(fci_dist_sched_complete(s, "w1", id1, obj, 0, 2), FCI_DIST_OK);
    EXPECT_RC(fci_dist_sched_next_job(s, "w1", 3, &v), FCI_DIST_OK);
    EXPECT_EQ_U64(v.id, id2);
    fci_dist_sched_destroy(s);
}

static void test_idempotent_submit(void) {
    fci_dist_sched_t *s = make_sched(4U, 1U, 0U, 0U);
    EXPECT_TRUE(s != NULL);
    if (s == NULL) return;
    fci_dist_caps_t c;
    make_caps(&c, "linux", "x86_64", "cccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccc");
    char req[FCI_DIST_KEY_CAP], in[FCI_DIST_KEY_CAP];
    make_key(req, '5');
    make_key(in, '6');
    uint64_t a = 0, b = 0;
    EXPECT_RC(fci_dist_sched_submit(s, &c, req, in, 1000U, 0, &a), FCI_DIST_OK);
    EXPECT_RC(fci_dist_sched_submit(s, &c, req, in, 1000U, 0, &b), FCI_DIST_OK);
    EXPECT_EQ_U64(a, b);
    EXPECT_EQ_U64(fci_dist_sched_job_count(s), 1U);

    char in2[FCI_DIST_KEY_CAP];
    make_key(in2, '7');
    EXPECT_RC(fci_dist_sched_submit(s, &c, req, in2, 1000U, 0, &b), FCI_DIST_INVAL);
    fci_dist_caps_t c2;
    make_caps(&c2, "linux", "aarch64", "cccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccc");
    EXPECT_RC(fci_dist_sched_submit(s, &c2, req, in, 1000U, 0, &b), FCI_DIST_INVAL);
    EXPECT_EQ_U64(fci_dist_sched_job_count(s), 1U);
    fci_dist_sched_destroy(s);
}

static void test_queue_full_and_invalid(void) {
    fci_dist_sched_t *s = make_sched(1U, 1U, 0U, 0U);
    EXPECT_TRUE(s != NULL);
    if (s == NULL) return;
    fci_dist_caps_t c, bad;
    make_caps(&c, "linux", "x86_64", "dddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddd");
    make_caps(&bad, "", "x86_64", "dddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddd");
    char r1[FCI_DIST_KEY_CAP], r2[FCI_DIST_KEY_CAP], in[FCI_DIST_KEY_CAP];
    make_key(r1, '7');
    make_key(r2, '8');
    make_key(in, '9');
    uint64_t id = 0;
    EXPECT_RC(fci_dist_sched_submit(s, &bad, r1, in, 1000U, 0, &id), FCI_DIST_INVAL);
    EXPECT_RC(fci_dist_sched_submit(s, &c, "short", in, 1000U, 0, &id), FCI_DIST_INVAL);
    EXPECT_RC(fci_dist_sched_submit(s, &c, r1, in, 1000U, 0, &id), FCI_DIST_OK);
    EXPECT_RC(fci_dist_sched_submit(s, &c, r2, in, 1000U, 0, &id), FCI_DIST_QUEUE_FULL);
    EXPECT_RC(fci_dist_sched_register_worker(s, "w1", &c, 1U, 0), FCI_DIST_OK);
    EXPECT_RC(fci_dist_sched_register_worker(s, "w1", &c, 0U, 0), FCI_DIST_INVAL);
    EXPECT_RC(fci_dist_sched_register_worker(s, "", &c, 1U, 0), FCI_DIST_INVAL);
    fci_dist_sched_destroy(s);
}

static void test_expiry(void) {
    fci_dist_sched_t *s = make_sched(4U, 2U, 10000U, 1000U);
    EXPECT_TRUE(s != NULL);
    if (s == NULL) return;
    fci_dist_caps_t c;
    make_caps(&c, "linux", "x86_64", "eeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee");
    char req[FCI_DIST_KEY_CAP], in[FCI_DIST_KEY_CAP], obj[FCI_DIST_KEY_CAP];
    make_key(req, 'a');
    make_key(in, 'b');
    make_key(obj, 'c');
    uint64_t id = 0;
    EXPECT_RC(fci_dist_sched_submit(s, &c, req, in, 100U, 0, &id), FCI_DIST_OK);
    uint32_t je = 0U, we = 0U;
    EXPECT_RC(fci_dist_sched_reap(s, 101, &je, &we), FCI_DIST_OK);
    EXPECT_EQ_U64(je, 1U);
    fci_dist_job_view_t v;
    EXPECT_RC(fci_dist_sched_get(s, id, 101, &v), FCI_DIST_OK);
    EXPECT_EQ_U64(v.state, FCI_DIST_JOB_EXPIRED);

    make_key(req, 'd');
    EXPECT_RC(fci_dist_sched_register_worker(s, "w1", &c, 1U, 0), FCI_DIST_OK);
    EXPECT_RC(fci_dist_sched_submit(s, &c, req, in, 100U, 200, &id), FCI_DIST_OK);
    EXPECT_RC(fci_dist_sched_next_job(s, "w1", 201, &v), FCI_DIST_OK);
    EXPECT_RC(fci_dist_sched_reap(s, 302, &je, &we), FCI_DIST_OK);
    EXPECT_EQ_U64(je, 1U);
    EXPECT_RC(fci_dist_sched_complete(s, "w1", id, obj, 0, 303), FCI_DIST_EXPIRED);
    fci_dist_sched_destroy(s);
}

/* Execution timeout_ms is a worker budget: time spent queued before dispatch
 * must not shorten the running job's deadline. Pending jobs keep their original
 * submission deadline as the queue-retention bound. */
static void test_queue_wait_preserves_execution_budget(void) {
    fci_dist_sched_t *s = make_sched(8U, 2U, 10000U, 5000U);
    EXPECT_TRUE(s != NULL);
    if (s == NULL) return;
    fci_dist_caps_t c;
    make_caps(&c, "linux", "x86_64",
              "1212121212121212121212121212121212121212121212121212121212121212");
    char r1[FCI_DIST_KEY_CAP], r2[FCI_DIST_KEY_CAP], r3[FCI_DIST_KEY_CAP];
    char r4[FCI_DIST_KEY_CAP], in[FCI_DIST_KEY_CAP], obj[FCI_DIST_KEY_CAP];
    make_key(r1, 'a');
    make_key(r2, 'b');
    make_key(r3, 'c');
    make_key(r4, 'd');
    make_key(in, 'e');
    make_key(obj, 'f');
    EXPECT_RC(fci_dist_sched_register_worker(s, "w1", &c, 1U, 0), FCI_DIST_OK);

    uint64_t id1 = 0U, id2 = 0U;
    EXPECT_RC(fci_dist_sched_submit(s, &c, r1, in, 1000U, 0, &id1), FCI_DIST_OK);
    EXPECT_RC(fci_dist_sched_submit(s, &c, r2, in, 1000U, 0, &id2), FCI_DIST_OK);
    fci_dist_job_view_t v;
    EXPECT_RC(fci_dist_sched_next_job(s, "w1", 1, &v), FCI_DIST_OK);
    EXPECT_EQ_U64(v.id, id1);
    EXPECT_EQ_U64(v.deadline_ms, 1001);
    EXPECT_RC(fci_dist_sched_next_job(s, "w1", 2, &v), FCI_DIST_NO_JOB);

    /* Keep the first job busy almost until the queue deadline, then dispatch
     * the second with a fresh 1000 ms execution budget. */
    EXPECT_RC(fci_dist_sched_complete(s, "w1", id1, obj, 0, 950), FCI_DIST_OK);
    EXPECT_RC(fci_dist_sched_next_job(s, "w1", 951, &v), FCI_DIST_OK);
    EXPECT_EQ_U64(v.id, id2);
    EXPECT_EQ_U64(v.state, FCI_DIST_JOB_RUNNING);
    EXPECT_EQ_U64(v.deadline_ms, 1951);

    uint32_t je = 0U, we = 0U;
    EXPECT_RC(fci_dist_sched_reap(s, 1001, &je, &we), FCI_DIST_OK);
    EXPECT_EQ_U64(je, 0U);
    EXPECT_RC(fci_dist_sched_get(s, id2, 1001, &v), FCI_DIST_OK);
    EXPECT_EQ_U64(v.state, FCI_DIST_JOB_RUNNING);
    EXPECT_RC(fci_dist_sched_complete(s, "w1", id2, obj, 0, 1950), FCI_DIST_OK);

    /* A job that never gets dispatched still expires at its queue deadline. */
    uint64_t id3 = 0U, id4 = 0U;
    EXPECT_RC(fci_dist_sched_submit(s, &c, r3, in, 5000U, 2000, &id3), FCI_DIST_OK);
    EXPECT_RC(fci_dist_sched_submit(s, &c, r4, in, 100U, 2000, &id4), FCI_DIST_OK);
    EXPECT_RC(fci_dist_sched_next_job(s, "w1", 2001, &v), FCI_DIST_OK);
    EXPECT_EQ_U64(v.id, id3);
    EXPECT_RC(fci_dist_sched_reap(s, 2101, &je, &we), FCI_DIST_OK);
    EXPECT_EQ_U64(je, 1U);
    EXPECT_RC(fci_dist_sched_get(s, id4, 2101, &v), FCI_DIST_OK);
    EXPECT_EQ_U64(v.state, FCI_DIST_JOB_EXPIRED);
    EXPECT_TRUE(strstr(v.error, "queue deadline elapsed") != NULL);
    EXPECT_RC(fci_dist_sched_get(s, id3, 2101, &v), FCI_DIST_OK);
    EXPECT_EQ_U64(v.state, FCI_DIST_JOB_RUNNING);
    fci_dist_sched_destroy(s);
}

/* Deterministic two-wave queue stress: 8 jobs on 4 slots with a 1000 ms budget
 * and 700 ms work each. The second wave waits ~700 ms and finishes at t=1402,
 * beyond the original submission deadline of 1000 ms; it must still complete
 * using its fresh execution budget. */
static void test_queue_wait_stress(void) {
    fci_dist_sched_t *s = make_sched(16U, 1U, 10000U, 5000U);
    EXPECT_TRUE(s != NULL);
    if (s == NULL) return;
    fci_dist_caps_t c;
    make_caps(&c, "linux", "x86_64",
              "3434343434343434343434343434343434343434343434343434343434343434");
    EXPECT_RC(fci_dist_sched_register_worker(s, "w1", &c, 4U, 0), FCI_DIST_OK);

    char in[FCI_DIST_KEY_CAP], obj[FCI_DIST_KEY_CAP];
    make_key(in, 'e');
    make_key(obj, 'f');
    uint64_t ids[8];
    for (unsigned i = 0U; i < 8U; ++i) {
        char req[FCI_DIST_KEY_CAP];
        make_key(req, (char)('1' + i));
        EXPECT_RC(fci_dist_sched_submit(s, &c, req, in, 1000U, 0, &ids[i]),
                  FCI_DIST_OK);
    }

    fci_dist_job_view_t v;
    uint32_t je = 0U, we = 0U;
    for (unsigned i = 0U; i < 4U; ++i) {
        EXPECT_RC(fci_dist_sched_next_job(s, "w1", 1, &v), FCI_DIST_OK);
        EXPECT_EQ_U64(v.id, ids[i]);
        EXPECT_EQ_U64(v.deadline_ms, 1001);
    }
    EXPECT_RC(fci_dist_sched_next_job(s, "w1", 1, &v), FCI_DIST_NO_JOB);
    for (unsigned i = 0U; i < 4U; ++i) {
        EXPECT_RC(fci_dist_sched_complete(s, "w1", ids[i], obj, 0, 701), FCI_DIST_OK);
    }
    for (unsigned i = 4U; i < 8U; ++i) {
        EXPECT_RC(fci_dist_sched_next_job(s, "w1", 702, &v), FCI_DIST_OK);
        EXPECT_EQ_U64(v.id, ids[i]);
        EXPECT_EQ_U64(v.deadline_ms, 1702);
    }
    EXPECT_RC(fci_dist_sched_reap(s, 1005, &je, &we), FCI_DIST_OK);
    EXPECT_EQ_U64(je, 0U);
    for (unsigned i = 4U; i < 8U; ++i) {
        EXPECT_RC(fci_dist_sched_complete(s, "w1", ids[i], obj, 0, 1402), FCI_DIST_OK);
        EXPECT_RC(fci_dist_sched_get(s, ids[i], 1402, &v), FCI_DIST_OK);
        EXPECT_EQ_U64(v.state, FCI_DIST_JOB_DONE);
    }
    fci_dist_sched_stats_t st;
    EXPECT_RC(fci_dist_sched_stats(s, &st), FCI_DIST_OK);
    EXPECT_EQ_U64(st.total_expired, 0U);
    EXPECT_EQ_U64(st.total_completed, 8U);
    fci_dist_sched_destroy(s);
}

static void test_worker_loss(void) {
    fci_dist_sched_t *s = make_sched(4U, 2U, 10000U, 100U);
    EXPECT_TRUE(s != NULL);
    if (s == NULL) return;
    fci_dist_caps_t c;
    make_caps(&c, "linux", "x86_64", "ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff");
    char req[FCI_DIST_KEY_CAP], in[FCI_DIST_KEY_CAP], obj[FCI_DIST_KEY_CAP];
    make_key(req, 'e');
    make_key(in, 'f');
    make_key(obj, '0');
    EXPECT_RC(fci_dist_sched_register_worker(s, "w1", &c, 1U, 0), FCI_DIST_OK);
    uint64_t id = 0;
    EXPECT_RC(fci_dist_sched_submit(s, &c, req, in, 5000U, 0, &id), FCI_DIST_OK);
    fci_dist_job_view_t v;
    EXPECT_RC(fci_dist_sched_next_job(s, "w1", 1, &v), FCI_DIST_OK);
    uint32_t je = 0U, we = 0U;
    EXPECT_RC(fci_dist_sched_reap(s, 200, &je, &we), FCI_DIST_OK);
    EXPECT_EQ_U64(we, 1U);
    EXPECT_EQ_U64(je, 1U);
    EXPECT_RC(fci_dist_sched_get(s, id, 200, &v), FCI_DIST_OK);
    EXPECT_EQ_U64(v.state, FCI_DIST_JOB_FAILED);
    EXPECT_RC(fci_dist_sched_complete(s, "w1", id, obj, 0, 201), FCI_DIST_BAD_STATE);
    EXPECT_EQ_U64(fci_dist_sched_worker_count(s), 0U);
    fci_dist_sched_destroy(s);
}

typedef struct {
    fci_dist_sched_t *s;
    fci_dist_caps_t   caps;
    unsigned          base;
    unsigned          count;
    bool              ok;
} dist_submit_arg_t;

static void dist_unique_key(char out[FCI_DIST_KEY_CAP], unsigned a, unsigned b) {
    (void)snprintf(out, FCI_DIST_KEY_CAP, "%016llx%016llx%016llx%016llx",
                   (unsigned long long)a, (unsigned long long)b,
                   (unsigned long long)(a ^ 0x9e3779b9U),
                   (unsigned long long)(b ^ 0x7f4a7c15U));
}

static void dist_submit_thread(void *arg) {
    dist_submit_arg_t *a = (dist_submit_arg_t *)arg;
    a->ok = true;
    for (unsigned i = 0U; i < a->count; ++i) {
        char req[FCI_DIST_KEY_CAP], in[FCI_DIST_KEY_CAP];
        dist_unique_key(req, a->base, i);
        dist_unique_key(in, a->base + 1000U, i);
        uint64_t id = 0;
        if (fci_dist_sched_submit(a->s, &a->caps, req, in, 100000U, 1000,
                                  &id) != FCI_DIST_OK ||
            id == 0U) {
            a->ok = false;
            return;
        }
    }
}

typedef struct {
    fci_dist_sched_t *s;
    fci_dist_caps_t   caps;
    char              id[32];
    unsigned          completed;
    bool              ok;
} dist_worker_arg_t;

static void dist_worker_thread(void *arg) {
    dist_worker_arg_t *a = (dist_worker_arg_t *)arg;
    a->ok = true;
    for (;;) {
        fci_dist_job_view_t v;
        fci_dist_rc_t rc = fci_dist_sched_next_job(a->s, a->id, 2000, &v);
        if (rc == FCI_DIST_NO_JOB) break;
        if (rc != FCI_DIST_OK) {
            a->ok = false;
            break;
        }
        char obj[FCI_DIST_KEY_CAP];
        dist_unique_key(obj, 42U, (unsigned)v.id);
        if (fci_dist_sched_complete(a->s, a->id, v.id, obj, 0, 2001) != FCI_DIST_OK) {
            a->ok = false;
            break;
        }
        a->completed++;
    }
}

static void test_concurrent_submit_and_workers(void) {
    enum { THREADS = 4, JOBS = 50, WORKERS = 4 };
    fci_dist_sched_t *s = make_sched(512U, 8U, 60000U, 30000U);
    EXPECT_TRUE(s != NULL);
    if (s == NULL) return;
    fci_dist_caps_t caps;
    make_caps(&caps, "linux", "x86_64", "2222222222222222222222222222222222222222222222222222222222222222");
    static dist_submit_arg_t sub[THREADS];
    fci_thread_t *st[THREADS];
    for (unsigned i = 0U; i < THREADS; ++i) {
        memset(&sub[i], 0, sizeof(sub[i]));
        sub[i].s     = s;
        sub[i].caps  = caps;
        sub[i].base  = i * 100000U;
        sub[i].count = JOBS;
        st[i] = fci_thread_create(dist_submit_thread, &sub[i]);
        EXPECT_TRUE(st[i] != NULL);
    }
    for (unsigned i = 0U; i < THREADS; ++i) {
        fci_thread_join(st[i]);
        EXPECT_TRUE(sub[i].ok);
    }
    EXPECT_EQ_U64(fci_dist_sched_job_count(s), THREADS * JOBS);

    static dist_worker_arg_t wk[WORKERS];
    fci_thread_t *wt[WORKERS];
    for (unsigned i = 0U; i < WORKERS; ++i) {
        memset(&wk[i], 0, sizeof(wk[i]));
        wk[i].s    = s;
        wk[i].caps = caps;
        (void)snprintf(wk[i].id, sizeof(wk[i].id), "w%u", i);
        EXPECT_RC(fci_dist_sched_register_worker(s, wk[i].id, &caps, 8U, 1500),
                  FCI_DIST_OK);
        wt[i] = fci_thread_create(dist_worker_thread, &wk[i]);
        EXPECT_TRUE(wt[i] != NULL);
    }
    unsigned done = 0U;
    for (unsigned i = 0U; i < WORKERS; ++i) {
        fci_thread_join(wt[i]);
        EXPECT_TRUE(wk[i].ok);
        done += wk[i].completed;
    }
    EXPECT_EQ_U64(done, THREADS * JOBS);
    for (uint64_t id = 1U; id <= (uint64_t)(THREADS * JOBS); ++id) {
        fci_dist_job_view_t v;
        EXPECT_RC(fci_dist_sched_get(s, id, 3000, &v), FCI_DIST_OK);
        EXPECT_EQ_U64(v.state, FCI_DIST_JOB_DONE);
    }
    fci_dist_sched_destroy(s);
}

static void test_randomized_state_machine(void) {
    fci_dist_sched_t *s = make_sched(64U, 8U, 5000U, 500U);
    EXPECT_TRUE(s != NULL);
    if (s == NULL) return;
    fci_dist_caps_t caps;
    make_caps(&caps, "linux", "x86_64", "3333333333333333333333333333333333333333333333333333333333333333");
    int64_t now = 0;
    unsigned rng = 0x12345678U;
    uint64_t ids[64];
    size_t id_count = 0U;

#define DIST_RAND() (rng = rng * 1103515245U + 12345U)
    for (unsigned step = 0U; step < 20000U; ++step) {
        unsigned op = DIST_RAND() % 6U;
        now += (int64_t)(DIST_RAND() % 11U);
        if (op == 0U || op == 1U) {
            char req[FCI_DIST_KEY_CAP], in[FCI_DIST_KEY_CAP];
            unsigned v = (unsigned)(DIST_RAND() & 0x7fffffffU);
            (void)snprintf(req, sizeof(req), "%016x%016x%016x%016x", v, step,
                           v ^ 0x9e3779b9U, step ^ 0x7f4a7c15U);
            (void)snprintf(in, sizeof(in), "%016x%016x%016x%016x", v ^ 1U,
                           step ^ 1U, v ^ 0x85ebca6bU, step ^ 0xc2b2ae35U);
            uint64_t id = 0;
            if (fci_dist_sched_submit(s, &caps, req, in,
                                      (uint32_t)(50U + (DIST_RAND() % 1000U)), now,
                                      &id) == FCI_DIST_OK && id != 0U) {
                if (id_count < sizeof(ids) / sizeof(ids[0])) ids[id_count++] = id;
            }
        } else if (op == 2U) {
            char wid[32];
            (void)snprintf(wid, sizeof(wid), "w%u", DIST_RAND() % 8U);
            (void)fci_dist_sched_register_worker(s, wid, &caps,
                                                 1U + (DIST_RAND() % 4U), now);
        } else if (op == 3U) {
            char wid[32];
            (void)snprintf(wid, sizeof(wid), "w%u", DIST_RAND() % 8U);
            fci_dist_job_view_t v;
            if (fci_dist_sched_next_job(s, wid, now, &v) == FCI_DIST_OK) {
                char obj[FCI_DIST_KEY_CAP];
                (void)snprintf(obj, sizeof(obj), "%064x", (unsigned)(v.id & 0xffffffffU));
                (void)fci_dist_sched_complete(s, wid, v.id, obj,
                                               (int)(DIST_RAND() % 3U), now);
            }
        } else if (op == 4U && id_count > 0U) {
            uint64_t id = ids[DIST_RAND() % id_count];
            fci_dist_job_view_t v;
            if (fci_dist_sched_get(s, id, now, &v) == FCI_DIST_OK) {
                EXPECT_TRUE(v.state <= FCI_DIST_JOB_EXPIRED);
            }
        } else if (op == 5U) {
            uint32_t je = 0U, we = 0U;
            (void)fci_dist_sched_reap(s, now, &je, &we);
        }
        EXPECT_TRUE(fci_dist_sched_job_count(s) <= 64U);
        EXPECT_TRUE(fci_dist_sched_worker_count(s) <= 8U);
    }
    uint32_t je = 0U, we = 0U;
    (void)fci_dist_sched_reap(s, now + 1000000, &je, &we);
    (void)fci_dist_sched_reap(s, now + 2000000, &je, &we);
    EXPECT_EQ_U64(fci_dist_sched_job_count(s), 0U);
    EXPECT_EQ_U64(fci_dist_sched_worker_count(s), 0U);
#undef DIST_RAND
    fci_dist_sched_destroy(s);
}

static void test_request_key(void) {
    fci_dist_caps_t caps;
    make_caps(&caps, "linux", "x86_64", "4444444444444444444444444444444444444444444444444444444444444444");
    char in[FCI_DIST_KEY_CAP];
    make_key(in, '5');
    const char *args1[3] = {"-O2", "-fPIC", "-c"};
    const char *args2[3] = {"-O2", "-fPIC", "-c"};
    const char *args3[3] = {"-O3", "-fPIC", "-c"};
    char k1[FCI_DIST_KEY_CAP], k2[FCI_DIST_KEY_CAP], k3[FCI_DIST_KEY_CAP];
    fci_dist_request_key(&caps, "c", in, args1, 3U, k1);
    fci_dist_request_key(&caps, "c", in, args2, 3U, k2);
    fci_dist_request_key(&caps, "c", in, args3, 3U, k3);
    EXPECT_TRUE(strlen(k1) == 64U);
    EXPECT_TRUE(strcmp(k1, k2) == 0);
    EXPECT_TRUE(strcmp(k1, k3) != 0);

    char other_in[FCI_DIST_KEY_CAP];
    make_key(other_in, '6');
    char k4[FCI_DIST_KEY_CAP];
    fci_dist_request_key(&caps, "c", other_in, args1, 3U, k4);
    EXPECT_TRUE(strcmp(k1, k4) != 0);

    fci_dist_caps_t bad = caps;
    bad.os[0] = '\0';
    char k5[FCI_DIST_KEY_CAP];
    fci_dist_request_key(&bad, "c", in, args1, 3U, k5);
    EXPECT_TRUE(k5[0] == '\0');

    char k6[FCI_DIST_KEY_CAP];
    fci_dist_request_key(&caps, "c++", in, args1, 3U, k6);
    EXPECT_TRUE(strcmp(k1, k6) != 0);

    char k7[FCI_DIST_KEY_CAP];
    fci_dist_request_key(&caps, "invalid", in, args1, 3U, k7);
    EXPECT_TRUE(k7[0] == '\0');
}

static void test_args_roundtrip(void) {
    fci_dist_sched_t *s = make_sched(4U, 1U, 0U, 0U);
    EXPECT_TRUE(s != NULL);
    if (s == NULL) return;
    fci_dist_caps_t caps;
    make_caps(&caps, "linux", "x86_64", "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb");
    char in[FCI_DIST_KEY_CAP];
    make_key(in, 'c');
    const char *args1[2] = {"-O2", "-fPIC"};
    const char *args2[2] = {"-O3", "-fPIC"};
    char req[FCI_DIST_KEY_CAP];
    fci_dist_request_key(&caps, "c++", in, args1, 2U, req);
    EXPECT_TRUE(strlen(req) == 64U);

    uint64_t id1 = 0U, id2 = 0U;
    EXPECT_RC(fci_dist_sched_submit_ex(s, &caps, "c++", req, in, args1, 2U,
                                       2000U, 0, &id1), FCI_DIST_OK);
    EXPECT_RC(fci_dist_sched_submit_ex(s, &caps, "c++", req, in, args1, 2U,
                                       2000U, 0, &id2), FCI_DIST_OK);
    EXPECT_EQ_U64(id1, id2);
    EXPECT_RC(fci_dist_sched_submit_ex(s, &caps, "c++", req, in, args2, 2U,
                                       2000U, 0, &id2), FCI_DIST_INVAL);
    EXPECT_RC(fci_dist_sched_submit_ex(s, &caps, "c", req, in, args1, 2U,
                                       2000U, 0, &id2), FCI_DIST_INVAL);

    fci_dist_job_view_t view;
    EXPECT_RC(fci_dist_sched_get(s, id1, 0, &view), FCI_DIST_OK);
    EXPECT_TRUE(strcmp(view.lang, "c++") == 0);
    EXPECT_EQ_U64(view.args_len, strlen("-O2") + 1U + strlen("-fPIC") + 1U);
    EXPECT_TRUE(view.args_len > 0U);
    EXPECT_TRUE(strcmp(view.args, "-O2") == 0);
    EXPECT_TRUE(strcmp(view.args + strlen("-O2") + 1U, "-fPIC") == 0);

    EXPECT_RC(fci_dist_sched_register_worker(s, "w1", &caps, 1U, 0), FCI_DIST_OK);
    fci_dist_job_view_t next;
    EXPECT_RC(fci_dist_sched_next_job(s, "w1", 1, &next), FCI_DIST_OK);
    EXPECT_EQ_U64(next.id, id1);
    EXPECT_TRUE(strcmp(next.lang, "c++") == 0);
    EXPECT_TRUE(strcmp(next.args, "-O2") == 0);

    const char *bad_args[2] = {"-O2", ""};
    EXPECT_RC(fci_dist_sched_submit_ex(s, &caps, "c", req, in, bad_args, 2U,
                                       2000U, 0, &id2), FCI_DIST_INVAL);
    fci_dist_sched_destroy(s);
}

static void test_result_for_wrong_worker(void) {
    fci_dist_sched_t *s = make_sched(4U, 2U, 0U, 0U);
    EXPECT_TRUE(s != NULL);
    if (s == NULL) return;
    fci_dist_caps_t c;
    make_caps(&c, "linux", "x86_64", "1111111111111111111111111111111111111111111111111111111111111111");
    char req[FCI_DIST_KEY_CAP], in[FCI_DIST_KEY_CAP], obj[FCI_DIST_KEY_CAP];
    make_key(req, '1');
    make_key(in, '2');
    make_key(obj, '3');
    EXPECT_RC(fci_dist_sched_register_worker(s, "w1", &c, 1U, 0), FCI_DIST_OK);
    EXPECT_RC(fci_dist_sched_register_worker(s, "w2", &c, 1U, 0), FCI_DIST_OK);
    uint64_t id = 0;
    EXPECT_RC(fci_dist_sched_submit(s, &c, req, in, 1000U, 0, &id), FCI_DIST_OK);
    fci_dist_job_view_t v;
    EXPECT_RC(fci_dist_sched_next_job(s, "w1", 1, &v), FCI_DIST_OK);
    EXPECT_RC(fci_dist_sched_complete(s, "w2", id, obj, 0, 2), FCI_DIST_BAD_STATE);
    EXPECT_RC(fci_dist_sched_complete(s, "w1", id, obj, 0, 2), FCI_DIST_OK);
    fci_dist_sched_destroy(s);
}

static void test_hardening_regressions(void) {
    fci_dist_caps_t c1, c2;
    make_caps(&c1, "linux", "x86_64", "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa");
    make_caps(&c2, "linux", "aarch64", "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa");
    char req[FCI_DIST_KEY_CAP], in[FCI_DIST_KEY_CAP], obj[FCI_DIST_KEY_CAP];
    make_key(in, 'a');
    make_key(obj, 'b');

    /* NULL args with argc > 0 must not dereference args. */
    char bad_key[FCI_DIST_KEY_CAP];
    fci_dist_request_key(&c1, "c", in, NULL, 1U, bad_key);
    EXPECT_TRUE(bad_key[0] == '\0');

    fci_dist_request_key(&c1, "c", in, NULL, 0U, req);
    EXPECT_TRUE(strlen(req) == 64U);

    fci_dist_sched_t *s = make_sched(4U, 2U, 100U, 500U);
    EXPECT_TRUE(s != NULL);
    if (s == NULL) return;

    /* Overflow and negative now_ms guards. */
    uint64_t id = 0U;
    EXPECT_RC(fci_dist_sched_submit(s, &c1, req, in, 1000U, INT64_MAX, &id), FCI_DIST_INVAL);
    EXPECT_RC(fci_dist_sched_submit(s, &c1, req, in, 1000U, -1, &id), FCI_DIST_INVAL);

    /* Job completed at now_ms == 0 must still be evicted after job_ttl_ms. */
    EXPECT_RC(fci_dist_sched_register_worker(s, "w1", &c1, 1U, 0), FCI_DIST_OK);
    EXPECT_RC(fci_dist_sched_submit(s, &c1, req, in, 50U, 0, &id), FCI_DIST_OK);
    fci_dist_job_view_t v;
    EXPECT_RC(fci_dist_sched_next_job(s, "w1", 0, &v), FCI_DIST_OK);

    /* NULL worker_id must return FCI_DIST_INVAL, not crash. */
    EXPECT_RC(fci_dist_sched_complete(s, NULL, id, obj, 0, 0), FCI_DIST_INVAL);
    EXPECT_RC(fci_dist_sched_fail(s, NULL, id, "err", 0), FCI_DIST_INVAL);

    /* Changing capabilities while worker has running jobs must be rejected. */
    EXPECT_RC(fci_dist_sched_register_worker(s, "w1", &c2, 1U, 0), FCI_DIST_BAD_STATE);
    EXPECT_RC(fci_dist_sched_complete(s, "w1", id, obj, 0, 0), FCI_DIST_OK);
    EXPECT_RC(fci_dist_sched_register_worker(s, "w1", &c2, 1U, 0), FCI_DIST_OK);
    EXPECT_RC(fci_dist_sched_register_worker(s, "w1", &c1, 1U, 0), FCI_DIST_OK);

    uint32_t je = 0U, we = 0U;
    EXPECT_RC(fci_dist_sched_reap(s, 101, &je, &we), FCI_DIST_OK);
    EXPECT_EQ_U64(fci_dist_sched_job_count(s), 0U);

    /* Idempotency must not coalesce into an un-reaped expired PENDING job. */
    uint64_t id_exp = 0U, id_fresh = 0U;
    EXPECT_RC(fci_dist_sched_submit(s, &c1, req, in, 50U, 200, &id_exp), FCI_DIST_OK);
    EXPECT_RC(fci_dist_sched_submit(s, &c1, req, in, 1000U, 260, &id_fresh), FCI_DIST_OK);
    EXPECT_TRUE(id_fresh != id_exp);

    /* Failing a job must keep worker last_seen_ms fresh. */
    EXPECT_RC(fci_dist_sched_next_job(s, "w1", 260, &v), FCI_DIST_OK);
    EXPECT_EQ_U64(v.id, id_fresh);
    EXPECT_RC(fci_dist_sched_fail(s, "w1", id_fresh, "compile error", 600), FCI_DIST_OK);
    EXPECT_RC(fci_dist_sched_reap(s, 900, &je, &we), FCI_DIST_OK);
    EXPECT_EQ_U64(fci_dist_sched_worker_count(s), 1U);

    fci_dist_sched_destroy(s);
}

/* Regression (#127): terminal DONE/FAILED/EXPIRED slots are evicted when full,
 * while max_jobs active PENDING/RUNNING jobs still return FCI_DIST_QUEUE_FULL. */
static void test_terminal_slot_reclamation(void) {
    fci_dist_sched_t *s = make_sched(3U, 1U, 60000U, 60000U);
    EXPECT_TRUE(s != NULL);
    if (s == NULL) return;

    fci_dist_caps_t c;
    make_caps(&c, "linux", "x86_64", "7777777777777777777777777777777777777777777777777777777777777777");
    EXPECT_RC(fci_dist_sched_register_worker(s, "w1", &c, 1U, 0), FCI_DIST_OK);

    char obj[FCI_DIST_KEY_CAP];
    make_key(obj, '9');
    uint64_t ids[10];
    int64_t  now = 10;

    /* Submit and finish 10 jobs (> max_jobs=3) without calling reap(). */
    static const char k_hex[17] = "0123456789abcdef";
    for (size_t i = 0U; i < 10U; ++i) {
        char req[FCI_DIST_KEY_CAP], in[FCI_DIST_KEY_CAP];
        make_key(req, k_hex[i]);
        make_key(in,  k_hex[15U - i]);
        ids[i] = 0U;
        EXPECT_RC(fci_dist_sched_submit(s, &c, req, in, 5000U, now, &ids[i]), FCI_DIST_OK);
        fci_dist_job_view_t v;
        EXPECT_RC(fci_dist_sched_next_job(s, "w1", now + 1, &v), FCI_DIST_OK);
        EXPECT_EQ_U64(v.id, ids[i]);
        if ((i % 2U) == 0U) {
            EXPECT_RC(fci_dist_sched_complete(s, "w1", ids[i], obj, 0, now + 2), FCI_DIST_OK);
        } else {
            EXPECT_RC(fci_dist_sched_fail(s, "w1", ids[i], "compile error", now + 2), FCI_DIST_OK);
        }
        now += 10;
    }

    EXPECT_EQ_U64(fci_dist_sched_job_count(s), 3U);

    /* Oldest jobs were evicted; newest 3 remain queryable. */
    fci_dist_job_view_t view;
    EXPECT_RC(fci_dist_sched_get(s, ids[0], now, &view), FCI_DIST_NOT_FOUND);
    EXPECT_RC(fci_dist_sched_get(s, ids[6], now, &view), FCI_DIST_NOT_FOUND);
    EXPECT_RC(fci_dist_sched_get(s, ids[7], now, &view), FCI_DIST_OK);
    EXPECT_RC(fci_dist_sched_get(s, ids[8], now, &view), FCI_DIST_OK);
    EXPECT_RC(fci_dist_sched_get(s, ids[9], now, &view), FCI_DIST_OK);

    /* Fill all 3 slots with active jobs (1 RUNNING + 2 PENDING). */
    uint64_t active[3] = {0U, 0U, 0U};
    for (size_t i = 0U; i < 3U; ++i) {
        char req[FCI_DIST_KEY_CAP], in[FCI_DIST_KEY_CAP];
        make_key(req, (char)('a' + (int)i));
        make_key(in,  (char)('0' + (int)i));
        EXPECT_RC(fci_dist_sched_submit(s, &c, req, in, 5000U, now, &active[i]), FCI_DIST_OK);
        now += 5;
    }
    EXPECT_EQ_U64(fci_dist_sched_job_count(s), 3U);
    EXPECT_RC(fci_dist_sched_next_job(s, "w1", now, &view), FCI_DIST_OK);
    EXPECT_EQ_U64(view.id, active[0]);

    /* 4th submit must STILL be rejected while all 3 slots are active. */
    char req4[FCI_DIST_KEY_CAP], in4[FCI_DIST_KEY_CAP];
    make_key(req4, 'd');
    make_key(in4,  '4');
    uint64_t id4 = 0U;
    EXPECT_RC(fci_dist_sched_submit(s, &c, req4, in4, 5000U, now + 1, &id4),
              FCI_DIST_QUEUE_FULL);

    /* Completing the RUNNING job makes its slot reclaimable immediately. */
    EXPECT_RC(fci_dist_sched_complete(s, "w1", active[0], obj, 0, now + 2), FCI_DIST_OK);
    EXPECT_RC(fci_dist_sched_submit(s, &c, req4, in4, 5000U, now + 3, &id4), FCI_DIST_OK);
    EXPECT_EQ_U64(fci_dist_sched_job_count(s), 3U);
    EXPECT_RC(fci_dist_sched_get(s, active[0], now + 3, &view), FCI_DIST_NOT_FOUND);
    EXPECT_RC(fci_dist_sched_get(s, id4, now + 3, &view), FCI_DIST_OK);

    fci_dist_sched_destroy(s);
}

static bool archive_visit_count(const char *rel_path, const uint8_t *data,
                                size_t len, void *ctx) {
    (void)rel_path;
    (void)data;
    (void)len;
    size_t *n = (size_t *)ctx;
    (*n)++;
    return true;
}

static bool archive_visit_reject_b(const char *rel_path, const uint8_t *data,
                                   size_t len, void *ctx) {
    (void)data;
    (void)len;
    (void)ctx;
    return strcmp(rel_path, "src/b.c") != 0;
}

static void test_dist_archive(void) {
    EXPECT_TRUE(fci_dist_archive_path_safe("src/main.c"));
    EXPECT_TRUE(fci_dist_archive_path_safe("a/b_1-2.h"));
    EXPECT_TRUE(!fci_dist_archive_path_safe(""));
    EXPECT_TRUE(!fci_dist_archive_path_safe("/etc/passwd"));
    EXPECT_TRUE(!fci_dist_archive_path_safe("../secret.h"));
    EXPECT_TRUE(!fci_dist_archive_path_safe("src/../secret.h"));
    EXPECT_TRUE(!fci_dist_archive_path_safe("src/./a.c"));
    EXPECT_TRUE(!fci_dist_archive_path_safe("src//a.c"));
    EXPECT_TRUE(!fci_dist_archive_path_safe("src\\a.c"));
    EXPECT_TRUE(!fci_dist_archive_path_safe("C:/a.c"));
    EXPECT_TRUE(!fci_dist_archive_path_safe("src/a.c/"));

    const char *ca = "int a = 1;\n";
    const char *cb = "int b = 2;\n";
    fci_dist_archive_entry_t e1[2] = {
        { "src/b.c", (const uint8_t *)cb, strlen(cb) },
        { "inc/a.h", (const uint8_t *)ca, strlen(ca) }
    };
    fci_dist_archive_entry_t e2[2] = {
        { "inc/a.h", (const uint8_t *)ca, strlen(ca) },
        { "src/b.c", (const uint8_t *)cb, strlen(cb) }
    };
    fci_err_t err;
    uint8_t *buf1 = NULL, *buf2 = NULL;
    size_t   len1 = 0U, len2 = 0U;
    fci_err_clear(&err);
    EXPECT_TRUE(fci_dist_archive_pack(e1, 2U, 4096U, &buf1, &len1, &err) == FCI_OK);
    fci_err_clear(&err);
    EXPECT_TRUE(fci_dist_archive_pack(e2, 2U, 4096U, &buf2, &len2, &err) == FCI_OK);
    EXPECT_EQ_U64(len1, len2);
    if (buf1 != NULL && buf2 != NULL && len1 == len2) {
        EXPECT_TRUE(memcmp(buf1, buf2, len1) == 0);
    }

    /* Visit count + abort. */
    size_t visited = 0U;
    fci_err_clear(&err);
    EXPECT_TRUE(fci_dist_archive_visit(buf1, len1, 4096U, archive_visit_count,
                                       &visited, &err) == FCI_OK);
    EXPECT_EQ_U64(visited, 2U);
    fci_err_clear(&err);
    EXPECT_TRUE(fci_dist_archive_visit(buf1, len1, 4096U, archive_visit_reject_b,
                                       NULL, &err) != FCI_OK);

    /* Unpack into temp dir and verify exact file contents. */
    char cwd[FCI_MAX_PATH];
    char root[FCI_MAX_PATH];
    fci_err_clear(&err);
    EXPECT_TRUE(fci_getcwd(cwd, sizeof(cwd), &err) == FCI_OK);
    EXPECT_TRUE(fci_path_join(root, sizeof(root), cwd, ".fastci-dist-arch-test") == FCI_OK);
    (void)fci_remove_tree(root, NULL);
    fci_err_clear(&err);
    EXPECT_TRUE(fci_mkdir_p(root, &err) == FCI_OK);
    size_t unpacked = 0U;
    fci_err_clear(&err);
    EXPECT_TRUE(fci_dist_archive_unpack(buf1, len1, root, 4096U, &unpacked, &err) == FCI_OK);
    EXPECT_EQ_U64(unpacked, 2U);

    char fa[FCI_MAX_PATH], fb[FCI_MAX_PATH];
    EXPECT_TRUE(fci_path_join(fa, sizeof(fa), root, "inc/a.h") == FCI_OK);
    EXPECT_TRUE(fci_path_join(fb, sizeof(fb), root, "src/b.c") == FCI_OK);
    uint8_t *rd = NULL;
    size_t   rd_len = 0U;
    EXPECT_TRUE(fci_read_file(fa, 1024U, &rd, &rd_len, &err) == FCI_OK);
    EXPECT_EQ_U64(rd_len, strlen(ca));
    if (rd != NULL && rd_len == strlen(ca)) EXPECT_TRUE(memcmp(rd, ca, rd_len) == 0);
    free(rd);

    /* pack_files roundtrip matches in-memory pack byte-for-byte. */
    const char *rels[2] = { "src/b.c", "inc/a.h" };
    uint8_t *buf3 = NULL;
    size_t   len3 = 0U;
    fci_err_clear(&err);
    EXPECT_TRUE(fci_dist_archive_pack_files(root, rels, 2U, 4096U, &buf3, &len3, &err) == FCI_OK);
    EXPECT_EQ_U64(len3, len1);
    if (buf1 != NULL && buf3 != NULL && len1 == len3) {
        EXPECT_TRUE(memcmp(buf1, buf3, len1) == 0);
    }
    free(buf3);

    /* Reject bad magic, truncation, oversize budget, and duplicate/unsafe paths. */
    if (buf1 != NULL && len1 > 8U) {
        buf1[0] = 'X';
        EXPECT_TRUE(fci_dist_archive_unpack(buf1, len1, root, 4096U, NULL, &err) != FCI_OK);
        buf1[0] = 'F';
        EXPECT_TRUE(fci_dist_archive_unpack(buf1, len1 - 1U, root, 4096U, NULL, &err) != FCI_OK);
        EXPECT_TRUE(fci_dist_archive_unpack(buf1, len1, root, 4U, NULL, &err) != FCI_OK);
    }
    fci_dist_archive_entry_t dup[2] = {
        { "src/a.c", (const uint8_t *)ca, strlen(ca) },
        { "src/a.c", (const uint8_t *)cb, strlen(cb) }
    };
    uint8_t *bad_buf = NULL;
    size_t   bad_len = 0U;
    EXPECT_TRUE(fci_dist_archive_pack(dup, 2U, 4096U, &bad_buf, &bad_len, &err) != FCI_OK);
    fci_dist_archive_entry_t trav[1] = {
        { "../evil.c", (const uint8_t *)ca, strlen(ca) }
    };
    EXPECT_TRUE(fci_dist_archive_pack(trav, 1U, 4096U, &bad_buf, &bad_len, &err) != FCI_OK);

    (void)fci_remove_tree(root, NULL);
    free(buf1);
    free(buf2);
}

static void test_v3_keys_quotas_stats_and_persistence(void) {
    fci_dist_caps_t c;
    make_caps(&c, "linux", "x86_64", "8888888888888888888888888888888888888888888888888888888888888888");
    char in1[FCI_DIST_KEY_CAP], in2[FCI_DIST_KEY_CAP], in3[FCI_DIST_KEY_CAP], obj[FCI_DIST_KEY_CAP];
    make_key(in1, '1');
    make_key(in2, '2');
    make_key(in3, '3');
    make_key(obj, '9');

    /* v3 key: preproc matches v1; archive differs from preproc & across entry_path. */
    const char *args[1] = {"-O2"};
    char kv1[FCI_DIST_KEY_CAP], kv3p[FCI_DIST_KEY_CAP], kv3a[FCI_DIST_KEY_CAP], kv3b[FCI_DIST_KEY_CAP];
    fci_dist_request_key(&c, "c", in1, args, 1U, kv1);
    fci_dist_request_key_v3(&c, "c", "preproc", NULL, in1, args, 1U, kv3p);
    fci_dist_request_key_v3(&c, "c", "archive", "src/a.c", in1, args, 1U, kv3a);
    fci_dist_request_key_v3(&c, "c", "archive", "src/b.c", in1, args, 1U, kv3b);
    EXPECT_TRUE(strcmp(kv1, kv3p) == 0);
    EXPECT_TRUE(strcmp(kv3p, kv3a) != 0);
    EXPECT_TRUE(strcmp(kv3a, kv3b) != 0);

    /* All 5 Phase-2 languages produce valid 64-hex keys; unknown language fails. */
    char krust[FCI_DIST_KEY_CAP], kmsvc[FCI_DIST_KEY_CAP], kmsvc_c[FCI_DIST_KEY_CAP], kbad[FCI_DIST_KEY_CAP];
    fci_dist_request_key_v3(&c, "rust", "archive", "src/lib.rs", in2, NULL, 0U, krust);
    fci_dist_request_key_v3(&c, "msvc-c++", "archive", "src/app.cpp", in3, NULL, 0U, kmsvc);
    fci_dist_request_key_v3(&c, "msvc-c", "preproc", NULL, in3, NULL, 0U, kmsvc_c);
    fci_dist_request_key_v3(&c, "python", "archive", "a.py", in1, NULL, 0U, kbad);
    EXPECT_EQ_U64(strlen(krust), 64U);
    EXPECT_EQ_U64(strlen(kmsvc), 64U);
    EXPECT_EQ_U64(strlen(kmsvc_c), 64U);
    EXPECT_EQ_U64(strlen(kbad), 0U);

    /* Quotas: max_pending=2, max_running=1, max_slots_per_worker=2, max_jobs_per_worker=1. */
    fci_dist_quotas_t quotas;
    memset(&quotas, 0, sizeof(quotas));
    quotas.max_pending_jobs     = 2U;
    quotas.max_running_jobs     = 1U;
    quotas.max_slots_per_worker = 2U;
    quotas.max_jobs_per_worker  = 1U;

    fci_dist_sched_t *s = make_sched(8U, 4U, 60000U, 60000U);
    EXPECT_TRUE(s != NULL);
    if (s == NULL) return;
    EXPECT_RC(fci_dist_sched_set_quotas(s, &quotas), FCI_DIST_OK);

    /* Slot quota enforced. */
    EXPECT_RC(fci_dist_sched_register_worker(s, "w1", &c, 3U, 0), FCI_DIST_QUOTA_EXCEEDED);
    EXPECT_RC(fci_dist_sched_register_worker(s, "w1", &c, 2U, 0), FCI_DIST_OK);

    /* Pending quota enforced at 2; idempotency checks input_mode & entry_path. */
    uint64_t id1 = 0U, id2 = 0U, id3 = 0U;
    EXPECT_RC(fci_dist_sched_submit_v2(s, &c, "c", "archive", "src/a.c", kv3a, in1,
                                       args, 1U, 10000U, 10, &id1), FCI_DIST_OK);
    /* Conflicting entry_path with same request_key rejected. */
    EXPECT_RC(fci_dist_sched_submit_v2(s, &c, "c", "archive", "src/b.c", kv3a, in1,
                                       args, 1U, 10000U, 11, &id2), FCI_DIST_INVAL);
    EXPECT_RC(fci_dist_sched_submit_v2(s, &c, "rust", "archive", "src/lib.rs", krust, in2,
                                       NULL, 0U, 10000U, 12, &id2), FCI_DIST_OK);
    EXPECT_RC(fci_dist_sched_submit_v2(s, &c, "msvc-c++", "archive", "src/app.cpp", kmsvc, in3,
                                       NULL, 0U, 10000U, 13, &id3), FCI_DIST_QUOTA_EXCEEDED);

    /* Claim id1: running quota = 1 blocks claiming id2 even though w1 has 2 slots. */
    fci_dist_job_view_t v;
    EXPECT_RC(fci_dist_sched_next_job(s, "w1", 20, &v), FCI_DIST_OK);
    EXPECT_EQ_U64(v.id, id1);
    EXPECT_TRUE(strcmp(v.input_mode, "archive") == 0);
    EXPECT_TRUE(strcmp(v.entry_path, "src/a.c") == 0);
    EXPECT_RC(fci_dist_sched_next_job(s, "w1", 21, &v), FCI_DIST_NO_JOB);

    /* Complete id1 and check live + cumulative + per-worker telemetry. */
    EXPECT_RC(fci_dist_sched_complete(s, "w1", id1, obj, 0, 25), FCI_DIST_OK);
    fci_dist_sched_stats_t st;
    EXPECT_RC(fci_dist_sched_stats(s, &st), FCI_DIST_OK);
    EXPECT_EQ_U64(st.jobs_pending, 1U);
    EXPECT_EQ_U64(st.jobs_running, 0U);
    EXPECT_EQ_U64(st.jobs_done, 1U);
    EXPECT_EQ_U64(st.active_workers, 1U);
    EXPECT_EQ_U64(st.total_submitted, 2U);
    EXPECT_EQ_U64(st.total_completed, 1U);
    EXPECT_EQ_U64(st.total_quota_rejected, 2U);

    fci_dist_worker_stats_t ws[4];
    size_t wcount = 0U;
    EXPECT_RC(fci_dist_sched_worker_stats(s, ws, 4U, &wcount), FCI_DIST_OK);
    EXPECT_EQ_U64(wcount, 1U);
    if (wcount == 1U) {
        EXPECT_TRUE(strcmp(ws[0].worker_id, "w1") == 0);
        EXPECT_EQ_U64(ws[0].jobs_completed, 1U);
        EXPECT_EQ_U64(ws[0].used, 0U);
    }

    /* Claim id2 (now RUNNING) and submit id3 (now PENDING), then save state. */
    EXPECT_RC(fci_dist_sched_next_job(s, "w1", 30, &v), FCI_DIST_OK);
    EXPECT_EQ_U64(v.id, id2);
    EXPECT_RC(fci_dist_sched_submit_v2(s, &c, "msvc-c++", "archive", "src/app.cpp", kmsvc, in3,
                                       NULL, 0U, 10000U, 31, &id3), FCI_DIST_OK);

    char cwd[FCI_MAX_PATH], root[FCI_MAX_PATH], state_file[FCI_MAX_PATH];
    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_TRUE(fci_getcwd(cwd, sizeof(cwd), &err) == FCI_OK);
    EXPECT_TRUE(fci_path_join(root, sizeof(root), cwd, ".fastci-sched-state-test") == FCI_OK);
    (void)fci_remove_tree(root, NULL);
    fci_err_clear(&err);
    EXPECT_TRUE(fci_mkdir_p(root, &err) == FCI_OK);
    EXPECT_TRUE(fci_path_join(state_file, sizeof(state_file), root, "sched.json") == FCI_OK);
    fci_err_clear(&err);
    EXPECT_TRUE(fci_dist_sched_save(s, state_file, 35, &err) == FCI_OK);
    fci_dist_sched_destroy(s);

    /* Load into a fresh scheduler: RUNNING id2 must be re-queued as PENDING! */
    fci_dist_sched_t *s2 = make_sched(8U, 4U, 60000U, 60000U);
    EXPECT_TRUE(s2 != NULL);
    if (s2 != NULL) {
        EXPECT_RC(fci_dist_sched_set_quotas(s2, &quotas), FCI_DIST_OK);
        fci_err_clear(&err);
        EXPECT_TRUE(fci_dist_sched_load(s2, state_file, 100, &err) == FCI_OK);

        fci_dist_job_view_t v1, v2, v3;
        EXPECT_RC(fci_dist_sched_get(s2, id1, 100, &v1), FCI_DIST_OK);
        EXPECT_EQ_U64(v1.state, FCI_DIST_JOB_DONE);
        EXPECT_TRUE(strcmp(v1.object_key, obj) == 0);

        EXPECT_RC(fci_dist_sched_get(s2, id2, 100, &v2), FCI_DIST_OK);
        EXPECT_EQ_U64(v2.state, FCI_DIST_JOB_PENDING);
        EXPECT_TRUE(strcmp(v2.lang, "rust") == 0);
        EXPECT_TRUE(strcmp(v2.input_mode, "archive") == 0);
        EXPECT_TRUE(strcmp(v2.entry_path, "src/lib.rs") == 0);

        EXPECT_RC(fci_dist_sched_get(s2, id3, 100, &v3), FCI_DIST_OK);
        EXPECT_EQ_U64(v3.state, FCI_DIST_JOB_PENDING);
        EXPECT_TRUE(strcmp(v3.lang, "msvc-c++") == 0);

        fci_dist_sched_stats_t st2;
        EXPECT_RC(fci_dist_sched_stats(s2, &st2), FCI_DIST_OK);
        EXPECT_EQ_U64(st2.total_submitted, 3U);
        EXPECT_EQ_U64(st2.total_completed, 1U);
        EXPECT_EQ_U64(st2.jobs_pending, 2U);

        /* Re-register worker and finish re-queued id2. */
        EXPECT_RC(fci_dist_sched_register_worker(s2, "w1", &c, 2U, 105), FCI_DIST_OK);
        EXPECT_RC(fci_dist_sched_next_job(s2, "w1", 106, &v), FCI_DIST_OK);
        EXPECT_EQ_U64(v.id, id2);
        EXPECT_RC(fci_dist_sched_complete(s2, "w1", id2, obj, 0, 110), FCI_DIST_OK);

        /* Corrupt state file must be rejected cleanly. */
        char bad_file[FCI_MAX_PATH];
        EXPECT_TRUE(fci_path_join(bad_file, sizeof(bad_file), root, "bad.json") == FCI_OK);
        EXPECT_TRUE(fci_write_file_atomic(bad_file, "{not json", 9U, 0644U, &err) == FCI_OK);
        EXPECT_TRUE(fci_dist_sched_load(s2, bad_file, 120, &err) != FCI_OK);

        fci_dist_sched_destroy(s2);
    }
    (void)fci_remove_tree(root, NULL);
}

static void test_audit_regressions_128(void) {
    /* 1. #9: ABI target_triple + sysroot_hash matching & key separation. */
    static const char k_comp_id[] =
        "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
    fci_dist_caps_t c_gnu, c_musl, c_sys2;
    make_caps(&c_gnu, "linux", "x86_64", k_comp_id);
    make_caps(&c_musl, "linux", "x86_64", k_comp_id);
    make_caps(&c_sys2, "linux", "x86_64", k_comp_id);
    char in_key[FCI_DIST_KEY_CAP], obj[FCI_DIST_KEY_CAP], serr[FCI_DIST_KEY_CAP];
    make_key(in_key, '1');
    make_key(obj, '2');
    make_key(serr, '3');

    char k_base[FCI_DIST_KEY_CAP], k_gnu[FCI_DIST_KEY_CAP], k_musl[FCI_DIST_KEY_CAP];
    char k_sys2[FCI_DIST_KEY_CAP];
    fci_dist_request_key(&c_gnu, "c", in_key, NULL, 0U, k_base);
    (void)snprintf(c_gnu.target_triple, sizeof(c_gnu.target_triple), "%s", "x86_64-unknown-linux-gnu");
    (void)snprintf(c_gnu.sysroot_hash, sizeof(c_gnu.sysroot_hash), "%s", obj);
    (void)snprintf(c_musl.target_triple, sizeof(c_musl.target_triple), "%s", "x86_64-unknown-linux-musl");
    (void)snprintf(c_musl.sysroot_hash, sizeof(c_musl.sysroot_hash), "%s", obj);
    (void)snprintf(c_sys2.target_triple, sizeof(c_sys2.target_triple), "%s", "x86_64-unknown-linux-gnu");
    (void)snprintf(c_sys2.sysroot_hash, sizeof(c_sys2.sysroot_hash), "%s", serr);

    fci_dist_request_key(&c_gnu, "c", in_key, NULL, 0U, k_gnu);
    fci_dist_request_key(&c_musl, "c", in_key, NULL, 0U, k_musl);
    fci_dist_request_key(&c_sys2, "c", in_key, NULL, 0U, k_sys2);
    EXPECT_TRUE(strcmp(k_base, k_gnu) != 0);
    EXPECT_TRUE(strcmp(k_gnu, k_musl) != 0);
    EXPECT_TRUE(strcmp(k_gnu, k_sys2) != 0);

    fci_dist_sched_t *s = make_sched(8U, 4U, 60000U, 60000U);
    EXPECT_TRUE(s != NULL);
    if (s != NULL) {
        EXPECT_RC(fci_dist_sched_register_worker(s, "w-gnu", &c_gnu, 2U, 0), FCI_DIST_OK);
        EXPECT_RC(fci_dist_sched_register_worker(s, "w-musl", &c_musl, 2U, 0), FCI_DIST_OK);
        uint64_t jid = 0U;
        EXPECT_RC(fci_dist_sched_submit_v2(s, &c_musl, "c", "preproc", NULL, k_musl, in_key,
                                           NULL, 0U, 10000U, 10, &jid), FCI_DIST_OK);
        fci_dist_job_view_t v;
        EXPECT_RC(fci_dist_sched_next_job(s, "w-gnu", 15, &v), FCI_DIST_NO_JOB);
        EXPECT_RC(fci_dist_sched_next_job(s, "w-musl", 16, &v), FCI_DIST_OK);
        EXPECT_EQ_U64(v.id, jid);

        /* #12: stderr_key persisted via fci_dist_sched_complete_ex. */
        EXPECT_RC(fci_dist_sched_complete_ex(s, "w-musl", jid, obj, serr, 0, 20), FCI_DIST_OK);
        EXPECT_RC(fci_dist_sched_get(s, jid, 21, &v), FCI_DIST_OK);
        EXPECT_TRUE(strcmp(v.stderr_key, serr) == 0);
        fci_dist_sched_destroy(s);
    }

    /* 2. #15 & #20a: archive flags check in visit + Windows reserved/collision paths. */
    fci_err_t err;
    fci_err_clear(&err);
    const char *src = "int a = 1;\n";
    fci_dist_archive_entry_t ok_ent[1] = {{ "src/a.c", (const uint8_t *)src, strlen(src) }};
    uint8_t *abuf = NULL;
    size_t   alen = 0U;
    EXPECT_TRUE(fci_dist_archive_pack(ok_ent, 1U, 4096U, &abuf, &alen, &err) == FCI_OK);
    if (abuf != NULL && alen >= 16U) {
        size_t visited = 0U;
        abuf[12] = 1U; /* non-zero u32 flags at header offset 12 */
        EXPECT_TRUE(fci_dist_archive_visit(abuf, alen, 4096U, archive_visit_count,
                                           &visited, &err) != FCI_OK);
        abuf[12] = 0U;
        EXPECT_TRUE(fci_dist_archive_visit(abuf, alen, 4096U, archive_visit_count,
                                           &visited, &err) == FCI_OK);
        EXPECT_EQ_U64(visited, 1U);
    }
    free(abuf);

    char canon[FCI_DIST_ARCHIVE_PATH_MAX];
    EXPECT_TRUE(!fci_dist_archive_canonical_path("CON", canon, sizeof(canon)));
    EXPECT_TRUE(!fci_dist_archive_canonical_path("src/nul.c", canon, sizeof(canon)));
    EXPECT_TRUE(!fci_dist_archive_canonical_path("dir/COM1.h", canon, sizeof(canon)));
    EXPECT_TRUE(!fci_dist_archive_canonical_path("src/LPT9", canon, sizeof(canon)));
    EXPECT_TRUE(!fci_dist_archive_canonical_path("src/trailing.", canon, sizeof(canon)));
    EXPECT_TRUE(!fci_dist_archive_canonical_path("src/space ", canon, sizeof(canon)));
    EXPECT_TRUE(fci_dist_archive_canonical_path("src/console.c", canon, sizeof(canon)));

    fci_dist_archive_entry_t ci_dup[2] = {
        { "inc/Foo.h", (const uint8_t *)src, strlen(src) },
        { "inc/foo.h", (const uint8_t *)src, strlen(src) }
    };
    uint8_t *bad_buf = NULL;
    size_t   bad_len = 0U;
    EXPECT_TRUE(fci_dist_archive_pack(ci_dup, 2U, 4096U, &bad_buf, &bad_len, &err) != FCI_OK);

    fci_dist_archive_entry_t fd_col[3] = {
        { "a",     (const uint8_t *)src, strlen(src) },
        { "a.h",   (const uint8_t *)src, strlen(src) },
        { "a/b.h", (const uint8_t *)src, strlen(src) }
    };
    EXPECT_TRUE(fci_dist_archive_pack(fd_col, 3U, 4096U, &bad_buf, &bad_len, &err) != FCI_OK);

    /* 3. #18: Snapshot validation rejects corrupt invariants & subtracts downtime. */
    char root[FCI_MAX_PATH], snap[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_snap128_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_TRUE(fci_mkdir_p(root, &err) == FCI_OK);
    EXPECT_TRUE(fci_path_join(snap, sizeof(snap), root, "snap.json") == FCI_OK);

    fci_dist_sched_t *s_bad = make_sched(8U, 4U, 60000U, 60000U);
    EXPECT_TRUE(s_bad != NULL);
    if (s_bad != NULL) {
        char json[2048];
        /* DONE job with empty object_key must be rejected. */
        (void)snprintf(json, sizeof(json),
            "{\"version\":1,\"next_job_id\":2,\"jobs\":[{"
            "\"id\":1,\"state\":\"done\",\"os\":\"linux\",\"arch\":\"x86_64\","
            "\"compiler_id\":\"%s\",\"request_key\":\"%s\",\"input_key\":\"%s\","
            "\"object_key\":\"\",\"lang\":\"c\",\"input_mode\":\"preproc\","
            "\"entry_path\":\"\",\"args\":[],\"exit_code\":0,\"error\":\"\","
            "\"timeout_ms\":5000,\"remaining_ms\":1000,\"age_ms\":0}]}",
            k_comp_id, k_base, in_key);
        EXPECT_TRUE(fci_write_file_atomic(snap, json, strlen(json), 0644U, &err) == FCI_OK);
        EXPECT_TRUE(fci_dist_sched_load(s_bad, snap, 100, &err) != FCI_OK);

        /* Duplicate active request_key must be rejected. */
        (void)snprintf(json, sizeof(json),
            "{\"version\":1,\"next_job_id\":3,\"jobs\":["
            "{\"id\":1,\"state\":\"pending\",\"os\":\"linux\",\"arch\":\"x86_64\","
            "\"compiler_id\":\"%s\",\"request_key\":\"%s\",\"input_key\":\"%s\","
            "\"object_key\":\"\",\"lang\":\"c\",\"input_mode\":\"preproc\","
            "\"entry_path\":\"\",\"args\":[],\"exit_code\":0,\"error\":\"\","
            "\"timeout_ms\":5000,\"remaining_ms\":1000,\"age_ms\":0},"
            "{\"id\":2,\"state\":\"pending\",\"os\":\"linux\",\"arch\":\"x86_64\","
            "\"compiler_id\":\"%s\",\"request_key\":\"%s\",\"input_key\":\"%s\","
            "\"object_key\":\"\",\"lang\":\"c\",\"input_mode\":\"preproc\","
            "\"entry_path\":\"\",\"args\":[],\"exit_code\":0,\"error\":\"\","
            "\"timeout_ms\":5000,\"remaining_ms\":1000,\"age_ms\":0}]}",
            k_comp_id, k_base, in_key, k_comp_id, k_base, in_key);
        EXPECT_TRUE(fci_write_file_atomic(snap, json, strlen(json), 0644U, &err) == FCI_OK);
        EXPECT_TRUE(fci_dist_sched_load(s_bad, snap, 100, &err) != FCI_OK);

        /* remaining_ms > timeout_ms must be rejected. */
        (void)snprintf(json, sizeof(json),
            "{\"version\":1,\"next_job_id\":2,\"jobs\":[{"
            "\"id\":1,\"state\":\"pending\",\"os\":\"linux\",\"arch\":\"x86_64\","
            "\"compiler_id\":\"%s\",\"request_key\":\"%s\",\"input_key\":\"%s\","
            "\"object_key\":\"\",\"lang\":\"c\",\"input_mode\":\"preproc\","
            "\"entry_path\":\"\",\"args\":[],\"exit_code\":0,\"error\":\"\","
            "\"timeout_ms\":1000,\"remaining_ms\":9999,\"age_ms\":0}]}",
            k_comp_id, k_base, in_key);
        EXPECT_TRUE(fci_write_file_atomic(snap, json, strlen(json), 0644U, &err) == FCI_OK);
        EXPECT_TRUE(fci_dist_sched_load(s_bad, snap, 100, &err) != FCI_OK);

        /* Downtime elapsed via saved_wall_ms causes pending job to expire on load. */
        (void)snprintf(json, sizeof(json),
            "{\"version\":1,\"next_job_id\":2,\"saved_wall_ms\":1000,\"jobs\":[{"
            "\"id\":1,\"state\":\"pending\",\"os\":\"linux\",\"arch\":\"x86_64\","
            "\"compiler_id\":\"%s\",\"request_key\":\"%s\",\"input_key\":\"%s\","
            "\"object_key\":\"\",\"lang\":\"c\",\"input_mode\":\"preproc\","
            "\"entry_path\":\"\",\"args\":[],\"exit_code\":0,\"error\":\"\","
            "\"timeout_ms\":5000,\"remaining_ms\":500,\"age_ms\":0}]}",
            k_comp_id, k_base, in_key);
        EXPECT_TRUE(fci_write_file_atomic(snap, json, strlen(json), 0644U, &err) == FCI_OK);
        EXPECT_TRUE(fci_dist_sched_load(s_bad, snap, 100, &err) == FCI_OK);
        fci_dist_job_view_t ev;
        EXPECT_RC(fci_dist_sched_get(s_bad, 1U, 101, &ev), FCI_DIST_OK);
        EXPECT_TRUE(ev.state == FCI_DIST_JOB_EXPIRED);

        fci_dist_sched_destroy(s_bad);
    }
    (void)fci_remove_tree(root, NULL);
}

static void test_audit_state_keys_and_size(void) {
    fci_err_t err;
    fci_err_clear(&err);
    const char *k_comp =
        "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
    const char *k_in =
        "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb";
    const char *k_obj =
        "cccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccc";
    fci_dist_caps_t caps;
    make_caps(&caps, "linux", "x86_64", k_comp);

    /* Request-key bound completion/failure rejects stale results. */
    fci_dist_sched_t *s = make_sched(16U, 2U, 60000U, 60000U);
    EXPECT_TRUE(s != NULL);
    if (s != NULL) {
        char req[FCI_DIST_KEY_CAP], wrong[FCI_DIST_KEY_CAP];
        make_key(req, 'a');
        make_key(wrong, 'f');
        uint64_t id = 0U;
        EXPECT_RC(fci_dist_sched_register_worker(s, "w1", &caps, 1U, 0), FCI_DIST_OK);
        EXPECT_RC(fci_dist_sched_submit(s, &caps, req, k_in, 5000U, 0, &id), FCI_DIST_OK);
        fci_dist_job_view_t v;
        EXPECT_RC(fci_dist_sched_next_job(s, "w1", 1, &v), FCI_DIST_OK);
        EXPECT_TRUE(strcmp(v.request_key, req) == 0);
        EXPECT_RC(fci_dist_sched_complete_key(s, "w1", id, wrong, k_obj, NULL, 0, 2),
                  FCI_DIST_BAD_STATE);
        EXPECT_RC(fci_dist_sched_fail_key(s, "w1", id, wrong, "stale", 2),
                  FCI_DIST_BAD_STATE);
        EXPECT_RC(fci_dist_sched_get(s, id, 2, &v), FCI_DIST_OK);
        EXPECT_EQ_U64(v.state, FCI_DIST_JOB_RUNNING);
        EXPECT_RC(fci_dist_sched_complete_key(s, "w1", id, req, k_obj, NULL, 0, 3),
                  FCI_DIST_OK);
        EXPECT_RC(fci_dist_sched_get(s, id, 3, &v), FCI_DIST_OK);
        EXPECT_EQ_U64(v.state, FCI_DIST_JOB_DONE);
        fci_dist_sched_destroy(s);
    }

    /* Seeding raises the id high-water mark past old ids. */
    fci_dist_sched_t *s_seed = make_sched(8U, 1U, 60000U, 60000U);
    EXPECT_TRUE(s_seed != NULL);
    if (s_seed != NULL) {
        char req[FCI_DIST_KEY_CAP];
        make_key(req, '1');
        uint64_t id = 0U;
        fci_dist_sched_seed_ids(s_seed, 5000000000ULL);
        EXPECT_RC(fci_dist_sched_submit(s_seed, &caps, req, k_in, 5000U, 0, &id),
                  FCI_DIST_OK);
        EXPECT_TRUE(id >= 5000000000ULL);
        fci_dist_sched_destroy(s_seed);
    }

    /* Loading state with a fresh and an already-expired duplicate-key job must
     * not reject the whole snapshot. */
    char root[FCI_MAX_PATH], snap[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_dist_audit_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_TRUE(fci_mkdir_p(root, &err) == FCI_OK);
    EXPECT_TRUE(fci_path_join(snap, sizeof(snap), root, "dup.json") == FCI_OK);
    char json[4096];
    (void)snprintf(json, sizeof(json),
        "{\"version\":1,\"next_job_id\":3,\"jobs\":["
        "{\"id\":1,\"state\":\"pending\",\"os\":\"linux\",\"arch\":\"x86_64\","
        "\"compiler_id\":\"%s\",\"request_key\":\"%s\",\"input_key\":\"%s\","
        "\"object_key\":\"\",\"lang\":\"c\",\"input_mode\":\"preproc\","
        "\"entry_path\":\"\",\"args\":[],\"exit_code\":0,\"error\":\"\","
        "\"timeout_ms\":5000,\"remaining_ms\":1000,\"age_ms\":0},"
        "{\"id\":2,\"state\":\"pending\",\"os\":\"linux\",\"arch\":\"x86_64\","
        "\"compiler_id\":\"%s\",\"request_key\":\"%s\",\"input_key\":\"%s\","
        "\"object_key\":\"\",\"lang\":\"c\",\"input_mode\":\"preproc\","
        "\"entry_path\":\"\",\"args\":[],\"exit_code\":0,\"error\":\"\","
        "\"timeout_ms\":5000,\"remaining_ms\":0,\"age_ms\":0}]}",
        k_comp, "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa",
        k_in, k_comp,
        "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa", k_in);
    EXPECT_TRUE(fci_write_file_atomic(snap, json, strlen(json), 0644U, &err) == FCI_OK);
    fci_dist_sched_t *s_dup = make_sched(8U, 1U, 60000U, 60000U);
    EXPECT_TRUE(s_dup != NULL);
    if (s_dup != NULL) {
        EXPECT_RC(fci_dist_sched_load(s_dup, snap, 100, &err), FCI_OK);
        fci_dist_job_view_t v1, v2;
        EXPECT_RC(fci_dist_sched_get(s_dup, 1U, 100, &v1), FCI_DIST_OK);
        EXPECT_RC(fci_dist_sched_get(s_dup, 2U, 100, &v2), FCI_DIST_OK);
        EXPECT_EQ_U64(v1.state, FCI_DIST_JOB_PENDING);
        EXPECT_EQ_U64(v2.state, FCI_DIST_JOB_EXPIRED);
        fci_dist_sched_destroy(s_dup);
    }
    (void)fci_remove_tree(root, NULL);

    /* A state exceeding the loader's 16 MiB cap must fail without replacing a
     * previously valid snapshot. */
    char root2[FCI_MAX_PATH], state_path[FCI_MAX_PATH];
    (void)snprintf(root2, sizeof(root2), ".fastci_t_dist_bigstate_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_TRUE(fci_mkdir_p(root2, &err) == FCI_OK);
    EXPECT_TRUE(fci_path_join(state_path, sizeof(state_path), root2, "state.json") == FCI_OK);
    static const char k_prev[] = "previous-valid-state";
    EXPECT_TRUE(fci_write_file_atomic(state_path, k_prev, sizeof(k_prev) - 1U, 0600U, &err) ==
                  FCI_OK);
    fci_dist_sched_t *s_big = make_sched(FCI_DIST_MAX_JOBS, 1U, 60000U, 60000U);
    EXPECT_TRUE(s_big != NULL);
    if (s_big != NULL) {
        char     arg[480];
        memset(arg, 'X', sizeof(arg) - 1U);
        arg[sizeof(arg) - 1U] = '\0';
        const char *args[16];
        for (size_t ai = 0; ai < 16U; ++ai) args[ai] = arg;
        uint32_t submitted = 0U;
        for (uint32_t i = 0U; i < 2400U; ++i) {
            char inhex[FCI_DIST_KEY_CAP];
            char req[FCI_DIST_KEY_CAP];
            (void)snprintf(inhex, sizeof(inhex), "%064llx", (unsigned long long)(i + 1U));
            fci_dist_request_key(&caps, "c", inhex, args, 16U, req);
            uint64_t id = 0U;
            if (fci_dist_sched_submit_ex(s_big, &caps, "c", req, inhex, args, 16U,
                                         60000U, 0, &id) != FCI_DIST_OK) {
                break;
            }
            submitted++;
        }
        EXPECT_TRUE(submitted >= 2200U);
        fci_err_clear(&err);
        EXPECT_TRUE(fci_dist_sched_save(s_big, state_path, 1, &err) != FCI_OK);
        uint8_t *cur = NULL;
        size_t   cur_len = 0U;
        EXPECT_EQ_U64(fci_read_file(state_path, 64U, &cur, &cur_len, &err), FCI_OK);
        EXPECT_TRUE(cur != NULL && cur_len == sizeof(k_prev) - 1U &&
                    memcmp(cur, k_prev, cur_len) == 0);
        free(cur);
        fci_dist_sched_destroy(s_big);
    }
    (void)fci_remove_tree(root2, NULL);
}

int main(void) {
    test_lifecycle();
    test_capability_mismatch();
    test_slots_and_fifo();
    test_idempotent_submit();
    test_queue_full_and_invalid();
    test_expiry();
    test_queue_wait_preserves_execution_budget();
    test_queue_wait_stress();
    test_worker_loss();
    test_concurrent_submit_and_workers();
    test_randomized_state_machine();
    test_request_key();
    test_args_roundtrip();
    test_result_for_wrong_worker();
    test_hardening_regressions();
    test_terminal_slot_reclamation();
    test_dist_archive();
    test_v3_keys_quotas_stats_and_persistence();
    test_audit_regressions_128();
    test_audit_state_keys_and_size();
    if (g_failures != 0) {
        fprintf(stderr, "dist scheduler tests: %d failure(s)\n", g_failures);
        return 1;
    }
    puts("dist scheduler tests: all passed");
    return 0;
}
