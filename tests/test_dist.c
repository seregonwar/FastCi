/* FastCi - unit tests for the distributed scheduler state machine. */
#include "fastci/dist_sched.h"
#include "fastci/err.h"
#include "fastci/os.h"

#include <stdint.h>
#include <stdio.h>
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

int main(void) {
    test_lifecycle();
    test_capability_mismatch();
    test_slots_and_fifo();
    test_idempotent_submit();
    test_queue_full_and_invalid();
    test_expiry();
    test_worker_loss();
    test_concurrent_submit_and_workers();
    test_randomized_state_machine();
    test_request_key();
    test_args_roundtrip();
    test_result_for_wrong_worker();
    test_hardening_regressions();
    test_terminal_slot_reclamation();
    if (g_failures != 0) {
        fprintf(stderr, "dist scheduler tests: %d failure(s)\n", g_failures);
        return 1;
    }
    puts("dist scheduler tests: all passed");
    return 0;
}
