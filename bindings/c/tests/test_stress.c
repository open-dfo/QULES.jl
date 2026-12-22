/*
 * QULES C client library: stress test, the counterpart of
 * bindings/python/tests/test_stress.py and bindings/matlab/tests/test_stress.m.
 *
 * Every case runs with rotation on and off, three ways: optimize, optimize with
 * verbose output, and an ask/tell session. The three must return the same
 * x_best bit for bit, and every stop condition and warning must be reached.
 * Then: many consecutive runs, interleaved sessions and abandoned sessions.
 *
 * Built by the CMake project in bindings/tests (see ../README.md).
 * Run:
 *   test_stress_c <bundle_dir>
 *
 * Exit code: 0 all passed, 1 a check failed, 2 usage error.
 */
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#endif

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "qules_client.h"

#define MAX_N 20

static int failures = 0;
static int runs = 0;

static double seconds(void)
{
#ifdef _WIN32
    return 1e-3 * (double)GetTickCount64(); /* MinGW lacks timespec_get */
#else
    struct timespec now;
    timespec_get(&now, TIME_UTC);
    return (double)now.tv_sec + 1e-9 * (double)now.tv_nsec;
#endif
}

/* ---- Objectives ----------------------------------------------------------
 * The same operations in the same order as in test_stress.py. */

/* x ** 2 as Python computes it: with pow(), which on Windows can differ from
 * x * x in the last bit. volatile keeps the compiler from multiplying. */
static double sq(double v)
{
    static volatile double two = 2.0;
    return pow(v, two);
}

static double quadratic(size_t n, const double *x, void *user_data)
{
    double sum = 0.0;
    (void)user_data;
    for (size_t i = 0; i < n; i++) sum += (double)(i + 1) * sq(x[i] - 1.0);
    return sum;
}

static double rotated_ill(size_t n, const double *x, void *user_data)
{
    double sum = 0.0, differences = 0.0;
    (void)user_data;
    for (size_t i = 0; i < n; i++) sum += x[i];
    for (size_t i = 0; i + 1 < n; i++) differences += sq(x[i] - x[i + 1]);
    return sq(sum - 1.0) + 1e4 * differences;
}

static double rosenbrock(size_t n, const double *x, void *user_data)
{
    double sum = 0.0;
    (void)user_data;
    for (size_t i = 0; i + 1 < n; i++)
        sum += 100.0 * sq(x[i + 1] - sq(x[i])) + sq(1.0 - x[i]);
    return sum;
}

static double nonsmooth(size_t n, const double *x, void *user_data)
{
    double sum = 0.0;
    (void)user_data;
    for (size_t i = 0; i < n; i++) sum += fabs(x[i] - 0.3);
    return sum;
}

static double camel(size_t n, const double *x, void *user_data)
{
    (void)n;
    (void)user_data;
    return 2 * sq(x[0]) - 1.05 * pow(x[0], 4) + pow(x[0], 6) / 6 + x[0] * x[1] + sq(x[1]);
}

static double nan_region(size_t n, const double *x, void *user_data)
{
    return x[0] > 2.5 ? NAN : quadratic(n, x, user_data);
}

static double inf_region(size_t n, const double *x, void *user_data)
{
    double sum = 0.0;
    for (size_t i = 0; i < n; i++) sum += x[i];
    return sum < -1.0 ? INFINITY : quadratic(n, x, user_data);
}

static double huge_scale(size_t n, const double *x, void *user_data)
{
    return 1e12 * quadratic(n, x, user_data);
}

static double flat(size_t n, const double *x, void *user_data)
{
    (void)n;
    (void)x;
    (void)user_data;
    return 1.0;
}

static double only_start_finite(size_t n, const double *x, void *user_data)
{
    (void)user_data;
    for (size_t i = 0; i < n; i++) {
        if (x[i] != 0.0) return NAN;
    }
    return 0.0;
}

/* ---- Cases --------------------------------------------------------------- */

typedef struct {
    const char *name;
    qules_client_objective_fn f;
    size_t n;
    size_t given;     /* number of values in x0; the last one is repeated up to n */
    double x0[4];
    size_t max_evals;
    double delta0;    /* 0: the default */
    double delta_min; /* 0: the default */
} stress_case;

static const stress_case CASES[] = {
    {"quadratic n=1",  quadratic, 1,  1, {3.0}, 150, 0, 0},
    {"quadratic n=2",  quadratic, 2,  1, {3.0}, 150, 0, 0},
    {"quadratic n=5",  quadratic, 5,  1, {3.0}, 150, 0, 0},
    {"quadratic n=10", quadratic, 10, 1, {3.0}, 150, 0, 0},
    {"quadratic n=20", quadratic, 20, 1, {3.0}, 120, 0, 0},
    {"rotated ill-conditioned n=2", rotated_ill, 2, 2, {2.0, -1.0}, 150, 0, 0},
    {"rotated ill-conditioned n=5", rotated_ill, 5, 2, {2.0, -1.0}, 150, 0, 0},
    {"rosenbrock n=3", rosenbrock, 3, 3, {-1.2, 1.0, 0.5}, 200, 0, 0},
    {"nonsmooth n=4",  nonsmooth,  4, 4, {2.0, -1.0, 0.0, 1.0}, 150, 0, 0},
    {"three-hump camel",      camel,      2, 2, {-1.0, 2.0}, 100, 0, 0},
    {"NaN region",            nan_region, 2, 2, {3.0, 1.0}, 100, 0, 0},
    {"Inf region",            inf_region, 2, 2, {-0.5, -0.4}, 100, 0, 0},
    {"huge values",           huge_scale, 2, 2, {3.0, 1.0}, 100, 0, 0},
    {"tiny start radius",     quadratic,  2, 2, {3.0, 1.0}, 100, 1e-6, 0},
    {"large delta_min",       quadratic,  2, 2, {3.0, 1.0}, 300, 0, 1e-2},
    {"budget 1",              quadratic,  2, 2, {3.0, 1.0}, 1, 0, 0},
    {"budget 2",              quadratic,  2, 2, {3.0, 1.0}, 2, 0, 0},
    {"flat values",           flat,       2, 1, {0.5}, 50, 0, 0},
    {"unrepresentable start", quadratic,  1, 1, {1e20}, 20, 0, 0},
    {"nonfinite geometry", only_start_finite, 2, 1, {0.0}, 20, 0, 0},
};

static const struct {
    const char *key, *text;
} MESSAGES[] = {
    {"max_evals", "Evaluation budget reached"},
    {"delta_min", "Trust-region radius reached its minimum"},
    {"flat_line", "Active sample function values are flat"},
    {"geometry_stall", "Sample geometry could not be repaired"},
    {"nonfinite_geometry", "Geometry repair produced only nonfinite values"},
    {"inner_failure", "WARNING [iter="},
};
#define N_CASES (sizeof CASES / sizeof CASES[0])
#define N_MESSAGES (sizeof MESSAGES / sizeof MESSAGES[0])

static int seen[N_MESSAGES];

/* ---- Log capture --------------------------------------------------------- */

/* The callback receives chunks of text; all of them are kept. */
typedef struct {
    char *text;
    size_t len, capacity;
    int lost; /* out of memory: the text is incomplete */
} log_text;

static void collect(const char *chunk, void *user_data)
{
    log_text *log = user_data;
    size_t n = strlen(chunk);
    if (log->len + n + 1 > log->capacity) {
        size_t capacity = 2 * (log->len + n + 1);
        char *grown = realloc(log->text, capacity);
        if (grown == NULL) {
            log->lost = 1;
            return;
        }
        log->text = grown;
        log->capacity = capacity;
    }
    memcpy(log->text + log->len, chunk, n + 1);
    log->len += n;
}

static void discard(const char *chunk, void *user_data)
{
    (void)chunk;
    (void)user_data;
}

static int has_termination_line(const char *text)
{
    for (const char *p = text; (p = strstr(p, "Termination")) != NULL; p++) {
        if (p == text || p[-1] == '\n') return 1;
    }
    return 0;
}

/* ---- Running ------------------------------------------------------------- */

/* The ask/tell counterpart of qules_client_optimize. Returns the status of the
 * first failing step, else 0. */
static int run_session(qules_client_objective_fn f, size_t n, const double *x0,
                       const qules_client_options *opts, qules_client_result *out)
{
    int rc = 0;
    qules_client_session_t *s = qules_client_session_create(n, x0, opts, &rc);
    if (s == NULL) return rc;

    double x[MAX_N];
    while ((rc = qules_client_session_ask(s, x)) == 1) {
        rc = qules_client_session_tell(s, f(n, x, NULL));
        if (rc != 0) break;
    }
    if (rc == 0) rc = qules_client_session_best(s, out);
    qules_client_session_free(s);
    return rc;
}

static int same_run(size_t n, const qules_client_result *a, const qules_client_result *b)
{
    return a->evals == b->evals && memcmp(&a->f_best, &b->f_best, sizeof a->f_best) == 0 &&
           memcmp(a->x_best, b->x_best, n * sizeof *a->x_best) == 0;
}

/* Runs one case three ways and prints its PASS or FAIL line. */
static void run_case(const stress_case *c, int rotation)
{
    char label[64];
    snprintf(label, sizeof label, "%s (rotation=%d)", c->name, rotation);
    double start = seconds();

    double x0[MAX_N];
    for (size_t i = 0; i < c->n; i++) x0[i] = c->x0[i < c->given ? i : c->given - 1];

    qules_client_options o = qules_client_default_options();
    o.max_evals = c->max_evals;
    o.rotation = rotation;
    if (c->delta0 != 0.0) o.delta0 = c->delta0;
    if (c->delta_min != 0.0) o.delta_min = c->delta_min;

    log_text log = {NULL, 0, 0, 0};
    qules_client_options loud_options = o;
    loud_options.verbose = 1;
    loud_options.log = collect;
    loud_options.log_user_data = &log;
    qules_client_options session_options = o;
    session_options.verbose = 1;
    session_options.log = discard;

    static const char *const WAYS[3] = {"optimize", "verbose optimize", "session"};
    double x_best[3][MAX_N] = {{0.0}};
    qules_client_result r[3] = {
        {x_best[0], 0.0, 0, 0.0}, {x_best[1], 0.0, 0, 0.0}, {x_best[2], 0.0, 0, 0.0}};
    int status[3];
    status[0] = qules_client_optimize(c->f, NULL, c->n, x0, &o, &r[0]);
    status[1] = qules_client_optimize(c->f, NULL, c->n, x0, &loud_options, &r[1]);
    status[2] = run_session(c->f, c->n, x0, &session_options, &r[2]);
    runs += 3;

    const char *why = NULL;
    for (int way = 0; way < 3; way++) {
        if (status[way] != 0)
            why = qules_client_strerror(status[way]);
        else if (r[way].evals > c->max_evals)
            why = "more evaluations than the budget";
        else if (c->f != only_start_finite && !isfinite(r[way].f_best))
            why = "f_best is not finite";
    }
    for (int way = 1; why == NULL && way < 3; way++) {
        if (memcmp(x_best[way], x_best[0], c->n * sizeof(double)) != 0)
            why = "verbose or session run differs from the quiet run";
    }
    if (why == NULL && log.lost) why = "out of memory while collecting the log";
    if (why == NULL && (log.text == NULL || !has_termination_line(log.text)))
        why = "no Termination line";

    if (why == NULL) {
        for (size_t m = 0; m < N_MESSAGES; m++) {
            if (strstr(log.text, MESSAGES[m].text) != NULL) seen[m]++;
        }
        printf("PASS %-45s f_best=%-12.4e evals=%-4zu %5.1fs\n", label, r[0].f_best,
               r[0].evals, seconds() - start);
    } else {
        failures++;
        printf("FAIL %s: %s\n", label, why);
        for (int way = 0; way < 3; way++) {
            printf("     %-16s status=%d f_best=%.17g evals=%zu\n", WAYS[way], status[way],
                   r[way].f_best, r[way].evals);
        }
    }
    free(log.text);
}

static void report(int ok, const char *name)
{
    printf("%s %s\n", ok ? "PASS" : "FAIL", name);
    if (!ok) failures++;
}

/* ---- Many runs and sessions ---------------------------------------------- */

static void test_consecutive_runs(void)
{
    const double x0[2] = {3.0, 1.0};
    double first_x[2], x[2];
    qules_client_result first = {first_x, 0.0, 0, 0.0}, r = {x, 0.0, 0, 0.0};
    qules_client_options o = qules_client_default_options();
    o.max_evals = 30;

    int ok = qules_client_optimize(quadratic, NULL, 2, x0, &o, &first) == 0;
    for (int run = 1; ok && run < 200; run++) {
        ok = qules_client_optimize(quadratic, NULL, 2, x0, &o, &r) == 0 &&
             same_run(2, &r, &first);
    }
    runs += 200;
    report(ok, "200 consecutive runs identical");
}

static void test_interleaved_sessions(void)
{
    static const double STARTS[][2] = {{3, 1},  {-2, 4}, {0.5, -3}, {5, 5}, {-1, -1},
                                       {2, -2}, {4, 0},  {-3, 2},   {1, 3}, {0, 0}};
    enum { COUNT = sizeof STARTS / sizeof STARTS[0] };
    qules_client_session_t *sessions[COUNT];
    int active[COUNT];
    qules_client_options o = qules_client_default_options();
    o.max_evals = 60;

    int ok = 1, running = 0;
    for (int k = 0; k < COUNT; k++) {
        sessions[k] = qules_client_session_create(2, STARTS[k], &o, NULL);
        active[k] = sessions[k] != NULL;
        running += active[k];
        ok = ok && active[k];
    }
    while (running > 0) {
        for (int k = 0; k < COUNT; k++) {
            if (!active[k]) continue;
            double x[2];
            int rc = qules_client_session_ask(sessions[k], x);
            if (rc == 1) {
                rc = qules_client_session_tell(sessions[k], rosenbrock(2, x, NULL));
                if (rc == 0) continue;
            }
            ok = ok && rc == 0;
            active[k] = 0;
            running--;
        }
    }
    for (int k = 0; k < COUNT; k++) {
        double alone_x[2], x[2];
        qules_client_result alone = {alone_x, 0.0, 0, 0.0}, best = {x, 0.0, 0, 0.0};
        ok = ok && qules_client_optimize(rosenbrock, NULL, 2, STARTS[k], &o, &alone) == 0 &&
             qules_client_session_best(sessions[k], &best) == 0 && same_run(2, &best, &alone);
        qules_client_session_free(sessions[k]);
    }
    runs += 2 * COUNT;
    report(ok, "10 interleaved sessions equal separate runs");
}

static void test_abandoned_sessions(void)
{
    const double x0[2] = {3.0, 1.0};
    qules_client_options o = qules_client_default_options();
    o.max_evals = 50;

    int ok = 1;
    for (int k = 0; ok && k < 100; k++) {
        qules_client_session_t *s = qules_client_session_create(2, x0, &o, NULL);
        ok = s != NULL;
        for (int step = 0; ok && step < 25; step++) {
            double x[2];
            ok = qules_client_session_ask(s, x) == 1 &&
                 qules_client_session_tell(s, quadratic(2, x, NULL)) == 0;
        }
        ok = ok && qules_client_session_is_finished(s) == 0;
        qules_client_session_free(s);
    }
    double x[2];
    qules_client_result r = {x, 0.0, 0, 0.0};
    o.max_evals = 40;
    ok = ok && qules_client_optimize(quadratic, NULL, 2, x0, &o, &r) == 0 &&
         isfinite(r.f_best) && r.evals == 40;
    runs += 101;
    report(ok, "100 abandoned sessions freed: optimizer still works");
}

/* ---- Setup -------------------------------------------------------------- */

/* Bundle directory as a malloc'd UTF-8 string; NULL unless there is exactly one
 * argument. Windows reads the Unicode command line instead of argv. */
static char *bundle_dir_from_command_line(int argc, char **argv)
{
#ifdef _WIN32
    (void)argc;
    (void)argv;
    int wargc = 0;
    wchar_t **wargv = CommandLineToArgvW(GetCommandLineW(), &wargc);
    if (wargv == NULL) return NULL;
    char *utf8 = NULL;
    if (wargc == 2) {
        int len = WideCharToMultiByte(CP_UTF8, 0, wargv[1], -1, NULL, 0, NULL, NULL);
        if (len > 0 && (utf8 = malloc((size_t)len)) != NULL)
            WideCharToMultiByte(CP_UTF8, 0, wargv[1], -1, utf8, len, NULL, NULL);
    }
    LocalFree(wargv);
    return utf8;
#else
    if (argc != 2) return NULL;
    char *copy = malloc(strlen(argv[1]) + 1);
    if (copy != NULL) strcpy(copy, argv[1]);
    return copy;
#endif
}

int main(int argc, char **argv)
{
    char *bundle_dir = bundle_dir_from_command_line(argc, argv);
    if (bundle_dir == NULL) {
        fputs("usage: test_stress_c <bundle_dir>\n", stderr);
        return 2;
    }
    setvbuf(stdout, NULL, _IONBF, 0); /* keep the output if a run crashes */

    int rc = qules_client_init(bundle_dir);
    free(bundle_dir);
    if (rc != QULES_CLIENT_OK) {
        printf("FAIL init: %s (system error %lu)\n", qules_client_strerror(rc),
               qules_client_system_error());
        return 1;
    }
    int major = 0, minor = 0, patch = 0;
    qules_client_version(&major, &minor, &patch);
    printf("QULES version %d.%d.%d\n", major, minor, patch);

    for (size_t k = 0; k < N_CASES; k++) {
        run_case(&CASES[k], 1);
        run_case(&CASES[k], 0);
    }

    printf("\nStop conditions and warnings reached:\n");
    for (size_t m = 0; m < N_MESSAGES; m++) {
        printf("  %-20s %3d run(s)\n", MESSAGES[m].key, seen[m]);
        if (seen[m] == 0) {
            failures++;
            printf("FAIL no case reached %s\n", MESSAGES[m].key);
        }
    }
    printf("\n");

    test_consecutive_runs();
    test_interleaved_sessions();
    test_abandoned_sessions();
    qules_client_shutdown();

    printf("\n%d native runs, %d failure(s)\n", runs, failures);
    return failures > 0 ? 1 : 0;
}
