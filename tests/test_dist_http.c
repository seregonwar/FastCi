/* FastCi - loopback tests for the distributed HTTP transport and scheduler. */
#include "fastci/dist_http.h"
#include "fastci/dist_sched.h"
#include "fastci/dist_service.h"
#include "fastci/err.h"
#include "fastci/os.h"

#if defined(FCI_OS_WINDOWS)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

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
#define EXPECT_STATUS(actual, expected) EXPECT_EQ_U64((actual), (expected))

static void make_key(char out[FCI_DIST_KEY_CAP], uint64_t n) {
    memset(out, '0', 64U);
    out[64] = '\0';
    (void)snprintf(out + 48, 17U, "%016llx", (unsigned long long)n);
}

static void make_compiler(char out[FCI_DIST_COMPILER_ID_CAP]) {
    memset(out, 'a', 64U);
    out[64] = '\0';
}

static void make_object(char out[FCI_DIST_KEY_CAP], uint64_t id) {
    static const char hex[] = "abcdef";
    memset(out, hex[id % 6U], 64U);
    out[64] = '\0';
}

typedef struct {
    fci_dist_service_opts_t opts;
    fci_dist_http_ctl_t    *ctl;
    fci_thread_t           *thread;
    fci_status_t            status;
    fci_err_t               err;
} svc_fixture_t;

static void svc_thread_main(void *arg) {
    svc_fixture_t *f = (svc_fixture_t *)arg;
    f->status = fci_dist_service_serve(&f->opts, &f->err);
}

static bool start_service_ex(svc_fixture_t *f, uint64_t worker_ttl_ms,
                             uint32_t reaper_ms, const char *state_file,
                             uint32_t max_pending, uint32_t max_slots_per_worker) {
    memset(f, 0, sizeof(*f));
    f->ctl = fci_dist_http_ctl_create();
    if (f->ctl == NULL) return false;
    f->opts.bind_host            = "127.0.0.1";
    f->opts.port                 = 0U;
    f->opts.bearer_token         = "test-token-0123456789";
    f->opts.worker_ttl_ms        = worker_ttl_ms;
    f->opts.job_ttl_ms           = 60000U;
    f->opts.reaper_interval_ms   = reaper_ms;
    f->opts.state_file           = state_file;
    f->opts.save_interval_ms     = 500U;
    f->opts.max_pending_jobs     = max_pending;
    f->opts.max_slots_per_worker = max_slots_per_worker;
    f->opts.ctl                  = f->ctl;
    f->opts.quiet                = true;
    f->thread = fci_thread_create(svc_thread_main, f);
    if (f->thread == NULL) {
        fci_dist_http_ctl_destroy(f->ctl);
        f->ctl = NULL;
        return false;
    }
    for (uint32_t i = 0U; i < 500U; ++i) {
        if (fci_dist_http_ctl_ready(f->ctl)) return true;
        fci_sleep_ms(10U);
    }
    fci_dist_http_ctl_stop(f->ctl);
    fci_thread_join(f->thread);
    fci_dist_http_ctl_destroy(f->ctl);
    f->ctl    = NULL;
    f->thread = NULL;
    return false;
}

static bool start_service(svc_fixture_t *f, uint64_t worker_ttl_ms,
                          uint32_t reaper_ms) {
    return start_service_ex(f, worker_ttl_ms, reaper_ms, NULL, 0U, 0U);
}

static void stop_service(svc_fixture_t *f) {
    if (f->thread == NULL) return;
    fci_dist_http_ctl_stop(f->ctl);
    fci_thread_join(f->thread);
    fci_dist_http_ctl_destroy(f->ctl);
    f->ctl    = NULL;
    f->thread = NULL;
    EXPECT_EQ_U64((uint64_t)f->status, (uint64_t)FCI_OK);
}

static bool make_client(const svc_fixture_t *f, const char *token,
                        fci_dist_http_client_t *client) {
    char url[64];
    (void)snprintf(url, sizeof(url), "http://127.0.0.1:%u",
                   (unsigned)fci_dist_http_ctl_port(f->ctl));
    fci_err_t err;
    fci_err_clear(&err);
    return fci_dist_http_client_init(client, url, token, 3000U, &err) == FCI_OK;
}

static int call_http(const fci_dist_http_client_t *client, const char *method,
                     const char *path, const char *body, char **body_out) {
    fci_err_t err;
    fci_err_clear(&err);
    int    status = 0;
    size_t len    = 0U;
    fci_status_t st = fci_dist_http_client_call(client, method, path, body,
                                                body != NULL ? strlen(body) : 0U,
                                                &status, body_out, &len, &err);
    if (st != FCI_OK) {
        fprintf(stderr, "HTTP %s %s failed: %s\n", method, path,
                err.msg[0] != '\0' ? err.msg : "unknown");
        return -1;
    }
    if (body_out != NULL && *body_out != NULL) {
        EXPECT_EQ_U64(len, strlen(*body_out));
    }
    return status;
}

static uint64_t json_u64_field(const char *body, const char *key) {
    if (body == NULL) return 0U;
    char pattern[32];
    (void)snprintf(pattern, sizeof(pattern), "\"%s\":", key);
    const char *p = strstr(body, pattern);
    if (p == NULL) return 0U;
    p += strlen(pattern);
    return strtoull(p, NULL, 10);
}

static bool json_str_field(const char *body, const char *key,
                           char *out, size_t cap) {
    if (out == NULL || cap == 0U) return false;
    out[0] = '\0';
    if (body == NULL) return false;
    char pattern[48];
    (void)snprintf(pattern, sizeof(pattern), "\"%s\":\"", key);
    const char *p = strstr(body, pattern);
    if (p == NULL) return false;
    p += strlen(pattern);
    size_t n = 0U;
    while (p[n] != '\0' && p[n] != '"' && n + 1U < cap) {
        out[n] = p[n];
        n++;
    }
    if (p[n] != '"') return false;
    out[n] = '\0';
    return true;
}

static uint64_t json_job_id(const char *body) {
    return json_u64_field(body, "job_id");
}

static uint64_t json_view_id(const char *body) {
    return json_u64_field(body, "id");
}

static bool json_has(const char *body, const char *needle) {
    return body != NULL && strstr(body, needle) != NULL;
}

static void test_parse_head(void) {
    fci_dist_http_head_t h;
    const char *valid =
        "POST /dist/jobs HTTP/1.1\r\n"
        "Host: 127.0.0.1\r\n"
        "Authorization: Bearer t\r\n"
        "Content-Length: 12\r\n"
        "\r\n";
    EXPECT_TRUE(fci_dist_http_parse_head((const uint8_t *)valid, strlen(valid), &h));
    EXPECT_TRUE(strcmp(h.method, "POST") == 0);
    EXPECT_TRUE(strcmp(h.path, "/dist/jobs") == 0);
    EXPECT_EQ_U64((uint64_t)h.content_length, 12U);

    const char *query =
        "GET /dist/jobs/next?worker_id=w1 HTTP/1.1\r\n"
        "Host: x\r\n"
        "\r\n";
    EXPECT_TRUE(fci_dist_http_parse_head((const uint8_t *)query, strlen(query), &h));
    EXPECT_TRUE(strcmp(h.path, "/dist/jobs/next") == 0);
    EXPECT_TRUE(strcmp(h.query, "worker_id=w1") == 0);
    EXPECT_EQ_U64((uint64_t)h.content_length, (uint64_t)-1);

    const char *no_host =
        "GET /healthz HTTP/1.1\r\n"
        "\r\n";
    EXPECT_TRUE(!fci_dist_http_parse_head((const uint8_t *)no_host, strlen(no_host), &h));

    const char *dup_cl =
        "POST /x HTTP/1.1\r\n"
        "Host: x\r\n"
        "Content-Length: 0\r\n"
        "Content-Length: 0\r\n"
        "\r\n";
    EXPECT_TRUE(!fci_dist_http_parse_head((const uint8_t *)dup_cl, strlen(dup_cl), &h));

    const char *te =
        "POST /x HTTP/1.1\r\n"
        "Host: x\r\n"
        "Content-Length: 1\r\n"
        "Transfer-Encoding: chunked\r\n"
        "\r\n";
    EXPECT_TRUE(!fci_dist_http_parse_head((const uint8_t *)te, strlen(te), &h));

    const char *post_no_cl =
        "POST /x HTTP/1.1\r\n"
        "Host: x\r\n"
        "\r\n";
    EXPECT_TRUE(!fci_dist_http_parse_head((const uint8_t *)post_no_cl,
                                          strlen(post_no_cl), &h));

    const char *get_body =
        "GET /x HTTP/1.1\r\n"
        "Host: x\r\n"
        "Content-Length: 2\r\n"
        "\r\n";
    EXPECT_TRUE(!fci_dist_http_parse_head((const uint8_t *)get_body,
                                          strlen(get_body), &h));

    const char *fold =
        "GET /x HTTP/1.1\r\n"
        "Host: x\r\n"
        " X-Fold: yes\r\n"
        "\r\n";
    EXPECT_TRUE(!fci_dist_http_parse_head((const uint8_t *)fold, strlen(fold), &h));

    char bare[128];
    (void)snprintf(bare, sizeof(bare),
                   "GET /x HTTP/1.1\nHost: x\r\n\r\n");
    EXPECT_TRUE(!fci_dist_http_parse_head((const uint8_t *)bare, strlen(bare), &h));

    char nul[128];
    (void)snprintf(nul, sizeof(nul),
                   "GET /x HTTP/1.1\r\nHost: x\r\nX-A: a%cb\r\n\r\n", '\0');
    EXPECT_TRUE(!fci_dist_http_parse_head((const uint8_t *)nul, strlen(nul), &h));

    const char *bad_host_sp = "GET /x HTTP/1.1\r\nHost: bad host\r\n\r\n";
    EXPECT_TRUE(!fci_dist_http_parse_head((const uint8_t *)bad_host_sp,
                                          strlen(bad_host_sp), &h));
    const char *bad_host_slash = "GET /x HTTP/1.1\r\nHost: evil/path\r\n\r\n";
    EXPECT_TRUE(!fci_dist_http_parse_head((const uint8_t *)bad_host_slash,
                                          strlen(bad_host_slash), &h));
    const char *bad_host_at = "GET /x HTTP/1.1\r\nHost: user@host\r\n\r\n";
    EXPECT_TRUE(!fci_dist_http_parse_head((const uint8_t *)bad_host_at,
                                          strlen(bad_host_at), &h));
}

static void test_health_and_auth(svc_fixture_t *f) {
    fci_dist_http_client_t good, bad, none;
    EXPECT_TRUE(make_client(f, "test-token-0123456789", &good));
    EXPECT_TRUE(make_client(f, "wrong-token", &bad));
    EXPECT_TRUE(make_client(f, NULL, &none));

    char *body = NULL;
    EXPECT_STATUS(call_http(&none, "GET", "/healthz", NULL, &body), 200);
    EXPECT_TRUE(json_has(body, "\"ok\":true"));
    free(body);
    body = NULL;

    EXPECT_STATUS(call_http(&none, "GET", "/dist/jobs/1", NULL, &body), 401);
    free(body);
    body = NULL;
    EXPECT_STATUS(call_http(&bad, "GET", "/dist/jobs/1", NULL, &body), 401);
    free(body);
    body = NULL;
    EXPECT_STATUS(call_http(&good, "GET", "/dist/jobs/1", NULL, &body), 404);
    free(body);
    body = NULL;
    EXPECT_STATUS(call_http(&good, "GET", "/nope", NULL, &body), 404);
    free(body);
    body = NULL;
    EXPECT_STATUS(call_http(&good, "POST", "/healthz", "{}", &body), 405);
    free(body);
    body = NULL;
    EXPECT_STATUS(call_http(&good, "POST", "/dist/jobs", "{", &body), 400);
    free(body);
    body = NULL;
    EXPECT_STATUS(call_http(&good, "POST", "/dist/jobs", "[]", &body), 400);
    free(body);
    body = NULL;
    EXPECT_STATUS(call_http(&good, "GET", "/dist/jobs/next", NULL, &body), 400);
    free(body);
}

typedef struct {
    char  compiler[FCI_DIST_COMPILER_ID_CAP];
    char  lang[FCI_DIST_LANG_CAP];
    char  req[FCI_DIST_KEY_CAP];
    char  in[FCI_DIST_KEY_CAP];
    char  obj[FCI_DIST_KEY_CAP];
    char  body[1024];
} job_strings_t;

static void compute_request_key(job_strings_t *s, const char *const *args,
                                size_t argc) {
    fci_dist_caps_t caps;
    memset(&caps, 0, sizeof(caps));
    (void)snprintf(caps.os, sizeof(caps.os), "linux");
    (void)snprintf(caps.arch, sizeof(caps.arch), "x86_64");
    (void)snprintf(caps.compiler_id, sizeof(caps.compiler_id), "%s", s->compiler);
    if (s->lang[0] == '\0') (void)snprintf(s->lang, sizeof(s->lang), "c");
    fci_dist_request_key(&caps, s->lang, s->in, args, argc, s->req);
}

static void fill_job_strings(job_strings_t *s, uint64_t n) {
    memset(s, 0, sizeof(*s));
    make_compiler(s->compiler);
    make_key(s->in, n * 3U + 2U);
    make_object(s->obj, n);
    compute_request_key(s, NULL, 0U);
}

static int register_worker(const fci_dist_http_client_t *client, const char *id,
                           uint32_t slots) {
    char body[512];
    char compiler[FCI_DIST_COMPILER_ID_CAP];
    make_compiler(compiler);
    (void)snprintf(body, sizeof(body),
                   "{\"worker_id\":\"%s\",\"os\":\"linux\",\"arch\":\"x86_64\","
                   "\"compiler_id\":\"%s\",\"slots\":%u}",
                   id, compiler, (unsigned)slots);
    char *resp = NULL;
    int st = call_http(client, "POST", "/dist/register", body, &resp);
    free(resp);
    return st;
}

static int submit_job(const fci_dist_http_client_t *client, job_strings_t *s,
                      uint32_t timeout_ms, uint64_t *id_out) {
    (void)snprintf(s->body, sizeof(s->body),
                   "{\"request_key\":\"%s\",\"input_key\":\"%s\","
                   "\"lang\":\"%s\",\"os\":\"linux\",\"arch\":\"x86_64\","
                   "\"compiler_id\":\"%s\",\"timeout_ms\":%u}",
                   s->req, s->in, s->lang, s->compiler, (unsigned)timeout_ms);
    char *resp = NULL;
    int st = call_http(client, "POST", "/dist/jobs", s->body, &resp);
    if (st == 200 && id_out != NULL) *id_out = json_job_id(resp);
    free(resp);
    return st;
}

static int submit_args_job(const fci_dist_http_client_t *client, job_strings_t *s,
                           const char *const *args, size_t argc,
                           uint32_t timeout_ms, uint64_t *id_out) {
    char arg_json[512];
    size_t pos = 0U;
    arg_json[0] = '\0';
    for (size_t i = 0U; i < argc; ++i) {
        int n = snprintf(arg_json + pos, sizeof(arg_json) - pos, "%s\"%s\"",
                         (i == 0U) ? "" : ",", args[i]);
        if (n <= 0 || (size_t)n >= sizeof(arg_json) - pos) return 400;
        pos += (size_t)n;
    }
    compute_request_key(s, args, argc);
    (void)snprintf(s->body, sizeof(s->body),
                   "{\"request_key\":\"%s\",\"input_key\":\"%s\","
                   "\"lang\":\"%s\",\"os\":\"linux\",\"arch\":\"x86_64\","
                   "\"compiler_id\":\"%s\",\"args\":[%s],\"timeout_ms\":%u}",
                   s->req, s->in, s->lang, s->compiler, arg_json,
                   (unsigned)timeout_ms);
    char *resp = NULL;
    int st = call_http(client, "POST", "/dist/jobs", s->body, &resp);
    if (st == 200 && id_out != NULL) *id_out = json_job_id(resp);
    free(resp);
    return st;
}

static int next_job(const fci_dist_http_client_t *client, const char *worker,
                    uint64_t *id_out, char *input_out, size_t input_cap) {
    char path[128];
    (void)snprintf(path, sizeof(path), "/dist/jobs/next?worker_id=%s", worker);
    char *resp = NULL;
    int st = call_http(client, "GET", path, NULL, &resp);
    if (st == 200 && id_out != NULL) *id_out = json_view_id(resp);
    if (st == 200 && input_out != NULL && input_cap > 0U) {
        const char *p = (resp != NULL) ? strstr(resp, "\"input_key\":\"") : NULL;
        input_out[0] = '\0';
        if (p != NULL) {
            p += 13;
            size_t n = 0U;
            while (n + 1U < input_cap && p[n] != '\0' && p[n] != '"') n++;
            memcpy(input_out, p, n);
            input_out[n] = '\0';
        }
    }
    free(resp);
    return st;
}

static int result_job(const fci_dist_http_client_t *client, uint64_t id,
                      const char *worker, const job_strings_t *s) {
    char path[64];
    char body[512];
    (void)snprintf(path, sizeof(path), "/dist/jobs/%llu/result",
                   (unsigned long long)id);
    (void)snprintf(body, sizeof(body),
                   "{\"worker_id\":\"%s\",\"request_key\":\"%s\","
                   "\"object_key\":\"%s\",\"exit_code\":0}",
                   worker, s->req, s->obj);
    char *resp = NULL;
    int st = call_http(client, "POST", path, body, &resp);
    free(resp);
    return st;
}

static int get_job(const fci_dist_http_client_t *client, uint64_t id,
                   char **body_out) {
    char path[64];
    (void)snprintf(path, sizeof(path), "/dist/jobs/%llu",
                   (unsigned long long)id);
    return call_http(client, "GET", path, NULL, body_out);
}

static void test_job_flow(svc_fixture_t *f) {
    fci_dist_http_client_t c;
    EXPECT_TRUE(make_client(f, "test-token-0123456789", &c));

    EXPECT_STATUS(register_worker(&c, "w1", 2U), 200);
    EXPECT_STATUS(register_worker(&c, "w1", 2U), 200);
    EXPECT_STATUS(register_worker(&c, "w2", 1U), 200);

    char bad_body[512];
    (void)snprintf(bad_body, sizeof(bad_body),
                   "{\"worker_id\":\"w3\",\"os\":\"linux\",\"arch\":\"x86_64\","
                   "\"compiler_id\":\"zzzz\",\"slots\":1}");
    char *resp = NULL;
    EXPECT_STATUS(call_http(&c, "POST", "/dist/register", bad_body, &resp), 400);
    free(resp);
    resp = NULL;

    job_strings_t s;
    fill_job_strings(&s, 1U);
    uint64_t id1 = 0U, id_dup = 0U;
    EXPECT_STATUS(submit_job(&c, &s, 30000U, &id1), 200);
    EXPECT_TRUE(id1 != 0U);
    EXPECT_STATUS(submit_job(&c, &s, 30000U, &id_dup), 200);
    EXPECT_EQ_U64(id1, id_dup);

    job_strings_t collide = s;
    make_key(collide.in, 777U);
    EXPECT_STATUS(submit_job(&c, &collide, 30000U, &id_dup), 400);
    collide = s;
    (void)snprintf(collide.body, sizeof(collide.body),
                   "{\"request_key\":\"%s\",\"input_key\":\"%s\","
                   "\"os\":\"linux\",\"arch\":\"aarch64\",\"compiler_id\":\"%s\","
                   "\"timeout_ms\":30000}",
                   collide.req, collide.in, collide.compiler);
    char *collision_resp = NULL;
    EXPECT_STATUS(call_http(&c, "POST", "/dist/jobs", collide.body, &collision_resp), 400);
    free(collision_resp);

    resp = NULL;
    EXPECT_STATUS(get_job(&c, id1, &resp), 200);
    EXPECT_TRUE(json_has(resp, "\"state\":\"pending\""));
    free(resp);

    uint64_t next_id = 0U;
    char input[FCI_DIST_KEY_CAP];
    EXPECT_STATUS(next_job(&c, "w1", &next_id, input, sizeof(input)), 200);
    EXPECT_EQ_U64(next_id, id1);
    EXPECT_TRUE(strcmp(input, s.in) == 0);
    EXPECT_STATUS(next_job(&c, "w1", &next_id, NULL, 0U), 204);

    /* A result from a worker that does not own the job must be rejected. */
    EXPECT_STATUS(result_job(&c, id1, "w2", &s), 409);

    EXPECT_STATUS(result_job(&c, id1, "w1", &s), 200);
    EXPECT_STATUS(result_job(&c, id1, "w1", &s), 409);

    resp = NULL;
    EXPECT_STATUS(get_job(&c, id1, &resp), 200);
    EXPECT_TRUE(json_has(resp, "\"state\":\"done\""));
    EXPECT_TRUE(json_has(resp, s.obj));
    free(resp);

    resp = NULL;
    EXPECT_STATUS(get_job(&c, 999999U, &resp), 404);
    free(resp);

    /* Forwarded code-generation args are bound to the request key and returned
     * verbatim to the worker. */
    job_strings_t args_job;
    fill_job_strings(&args_job, 2U);
    const char *args[2] = {"-O2", "-fPIC"};
    uint64_t args_id = 0U;
    EXPECT_STATUS(submit_args_job(&c, &args_job, args, 2U, 30000U, &args_id), 200);
    EXPECT_TRUE(args_id != 0U);
    uint64_t args_next = 0U;
    EXPECT_STATUS(next_job(&c, "w1", &args_next, NULL, 0U), 200);
    EXPECT_EQ_U64(args_next, args_id);
    resp = NULL;
    EXPECT_STATUS(get_job(&c, args_id, &resp), 200);
    EXPECT_TRUE(json_has(resp, "\"lang\":\"c\""));
    EXPECT_TRUE(json_has(resp, "\"args\":[\"-O2\",\"-fPIC\"]"));
    free(resp);
    EXPECT_STATUS(result_job(&c, args_id, "w1", &args_job), 200);

    /* A key computed without the args must be rejected. */
    job_strings_t bad_key;
    fill_job_strings(&bad_key, 3U);
    (void)snprintf(bad_key.req, sizeof(bad_key.req), "%s", args_job.req);
    EXPECT_STATUS(submit_job(&c, &bad_key, 30000U, &args_id), 400);

    /* Heartbeat for an unknown worker is a 404, not a silent success. */
    resp = NULL;
    EXPECT_STATUS(call_http(&c, "POST", "/dist/heartbeat",
                            "{\"worker_id\":\"ghost\"}", &resp), 404);
    free(resp);

    /* Client URL/token/method validation regressions. */
    fci_dist_http_client_t bad_cli;
    fci_err_t cerr;
    fci_err_clear(&cerr);
    EXPECT_TRUE(fci_dist_http_client_init(&bad_cli, "http://::1:8981", "tok", 500U, &cerr) != FCI_OK);
    char big_tok[FCI_DIST_HTTP_AUTH_CAP];
    memset(big_tok, 'a', sizeof(big_tok) - 1U);
    big_tok[sizeof(big_tok) - 1U] = '\0';
    big_tok[FCI_DIST_HTTP_AUTH_CAP - 7U] = '\0'; /* "Bearer " + token would overflow */
    fci_err_clear(&cerr);
    EXPECT_TRUE(fci_dist_http_client_init(&bad_cli, "http://127.0.0.1:8981", big_tok, 500U, &cerr) != FCI_OK);
    big_tok[FCI_DIST_HTTP_AUTH_CAP - 8U] = '\0'; /* exact max that fits */
    fci_err_clear(&cerr);
    EXPECT_TRUE(fci_dist_http_client_init(&bad_cli, "http://127.0.0.1:8981", big_tok, 500U, &cerr) == FCI_OK);
    resp = NULL;
    EXPECT_STATUS(call_http(&c, "GET\r\nX-Bad: 1", "/healthz", NULL, &resp), -1);
    free(resp);
    resp = NULL;
    EXPECT_STATUS(call_http(&c, "get", "/healthz", NULL, &resp), -1);
    free(resp);

    /* Malformed result payloads ("error" + "object_key", non-string error, empty error). */
    job_strings_t mr;
    fill_job_strings(&mr, 99U);
    uint64_t mr_id = 0U;
    EXPECT_STATUS(submit_job(&c, &mr, 30000U, &mr_id), 200);
    uint64_t mr_next = 0U;
    EXPECT_STATUS(next_job(&c, "w1", &mr_next, NULL, 0U), 200);
    EXPECT_EQ_U64(mr_next, mr_id);
    char rpath[64];
    (void)snprintf(rpath, sizeof(rpath), "/dist/jobs/%llu/result",
                   (unsigned long long)mr_id);
    char rbody[512];
    (void)snprintf(rbody, sizeof(rbody),
                   "{\"worker_id\":\"w1\",\"object_key\":\"%s\",\"error\":\"boom\",\"exit_code\":0}",
                   mr.obj);
    resp = NULL;
    EXPECT_STATUS(call_http(&c, "POST", rpath, rbody, &resp), 400);
    free(resp);
    resp = NULL;
    EXPECT_STATUS(call_http(&c, "POST", rpath,
                            "{\"worker_id\":\"w1\",\"error\":123,\"exit_code\":1}", &resp), 400);
    free(resp);
    resp = NULL;
    EXPECT_STATUS(call_http(&c, "POST", rpath,
                            "{\"worker_id\":\"w1\",\"error\":\"\",\"exit_code\":1}", &resp), 400);
    free(resp);
    EXPECT_STATUS(result_job(&c, mr_id, "w1", &mr), 200);
}

static void test_failure_and_expiry(svc_fixture_t *f) {
    fci_dist_http_client_t c;
    EXPECT_TRUE(make_client(f, "test-token-0123456789", &c));
    EXPECT_STATUS(register_worker(&c, "w1", 1U), 200);

    job_strings_t s;
    fill_job_strings(&s, 10U);
    uint64_t id = 0U;
    EXPECT_STATUS(submit_job(&c, &s, 30000U, &id), 200);
    uint64_t got = 0U;
    EXPECT_STATUS(next_job(&c, "w1", &got, NULL, 0U), 200);
    EXPECT_EQ_U64(got, id);

    char path[64];
    (void)snprintf(path, sizeof(path), "/dist/jobs/%llu/result",
                   (unsigned long long)id);
    char body[512];
    (void)snprintf(body, sizeof(body),
                   "{\"worker_id\":\"w1\",\"request_key\":\"%s\",\"exit_code\":1}", s.req);
    char *resp = NULL;
    EXPECT_STATUS(call_http(&c, "POST", path, body, &resp), 200);
    free(resp);
    resp = NULL;
    EXPECT_STATUS(get_job(&c, id, &resp), 200);
    EXPECT_TRUE(json_has(resp, "\"state\":\"failed\""));
    EXPECT_TRUE(json_has(resp, "compiler exited 1"));
    free(resp);

    /* No worker: the job expires on the reaper and later results are rejected. */
    fill_job_strings(&s, 11U);
    uint64_t id2 = 0U;
    EXPECT_STATUS(submit_job(&c, &s, 100U, &id2), 200);
    fci_sleep_ms(350U);
    resp = NULL;
    EXPECT_STATUS(get_job(&c, id2, &resp), 200);
    EXPECT_TRUE(json_has(resp, "\"state\":\"expired\""));
    free(resp);
    EXPECT_STATUS(result_job(&c, id2, "w1", &s), 409);
}

static void test_worker_loss(svc_fixture_t *f) {
    fci_dist_http_client_t c;
    EXPECT_TRUE(make_client(f, "test-token-0123456789", &c));
    EXPECT_STATUS(register_worker(&c, "w1", 1U), 200);
    job_strings_t s;
    fill_job_strings(&s, 20U);
    uint64_t id = 0U;
    EXPECT_STATUS(submit_job(&c, &s, 5000U, &id), 200);
    uint64_t got = 0U;
    EXPECT_STATUS(next_job(&c, "w1", &got, NULL, 0U), 200);

    /* worker_ttl_ms is 150 in this fixture; no heartbeat arrives. */
    bool failed = false;
    for (uint32_t i = 0U; i < 100U && !failed; ++i) {
        fci_sleep_ms(25U);
        char *resp = NULL;
        if (get_job(&c, id, &resp) == 200 && json_has(resp, "\"state\":\"failed\"")) {
            failed = true;
        }
        free(resp);
    }
    EXPECT_TRUE(failed);
    EXPECT_STATUS(result_job(&c, id, "w1", &s), 409);
}

typedef struct {
    const fci_dist_http_client_t *client;
    uint64_t                      base;
    uint64_t                     *ids;
    uint32_t                      count;
    uint32_t                      ok;
} submitter_t;

static void submitter_main(void *arg) {
    submitter_t *s = (submitter_t *)arg;
    for (uint32_t i = 0U; i < s->count; ++i) {
        job_strings_t js;
        fill_job_strings(&js, s->base + i);
        uint64_t id = 0U;
        if (submit_job(s->client, &js, 30000U, &id) == 200 && id != 0U) {
            s->ids[i] = id;
            s->ok++;
        }
    }
}

typedef struct {
    const fci_dist_http_client_t *client;
    char                          worker[16];
    fci_mutex_t                  *mu;
    uint32_t                     *done;
    uint32_t                      target;
    bool                         *stop;
    uint32_t                      errors;
} worker_t;

static void worker_main(void *arg) {
    worker_t *w = (worker_t *)arg;
    for (;;) {
        fci_mutex_lock(w->mu);
        bool stop = *w->stop || (*w->done >= w->target);
        fci_mutex_unlock(w->mu);
        if (stop) break;

        uint64_t id = 0U;
        int st = next_job(w->client, w->worker, &id, NULL, 0U);
        if (st == 200) {
            job_strings_t js;
            memset(&js, 0, sizeof(js));
            char *view = NULL;
            bool got_view = get_job(w->client, id, &view) == 200 &&
                            json_str_field(view, "request_key", js.req, sizeof(js.req));
            free(view);
            make_object(js.obj, id);
            int rst = got_view ? result_job(w->client, id, w->worker, &js) : 400;
            if (rst == 200) {
                fci_mutex_lock(w->mu);
                (*w->done)++;
                fci_mutex_unlock(w->mu);
            } else {
                fci_mutex_lock(w->mu);
                w->errors++;
                fci_mutex_unlock(w->mu);
            }
        } else if (st == 204) {
            fci_sleep_ms(5U);
        } else {
            fci_mutex_lock(w->mu);
            w->errors++;
            fci_mutex_unlock(w->mu);
            fci_sleep_ms(10U);
        }
    }
}

static void test_concurrent_clients(svc_fixture_t *f) {
    fci_dist_http_client_t c;
    EXPECT_TRUE(make_client(f, "test-token-0123456789", &c));
    const uint32_t submitters = 4U;
    const uint32_t per = 10U;
    const uint32_t total = submitters * per;
    uint64_t ids[40];
    memset(ids, 0, sizeof(ids));

    fci_dist_http_client_t clients[4];
    submitter_t subs[4];
    fci_thread_t *threads[4];
    for (uint32_t i = 0U; i < submitters; ++i) {
        EXPECT_TRUE(make_client(f, "test-token-0123456789", &clients[i]));
        memset(&subs[i], 0, sizeof(subs[i]));
        subs[i].client = &clients[i];
        subs[i].base   = 100U + (uint64_t)i * per;
        subs[i].ids    = &ids[i * per];
        subs[i].count  = per;
        threads[i]     = fci_thread_create(submitter_main, &subs[i]);
        EXPECT_TRUE(threads[i] != NULL);
    }
    for (uint32_t i = 0U; i < submitters; ++i) {
        if (threads[i] != NULL) fci_thread_join(threads[i]);
        EXPECT_EQ_U64(subs[i].ok, per);
    }

    uint32_t seen = 0U;
    for (uint32_t i = 0U; i < total; ++i) {
        EXPECT_TRUE(ids[i] != 0U);
        for (uint32_t j = 0U; j < i; ++j) {
            EXPECT_TRUE(ids[i] != ids[j]);
        }
        if (ids[i] != 0U) seen++;
    }
    EXPECT_EQ_U64(seen, total);

    for (uint32_t i = 0U; i < 4U; ++i) {
        char wid[16];
        (void)snprintf(wid, sizeof(wid), "cw%u", (unsigned)i);
        EXPECT_STATUS(register_worker(&c, wid, 2U), 200);
    }

    fci_mutex_t *mu = fci_mutex_create();
    EXPECT_TRUE(mu != NULL);
    uint32_t done = 0U;
    bool     stop_workers = false;
    worker_t workers[4];
    fci_dist_http_client_t wclients[4];
    fci_thread_t *wthreads[4];
    for (uint32_t i = 0U; i < 4U; ++i) {
        EXPECT_TRUE(make_client(f, "test-token-0123456789", &wclients[i]));
        char wid[16];
        (void)snprintf(wid, sizeof(wid), "cw%u", (unsigned)i);
        memset(&workers[i], 0, sizeof(workers[i]));
        workers[i].client = &wclients[i];
        (void)snprintf(workers[i].worker, sizeof(workers[i].worker), "%s", wid);
        workers[i].mu     = mu;
        workers[i].done   = &done;
        workers[i].target = total;
        workers[i].stop   = &stop_workers;
        wthreads[i] = fci_thread_create(worker_main, &workers[i]);
        EXPECT_TRUE(wthreads[i] != NULL);
    }
    for (uint32_t i = 0U; i < 200U; ++i) {
        fci_mutex_lock(mu);
        bool finished = (done >= total);
        fci_mutex_unlock(mu);
        if (finished) break;
        fci_sleep_ms(25U);
    }
    fci_mutex_lock(mu);
    stop_workers = true;
    uint32_t final_done = done;
    fci_mutex_unlock(mu);
    for (uint32_t i = 0U; i < 4U; ++i) {
        if (wthreads[i] != NULL) fci_thread_join(wthreads[i]);
        EXPECT_EQ_U64(workers[i].errors, 0U);
    }
    EXPECT_EQ_U64(final_done, total);
    fci_mutex_destroy(mu);

    for (uint32_t i = 0U; i < total; ++i) {
        if (ids[i] == 0U) continue;
        char *resp = NULL;
        EXPECT_STATUS(get_job(&c, ids[i], &resp), 200);
        EXPECT_TRUE(json_has(resp, "\"state\":\"done\""));
        free(resp);
    }
}

static void test_phase3_stats_metrics_quotas_and_persistence(void) {
    char cwd[FCI_MAX_PATH], root[FCI_MAX_PATH], state_file[FCI_MAX_PATH];
    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_TRUE(fci_getcwd(cwd, sizeof(cwd), &err) == FCI_OK);
    EXPECT_TRUE(fci_path_join(root, sizeof(root), cwd, ".fastci-dist-http-state") == FCI_OK);
    (void)fci_remove_tree(root, NULL);
    fci_err_clear(&err);
    EXPECT_TRUE(fci_mkdir_p(root, &err) == FCI_OK);
    EXPECT_TRUE(fci_path_join(state_file, sizeof(state_file), root, "state.json") == FCI_OK);

    svc_fixture_t f;
    EXPECT_TRUE(start_service_ex(&f, 30000U, 50U, state_file, 2U, 4U));
    if (f.thread == NULL) {
        (void)fci_remove_tree(root, NULL);
        return;
    }

    fci_dist_http_client_t c;
    EXPECT_TRUE(make_client(&f, "test-token-0123456789", &c));

    /* Quota: max_slots_per_worker = 4 -> 5 slots returns HTTP 429. */
    EXPECT_STATUS(register_worker(&c, "w1", 5U), 429);
    EXPECT_STATUS(register_worker(&c, "w1", 2U), 200);

    /* Quota: max_pending_jobs = 2 -> 3rd pending job returns HTTP 429. */
    job_strings_t j1, j2, j3;
    fill_job_strings(&j1, 501U);
    fill_job_strings(&j2, 502U);
    fill_job_strings(&j3, 503U);
    uint64_t id1 = 0U, id2 = 0U, id3 = 0U;
    EXPECT_STATUS(submit_job(&c, &j1, 30000U, &id1), 200);
    EXPECT_STATUS(submit_job(&c, &j2, 30000U, &id2), 200);
    EXPECT_STATUS(submit_job(&c, &j3, 30000U, &id3), 429);

    /* Observability: /dist/stats (JSON) and /dist/metrics (Prometheus) require auth. */
    fci_dist_http_client_t unauth;
    EXPECT_TRUE(make_client(&f, "wrong-token", &unauth));
    char *resp = NULL;
    EXPECT_STATUS(call_http(&unauth, "GET", "/dist/stats", NULL, &resp), 401);
    free(resp);
    resp = NULL;
    EXPECT_STATUS(call_http(&unauth, "GET", "/dist/metrics", NULL, &resp), 401);
    free(resp);

    resp = NULL;
    EXPECT_STATUS(call_http(&c, "GET", "/dist/stats", NULL, &resp), 200);
    EXPECT_TRUE(json_has(resp, "\"workers_active\":1"));
    EXPECT_TRUE(json_has(resp, "\"pending\":2"));
    EXPECT_TRUE(json_has(resp, "\"submitted\":2"));
    EXPECT_TRUE(json_has(resp, "\"quota_rejected\":2"));
    EXPECT_TRUE(json_has(resp, "\"worker_id\":\"w1\""));
    free(resp);

    resp = NULL;
    EXPECT_STATUS(call_http(&c, "GET", "/dist/metrics", NULL, &resp), 200);
    EXPECT_TRUE(json_has(resp, "fastci_dist_jobs{state=\"pending\"} 2"));
    EXPECT_TRUE(json_has(resp, "fastci_dist_jobs_submitted_total 2"));
    EXPECT_TRUE(json_has(resp, "fastci_dist_jobs_quota_rejected_total 2"));
    EXPECT_TRUE(json_has(resp, "fastci_dist_worker_slots{worker_id=\"w1\",os=\"linux\",arch=\"x86_64\"} 2"));
    free(resp);

    /* Claim id1 (RUNNING) while id2 stays PENDING, then stop service cleanly. */
    uint64_t claimed = 0U;
    EXPECT_STATUS(next_job(&c, "w1", &claimed, NULL, 0U), 200);
    EXPECT_EQ_U64(claimed, id1);
    stop_service(&f);
    EXPECT_TRUE(fci_file_exists(state_file));

    /* Restart service from state_file: RUNNING id1 must be re-queued as pending! */
    EXPECT_TRUE(start_service_ex(&f, 30000U, 50U, state_file, 2U, 4U));
    if (f.thread != NULL) {
        EXPECT_TRUE(make_client(&f, "test-token-0123456789", &c));
        resp = NULL;
        EXPECT_STATUS(get_job(&c, id1, &resp), 200);
        EXPECT_TRUE(json_has(resp, "\"state\":\"pending\""));
        free(resp);
        resp = NULL;
        EXPECT_STATUS(get_job(&c, id2, &resp), 200);
        EXPECT_TRUE(json_has(resp, "\"state\":\"pending\""));
        free(resp);

        EXPECT_STATUS(register_worker(&c, "w1", 2U), 200);
        uint64_t r1 = 0U, r2 = 0U;
        EXPECT_STATUS(next_job(&c, "w1", &r1, NULL, 0U), 200);
        EXPECT_STATUS(next_job(&c, "w1", &r2, NULL, 0U), 200);
        EXPECT_TRUE((r1 == id1 && r2 == id2) || (r1 == id2 && r2 == id1));
        EXPECT_STATUS(result_job(&c, id1, "w1", &j1), 200);
        EXPECT_STATUS(result_job(&c, id2, "w1", &j2), 200);

        resp = NULL;
        EXPECT_STATUS(call_http(&c, "GET", "/dist/stats", NULL, &resp), 200);
        EXPECT_TRUE(json_has(resp, "\"done\":2"));
        EXPECT_TRUE(json_has(resp, "\"completed\":2"));
        free(resp);
        stop_service(&f);
    }

    (void)fci_remove_tree(root, NULL);
}

static bool raw_http_send(uint16_t port, const char *req, char *out, size_t cap) {
    out[0] = '\0';
#if defined(FCI_OS_WINDOWS)
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return false;
    SOCKET s = socket(AF_INET, SOCK_STREAM, 0);
    if (s == INVALID_SOCKET) return false;
#else
    int s = socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) return false;
#endif
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port   = htons(port);
#if defined(FCI_OS_WINDOWS)
    int addrlen = (int)sizeof(addr);
#else
    socklen_t addrlen = (socklen_t)sizeof(addr);
#endif
    if (inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr) != 1 ||
        connect(s, (struct sockaddr *)&addr, addrlen) != 0) {
#if defined(FCI_OS_WINDOWS)
        closesocket(s);
#else
        close(s);
#endif
        return false;
    }
    size_t rlen = strlen(req);
    size_t sent = 0U;
    while (sent < rlen) {
#if defined(FCI_OS_WINDOWS)
        int n = send(s, req + sent, (int)(rlen - sent), 0);
#else
        ssize_t n = send(s, req + sent, rlen - sent, 0);
#endif
        if (n <= 0) break;
        sent += (size_t)n;
    }
    size_t got = 0U;
    while (got + 1U < cap) {
#if defined(FCI_OS_WINDOWS)
        int n = recv(s, out + got, (int)(cap - 1U - got), 0);
#else
        ssize_t n = recv(s, out + got, cap - 1U - got, 0);
#endif
        if (n <= 0) break;
        got += (size_t)n;
    }
    out[got] = '\0';
#if defined(FCI_OS_WINDOWS)
    closesocket(s);
#else
    close(s);
#endif
    return got > 0U;
}

static void test_audit_regressions_128_http(void) {
    svc_fixture_t f;
    EXPECT_TRUE(start_service(&f, 30000U, 50U));
    if (f.thread == NULL) return;

    fci_dist_http_client_t c;
    EXPECT_TRUE(make_client(&f, "test-token-0123456789", &c));
    char comp[FCI_DIST_COMPILER_ID_CAP], sys_a[FCI_DIST_KEY_CAP], sys_b[FCI_DIST_KEY_CAP];
    char rk[FCI_DIST_KEY_CAP], ik[FCI_DIST_KEY_CAP], ok[FCI_DIST_KEY_CAP], sk[FCI_DIST_KEY_CAP];
    make_compiler(comp);
    make_key(sys_a, 11U);
    make_key(sys_b, 22U);
    make_key(ik, 44U);
    make_object(ok, 55U);
    make_key(sk, 66U);

    fci_dist_caps_t c_musl;
    memset(&c_musl, 0, sizeof(c_musl));
    (void)snprintf(c_musl.os, sizeof(c_musl.os), "linux");
    (void)snprintf(c_musl.arch, sizeof(c_musl.arch), "x86_64");
    (void)snprintf(c_musl.compiler_id, sizeof(c_musl.compiler_id), "%s", comp);
    (void)snprintf(c_musl.target_triple, sizeof(c_musl.target_triple),
                   "x86_64-unknown-linux-musl");
    (void)snprintf(c_musl.sysroot_hash, sizeof(c_musl.sysroot_hash), "%s", sys_b);
    fci_dist_request_key(&c_musl, "c", ik, NULL, 0U, rk);

    char body[1024];
    char *resp = NULL;
    /* #9: Register two workers with distinct target_triple + sysroot_hash. */
    (void)snprintf(body, sizeof(body),
                   "{\"worker_id\":\"w1\",\"os\":\"linux\",\"arch\":\"x86_64\","
                   "\"compiler_id\":\"%s\",\"target_triple\":\"x86_64-unknown-linux-gnu\","
                   "\"sysroot_hash\":\"%s\",\"slots\":2}", comp, sys_a);
    EXPECT_STATUS(call_http(&c, "POST", "/dist/register", body, &resp), 200);
    free(resp);

    (void)snprintf(body, sizeof(body),
                   "{\"worker_id\":\"w2\",\"os\":\"linux\",\"arch\":\"x86_64\","
                   "\"compiler_id\":\"%s\",\"target_triple\":\"x86_64-unknown-linux-musl\","
                   "\"sysroot_hash\":\"%s\",\"slots\":3}", comp, sys_b);
    resp = NULL;
    EXPECT_STATUS(call_http(&c, "POST", "/dist/register", body, &resp), 200);
    free(resp);

    /* #19a: 204 No Content MUST omit Content-Length (RFC 9110 §8.6). */
    char raw_req[512], raw_resp[2048];
    (void)snprintf(raw_req, sizeof(raw_req),
                   "GET /dist/jobs/next?worker_id=w1 HTTP/1.1\r\n"
                   "Host: 127.0.0.1\r\n"
                   "Authorization: Bearer test-token-0123456789\r\n"
                   "Connection: close\r\n\r\n");
    EXPECT_TRUE(raw_http_send(fci_dist_http_ctl_port(f.ctl), raw_req,
                              raw_resp, sizeof(raw_resp)));
    EXPECT_TRUE(strstr(raw_resp, "204 No Content") != NULL);
    EXPECT_TRUE(strstr(raw_resp, "Content-Length:") == NULL);

    /* #19b: Prometheus /dist/metrics must emit each worker metric family contiguously. */
    resp = NULL;
    EXPECT_STATUS(call_http(&c, "GET", "/dist/metrics", NULL, &resp), 200);
    if (resp != NULL) {
        const char *t_slots = strstr(resp, "# TYPE fastci_dist_worker_slots ");
        const char *t_used  = strstr(resp, "# TYPE fastci_dist_worker_used_slots ");
        const char *m_w1    = strstr(resp, "fastci_dist_worker_slots{worker_id=\"w1\"");
        const char *m_w2    = strstr(resp, "fastci_dist_worker_slots{worker_id=\"w2\"");
        EXPECT_TRUE(t_slots != NULL && t_used != NULL && m_w1 != NULL && m_w2 != NULL);
        if (t_slots != NULL && t_used != NULL && m_w1 != NULL && m_w2 != NULL) {
            EXPECT_TRUE(strstr(t_slots + 1, "# TYPE fastci_dist_worker_slots ") == NULL);
            EXPECT_TRUE(m_w1 > t_slots && m_w1 < t_used);
            EXPECT_TRUE(m_w2 > t_slots && m_w2 < t_used);
        }
    }
    free(resp);

    /* #9 + #12: Submit musl job; w1 cannot claim, w2 claims & completes with stderr_key. */
    (void)snprintf(body, sizeof(body),
                   "{\"request_key\":\"%s\",\"input_key\":\"%s\","
                   "\"os\":\"linux\",\"arch\":\"x86_64\",\"compiler_id\":\"%s\","
                   "\"target_triple\":\"x86_64-unknown-linux-musl\","
                   "\"sysroot_hash\":\"%s\",\"lang\":\"c\",\"timeout_ms\":10000}",
                   rk, ik, comp, sys_b);
    resp = NULL;
    EXPECT_STATUS(call_http(&c, "POST", "/dist/jobs", body, &resp), 200);
    uint64_t jid = (resp != NULL) ? json_u64_field(resp, "job_id") : 0U;
    free(resp);
    EXPECT_TRUE(jid != 0U);

    uint64_t got = 0U;
    EXPECT_STATUS(next_job(&c, "w1", &got, NULL, 0U), 204);
    EXPECT_STATUS(next_job(&c, "w2", &got, NULL, 0U), 200);
    EXPECT_EQ_U64(got, jid);

    char rpath[64];
    (void)snprintf(rpath, sizeof(rpath), "/dist/jobs/%llu/result", (unsigned long long)jid);
    (void)snprintf(body, sizeof(body),
                   "{\"worker_id\":\"w2\",\"request_key\":\"%s\","
                   "\"object_key\":\"%s\",\"stderr_key\":\"%s\","
                   "\"exit_code\":0}", rk, ok, sk);
    resp = NULL;
    EXPECT_STATUS(call_http(&c, "POST", rpath, body, &resp), 200);
    free(resp);

    resp = NULL;
    EXPECT_STATUS(get_job(&c, jid, &resp), 200);
    EXPECT_TRUE(json_has(resp, sk));
    free(resp);

    stop_service(&f);
}

typedef struct {
    fci_dist_http_client_t client;
    job_strings_t          job;
    uint64_t               job_id;
    bool                   do_complete;
    int                    status;
    fci_mutex_t           *mu;
    fci_cond_t            *cv;
    bool                   started;
} lp_trigger_arg_t;

static void lp_wait_started(lp_trigger_arg_t *a) {
    if (a->mu == NULL) return;
    fci_mutex_lock(a->mu);
    for (unsigned i = 0U; i < 500U && !a->started; ++i) {
        (void)fci_cond_timedwait(a->cv, a->mu, 10U);
    }
    fci_mutex_unlock(a->mu);
}

static void lp_trigger_thread(void *arg) {
    lp_trigger_arg_t *a = (lp_trigger_arg_t *)arg;
    /* Signal readiness before the test starts its long-poll timer, so slow
     * ASan thread startup is not mistaken for a slow server wake-up. */
    if (a->mu != NULL) {
        fci_mutex_lock(a->mu);
        a->started = true;
        if (a->cv != NULL) fci_cond_broadcast(a->cv);
        fci_mutex_unlock(a->mu);
    }
    fci_sleep_ms(35U);
    if (!a->do_complete) {
        a->status = submit_job(&a->client, &a->job, 30000U, &a->job_id);
    } else {
        a->status = result_job(&a->client, a->job_id, "w1", &a->job);
    }
}

static void test_dist_long_poll_and_query_validation(void) {
    svc_fixture_t f;
    EXPECT_TRUE(start_service(&f, 30000U, 50U));
    if (f.thread == NULL) return;

    fci_dist_http_client_t c;
    EXPECT_TRUE(make_client(&f, "test-token-0123456789", &c));
    EXPECT_STATUS(register_worker(&c, "w1", 2U), 200);

    /* Query parameter validation: malformed wait_ms / unknown params -> 400 */
    char *resp = NULL;
    EXPECT_STATUS(call_http(&c, "GET", "/dist/jobs/next?worker_id=w1&wait_ms=abc", NULL, &resp), 400);
    free(resp);
    resp = NULL;
    EXPECT_STATUS(call_http(&c, "GET", "/dist/jobs/next?worker_id=w1&extra=1", NULL, &resp), 400);
    free(resp);

    fci_mutex_t *lp_mu = fci_mutex_create();
    fci_cond_t  *lp_cv = fci_cond_create();
    EXPECT_TRUE(lp_mu != NULL && lp_cv != NULL);

    /* 1. Long-poll /dist/jobs/next wakes promptly when a job is submitted */
    lp_trigger_arg_t sub;
    memset(&sub, 0, sizeof(sub));
    EXPECT_TRUE(make_client(&f, "test-token-0123456789", &sub.client));
    fill_job_strings(&sub.job, 777U);
    sub.do_complete = false;
    sub.mu          = lp_mu;
    sub.cv          = lp_cv;
    fci_thread_t *th1 = fci_thread_create(lp_trigger_thread, &sub);
    EXPECT_TRUE(th1 != NULL);
    lp_wait_started(&sub);

    uint64_t t0 = fci_now_ns();
    resp = NULL;
    int st_next = call_http(&c, "GET", "/dist/jobs/next?worker_id=w1&wait_ms=500", NULL, &resp);
    uint64_t next_ms = (fci_now_ns() - t0) / 1000000ULL;
    if (th1 != NULL) fci_thread_join(th1);
    EXPECT_STATUS(sub.status, 200);
    EXPECT_STATUS(st_next, 200);
    EXPECT_TRUE(sub.job_id != 0U && json_view_id(resp) == sub.job_id);
    EXPECT_TRUE(next_ms < 450ULL);
    free(resp);

    /* Invalid query on /dist/jobs/<id> -> 400 */
    char bad_get[96];
    (void)snprintf(bad_get, sizeof(bad_get), "/dist/jobs/%llu?foo=bar",
                   (unsigned long long)sub.job_id);
    resp = NULL;
    EXPECT_STATUS(call_http(&c, "GET", bad_get, NULL, &resp), 400);
    free(resp);

    /* 2. Long-poll /dist/jobs/<id>?wait_ms=500 wakes promptly on completion */
    lp_trigger_arg_t fin;
    memset(&fin, 0, sizeof(fin));
    EXPECT_TRUE(make_client(&f, "test-token-0123456789", &fin.client));
    fin.job         = sub.job;
    fin.job_id      = sub.job_id;
    fin.do_complete = true;
    fin.mu          = lp_mu;
    fin.cv          = lp_cv;
    fci_thread_t *th2 = fci_thread_create(lp_trigger_thread, &fin);
    EXPECT_TRUE(th2 != NULL);
    lp_wait_started(&fin);

    char lp_get[96];
    (void)snprintf(lp_get, sizeof(lp_get), "/dist/jobs/%llu?wait_ms=500",
                   (unsigned long long)sub.job_id);
    uint64_t t1 = fci_now_ns();
    resp = NULL;
    int st_get = call_http(&c, "GET", lp_get, NULL, &resp);
    uint64_t get_ms = (fci_now_ns() - t1) / 1000000ULL;
    if (th2 != NULL) fci_thread_join(th2);
    EXPECT_STATUS(fin.status, 200);
    EXPECT_STATUS(st_get, 200);
    EXPECT_TRUE(json_has(resp, "\"state\":\"done\""));
    EXPECT_TRUE(get_ms < 450ULL);
    free(resp);

    fci_cond_destroy(lp_cv);
    fci_mutex_destroy(lp_mu);
    stop_service(&f);
}

int main(void) {
    test_parse_head();

    svc_fixture_t f;
    EXPECT_TRUE(start_service(&f, 150U, 25U));
    if (f.thread != NULL) {
        test_health_and_auth(&f);
        test_job_flow(&f);
        test_failure_and_expiry(&f);
        test_worker_loss(&f);
        stop_service(&f);
    }

    EXPECT_TRUE(start_service(&f, 30000U, 50U));
    if (f.thread != NULL) {
        test_concurrent_clients(&f);
        stop_service(&f);
    }

    test_phase3_stats_metrics_quotas_and_persistence();
    test_audit_regressions_128_http();
    test_dist_long_poll_and_query_validation();

    if (g_failures != 0) {
        fprintf(stderr, "dist http tests: %d failure(s)\n", g_failures);
        return 1;
    }
    printf("dist http tests: all passed\n");
    return 0;
}
