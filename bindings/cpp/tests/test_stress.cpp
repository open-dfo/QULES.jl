// test_stress.cpp -- stress test of the QULES C++ binding, the counterpart of
// bindings/python/tests/test_stress.py and bindings/matlab/tests/test_stress.m.
//
// Every case runs with rotation on and off, three ways: optimize, optimize with
// verbose output, and a Session. The three must return the same x_best bit for
// bit, and every stop condition and warning must be reached. Then: many
// consecutive runs, interleaved sessions and abandoned sessions.
//
// Built by the CMake project in bindings/tests (see ../README.md).
// Run:   test_stress_cpp <bundle_dir>   (exit code: 0 passed, 1 failed, 2 usage)
#include <qules/qules.hpp>

#ifdef _WIN32
#include <shellapi.h>
#endif

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace {

using Vector = std::vector<double>;

int failures = 0;
int runs = 0;

// ---- Objectives ----------------------------------------------------------
// The same operations in the same order as in test_stress.py.

// x ** 2 as Python computes it: with pow(), which on Windows can differ from
// x * x in the last bit. volatile keeps the compiler from multiplying.
double sq(double v) {
    static volatile double two = 2.0;
    return std::pow(v, two);
}

double quadratic(const Vector& x) {
    double sum = 0.0;
    for (std::size_t i = 0; i < x.size(); ++i) sum += static_cast<double>(i + 1) * sq(x[i] - 1.0);
    return sum;
}

double rotated_ill(const Vector& x) {
    double sum = 0.0, differences = 0.0;
    for (double v : x) sum += v;
    for (std::size_t i = 0; i + 1 < x.size(); ++i) differences += sq(x[i] - x[i + 1]);
    return sq(sum - 1.0) + 1e4 * differences;
}

double rosenbrock(const Vector& x) {
    double sum = 0.0;
    for (std::size_t i = 0; i + 1 < x.size(); ++i) {
        sum += 100.0 * sq(x[i + 1] - sq(x[i])) + sq(1.0 - x[i]);
    }
    return sum;
}

double nonsmooth(const Vector& x) {
    double sum = 0.0;
    for (double v : x) sum += std::fabs(v - 0.3);
    return sum;
}

double camel(const Vector& x) {
    return 2 * sq(x[0]) - 1.05 * std::pow(x[0], 4) + std::pow(x[0], 6) / 6 + x[0] * x[1] +
           sq(x[1]);
}

double nan_region(const Vector& x) { return x[0] > 2.5 ? NAN : quadratic(x); }

double inf_region(const Vector& x) {
    double sum = 0.0;
    for (double v : x) sum += v;
    return sum < -1.0 ? INFINITY : quadratic(x);
}

double huge_scale(const Vector& x) { return 1e12 * quadratic(x); }

double flat(const Vector&) { return 1.0; }

double only_start_finite(const Vector& x) {
    for (double v : x) {
        if (v != 0.0) return NAN;
    }
    return 0.0;
}

// ---- Cases ---------------------------------------------------------------

struct Case {
    const char* name;
    double (*f)(const Vector&);
    Vector x0;
    std::size_t max_evals;
    double delta0 = qules::Options().delta0;
    double delta_min = qules::Options().delta_min;
};

// (2, -1, ..., -1)
Vector rotated_start(std::size_t n) {
    Vector x(n, -1.0);
    x[0] = 2.0;
    return x;
}

std::vector<Case> cases() {
    return {
        {"quadratic n=1", quadratic, Vector(1, 3.0), 150},
        {"quadratic n=2", quadratic, Vector(2, 3.0), 150},
        {"quadratic n=5", quadratic, Vector(5, 3.0), 150},
        {"quadratic n=10", quadratic, Vector(10, 3.0), 150},
        {"quadratic n=20", quadratic, Vector(20, 3.0), 120},
        {"rotated ill-conditioned n=2", rotated_ill, rotated_start(2), 150},
        {"rotated ill-conditioned n=5", rotated_ill, rotated_start(5), 150},
        {"rosenbrock n=3", rosenbrock, {-1.2, 1.0, 0.5}, 200},
        {"nonsmooth n=4", nonsmooth, {2.0, -1.0, 0.0, 1.0}, 150},
        {"three-hump camel", camel, {-1.0, 2.0}, 100},
        {"NaN region", nan_region, {3.0, 1.0}, 100},
        {"Inf region", inf_region, {-0.5, -0.4}, 100},
        {"huge values", huge_scale, {3.0, 1.0}, 100},
        {"tiny start radius", quadratic, {3.0, 1.0}, 100, 1e-6},
        {"large delta_min", quadratic, {3.0, 1.0}, 300, 1.0, 1e-2},
        {"budget 1", quadratic, {3.0, 1.0}, 1},
        {"budget 2", quadratic, {3.0, 1.0}, 2},
        {"flat values", flat, {0.5, 0.5}, 50},
        {"unrepresentable start", quadratic, {1e20}, 20},
        {"nonfinite geometry", only_start_finite, {0.0, 0.0}, 20},
    };
}

struct Message {
    const char* key;
    const char* text;
    int seen;
};

Message messages[] = {
    {"max_evals", "Evaluation budget reached", 0},
    {"delta_min", "Trust-region radius reached its minimum", 0},
    {"flat_line", "Active sample function values are flat", 0},
    {"geometry_stall", "Sample geometry could not be repaired", 0},
    {"nonfinite_geometry", "Geometry repair produced only nonfinite values", 0},
    {"inner_failure", "WARNING [iter=", 0},
};

// ---- Running -------------------------------------------------------------

void report(bool ok, const std::string& name) {
    std::printf("%s %s\n", ok ? "PASS" : "FAIL", name.c_str());
    if (!ok) ++failures;
}

bool same_bits(const Vector& a, const Vector& b) {
    return a.size() == b.size() && std::memcmp(a.data(), b.data(), a.size() * sizeof(double)) == 0;
}

bool same_run(const qules::Result& a, const qules::Result& b) {
    return a.evals == b.evals && std::memcmp(&a.f_best, &b.f_best, sizeof a.f_best) == 0 &&
           same_bits(a.x_best, b.x_best);
}

// The ask/tell counterpart of qules::optimize.
qules::Result run_session(const qules::Objective& f, const Vector& x0,
                          const qules::Options& options) {
    qules::Session session(x0, options);
    Vector x;
    while (session.ask(x)) session.tell(f(x));
    return session.best();
}

// Runs one case three ways and prints its PASS or FAIL line.
void run_case(const Case& c, bool rotation) {
    const std::string label =
        std::string(c.name) + " (rotation=" + (rotation ? "1" : "0") + ")";
    const auto start = std::chrono::steady_clock::now();
    try {
        qules::Options options;
        options.max_evals = c.max_evals;
        options.delta0 = c.delta0;
        options.delta_min = c.delta_min;
        options.rotation = rotation;

        std::string text;
        qules::Options loud_options = options;
        loud_options.verbose = true;
        loud_options.log = [&text](std::string_view line) { (text += line) += '\n'; };
        qules::Options session_options = options;
        session_options.verbose = true;
        session_options.log = [](std::string_view) {};

        const qules::Objective f = c.f;
        const qules::Result quiet = qules::optimize(f, c.x0, options);
        const qules::Result loud = qules::optimize(f, c.x0, loud_options);
        const qules::Result session = run_session(f, c.x0, session_options);
        runs += 3;

        std::string why;
        for (const qules::Result* r : {&quiet, &loud, &session}) {
            if (r->evals > c.max_evals) why = "more evaluations than the budget";
            if (c.f != only_start_finite && !std::isfinite(r->f_best)) why = "f_best is not finite";
        }
        if (why.empty() &&
            !(same_bits(loud.x_best, quiet.x_best) && same_bits(session.x_best, quiet.x_best))) {
            why = "verbose or session run differs from the quiet run";
        }
        // A line that starts with "Termination".
        if (why.empty() && ("\n" + text).find("\nTermination") == std::string::npos) {
            why = "no Termination line";
        }

        if (!why.empty()) {
            report(false, label + ": " + why);
            for (const qules::Result* r : {&quiet, &loud, &session}) {
                std::printf("     f_best=%.17g evals=%zu\n", r->f_best, r->evals);
            }
            return;
        }
        for (Message& m : messages) {
            if (text.find(m.text) != std::string::npos) ++m.seen;
        }
        const std::chrono::duration<double> elapsed = std::chrono::steady_clock::now() - start;
        std::printf("PASS %-45s f_best=%-12.4e evals=%-4zu %5.1fs\n", label.c_str(), quiet.f_best,
                    quiet.evals, elapsed.count());
    } catch (const std::exception& e) {
        report(false, label + ": " + e.what());
    }
}

// ---- Many runs and sessions ----------------------------------------------

bool test_consecutive_runs() {
    qules::Options options;
    options.max_evals = 30;
    const qules::Result first = qules::optimize(quadratic, {3.0, 1.0}, options);
    bool same = true;
    for (int run = 1; same && run < 200; ++run) {
        same = same_run(qules::optimize(quadratic, {3.0, 1.0}, options), first);
    }
    runs += 200;
    return same;
}

bool test_interleaved_sessions() {
    const std::vector<Vector> starts = {{3, 1},  {-2, 4}, {0.5, -3}, {5, 5}, {-1, -1},
                                        {2, -2}, {4, 0},  {-3, 2},   {1, 3}, {0, 0}};
    qules::Options options;
    options.max_evals = 60;

    std::vector<std::unique_ptr<qules::Session>> sessions;
    for (const Vector& x0 : starts) {
        sessions.push_back(std::make_unique<qules::Session>(x0, options));
    }
    std::vector<bool> active(sessions.size(), true);
    Vector x;
    for (std::size_t running = sessions.size(); running > 0;) {
        for (std::size_t k = 0; k < sessions.size(); ++k) {
            if (!active[k]) continue;
            if (sessions[k]->ask(x)) {
                sessions[k]->tell(rosenbrock(x));
            } else {
                active[k] = false;
                --running;
            }
        }
    }
    bool same = true;
    for (std::size_t k = 0; k < sessions.size(); ++k) {
        same = same_run(sessions[k]->best(), qules::optimize(rosenbrock, starts[k], options)) &&
               same;
    }
    runs += 2 * static_cast<int>(sessions.size());
    return same;
}

bool test_abandoned_sessions() {
    qules::Options options;
    options.max_evals = 50;
    Vector x;
    for (int k = 0; k < 100; ++k) {
        // Left half-way; the destructor frees it.
        qules::Session session({3.0, 1.0}, options);
        for (int step = 0; step < 25; ++step) {
            if (!session.ask(x)) return false;
            session.tell(quadratic(x));
        }
        if (session.finished()) return false;
    }
    options.max_evals = 40;
    const qules::Result r = qules::optimize(quadratic, {3.0, 1.0}, options);
    runs += 101;
    return std::isfinite(r.f_best) && r.evals == 40;
}

// Runs one check; an unexpected exception counts as a failure instead of aborting.
void run(const std::string& name, bool (*test)()) {
    try {
        report(test(), name);
    } catch (const std::exception& e) {
        report(false, name + " (" + e.what() + ")");
    }
}

}  // namespace

#ifdef _WIN32
int main() {
    // The wide command line keeps non-ASCII bundle directories intact.
    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv == nullptr || argc != 2) {
        std::fprintf(stderr, "usage: test_stress_cpp <bundle_dir>\n");
        return 2;
    }
    std::filesystem::path bundle(argv[1]);
    LocalFree(argv);
#else
int main(int argc, char** argv) {
    if (argc != 2) {
        std::fprintf(stderr, "usage: test_stress_cpp <bundle_dir>\n");
        return 2;
    }
    std::filesystem::path bundle(argv[1]);
#endif
    std::setvbuf(stdout, nullptr, _IONBF, 0);  // keep the output if a run crashes

    try {
        qules::Runtime runtime(bundle);

        for (const Case& c : cases()) {
            run_case(c, true);
            run_case(c, false);
        }

        std::printf("\nStop conditions and warnings reached:\n");
        for (const Message& m : messages) {
            std::printf("  %-20s %3d run(s)\n", m.key, m.seen);
            if (m.seen == 0) report(false, std::string("no case reached ") + m.key);
        }
        std::printf("\n");

        run("200 consecutive runs identical", test_consecutive_runs);
        run("10 interleaved sessions equal separate runs", test_interleaved_sessions);
        run("100 abandoned sessions freed: optimizer still works", test_abandoned_sessions);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "error: %s\n", e.what());
        return 1;
    }

    std::printf("\n%d native runs, %d failure(s)\n", runs, failures);
    return failures > 0 ? 1 : 0;
}
