// test_qules.cpp -- contract test for the QULES C++ binding.
//
// Built by the CMake project in bindings/tests (see ../README.md).
// Run:   test_qules <bundle_dir> <stub_bundle_dir>   (exit code = number of failed checks)
// The stub bundle holds a library without the QULES exports.
#include <qules/qules.hpp>

#ifdef _WIN32
#include <shellapi.h>
#endif

#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

namespace {

int failures = 0;

void report(bool ok, const std::string& name) {
    std::printf("%s %s\n", ok ? "PASS" : "FAIL", name.c_str());
    if (!ok) ++failures;
}

// Runs one check; an unexpected exception counts as a failure instead of aborting.
template <class Test>
void run(const std::string& name, Test test) {
    try {
        report(test(), name);
    } catch (const std::exception& e) {
        report(false, name + " (" + e.what() + ")");
    }
}

double quadratic(const std::vector<double>& x) {
    return (x[0] - 1.0) * (x[0] - 1.0) + 10.0 * (x[1] + 2.0) * (x[1] + 2.0);
}

double rosenbrock(const std::vector<double>& x) {
    double sum = 0.0;
    for (std::size_t i = 0; i + 1 < x.size(); ++i) {
        double a = x[i + 1] - x[i] * x[i];
        double b = 1.0 - x[i];
        sum += 100.0 * a * a + b * b;
    }
    return sum;
}

bool same_bits(double a, double b) { return std::memcmp(&a, &b, sizeof a) == 0; }

bool same_bits(const std::vector<double>& a, const std::vector<double>& b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (!same_bits(a[i], b[i])) return false;
    }
    return true;
}

struct ObjectiveFailure : std::runtime_error {
    using std::runtime_error::runtime_error;
};

bool test_quadratic(bool rotation) {
    qules::Options options;
    options.max_evals = 40;
    options.rotation = rotation;
    qules::Result r = qules::optimize(quadratic, {3.0, 1.0}, options);
    return r.evals == 40 && r.f_best < 1e-12 && std::fabs(r.x_best[0] - 1.0) < 1e-5 &&
           std::fabs(r.x_best[1] + 2.0) < 1e-5;
}

bool test_rosenbrock() {
    qules::Options options;
    options.max_evals = 80;
    qules::Result r = qules::optimize(rosenbrock, {-1.2, 1.0, 0.5}, options);
    return r.evals == 80 && std::isfinite(r.f_best);
}

bool test_verbose_log() {
    std::vector<std::string> lines;
    qules::Options options;
    options.max_evals = 40;
    options.verbose = true;
    options.log = [&lines](std::string_view line) { lines.emplace_back(line); };
    qules::optimize(quadratic, {3.0, 1.0}, options);
    for (const std::string& line : lines) {
        if (line.find("Termination") != std::string::npos) return true;
    }
    return false;
}

bool test_objective_exception() {
    int calls = 0;
    auto failing = [&calls](const std::vector<double>& x) {
        if (++calls == 3) throw ObjectiveFailure("boom");
        return quadratic(x);
    };
    qules::Options options;
    options.max_evals = 40;
    try {
        qules::optimize(failing, {3.0, 1.0}, options);
    } catch (const ObjectiveFailure& e) {
        // f must not be called again once it has thrown.
        return std::strcmp(e.what(), "boom") == 0 && calls == 3;
    }
    return false;
}

bool test_session_matches_optimize() {
    qules::Options options;
    options.max_evals = 40;
    qules::Result direct = qules::optimize(quadratic, {3.0, 1.0}, options);

    qules::Session session({3.0, 1.0}, options);
    std::vector<double> x;
    while (session.ask(x)) session.tell(quadratic(x));
    bool finished = session.finished();
    qules::Result driven = session.best();
    session.close();

    return finished && same_bits(direct.x_best, driven.x_best) &&
           same_bits(direct.f_best, driven.f_best) && direct.evals == driven.evals &&
           same_bits(direct.delta, driven.delta);
}

bool test_second_runtime_rejected(const std::filesystem::path& bundle) {
    try {
        qules::Runtime again(bundle);
    } catch (const std::logic_error&) {
        return true;
    }
    return false;
}

#ifndef _WIN32
bool test_second_runtime_rejected_string(const std::filesystem::path& bundle) {
    try {
        qules::Runtime again(bundle.string());
    } catch (const std::logic_error&) {
        return true;
    }
    return false;
}
#else
std::string wide_to_narrow(const std::wstring& wide, UINT code_page) {
    int needed = WideCharToMultiByte(code_page, 0, wide.c_str(), -1, nullptr, 0, nullptr, nullptr);
    std::string narrow(static_cast<std::size_t>(needed > 0 ? needed - 1 : 0), '\0');
    if (needed > 0) {
        WideCharToMultiByte(code_page, 0, wide.c_str(), -1, narrow.data(), needed, nullptr,
                            nullptr);
    }
    return narrow;
}

// The narrow-string overload must decode the real bundle path (given as UTF-8
// or in the ANSI code page, as narrow argv delivers it) back to the wide
// original, and then hit the same single-Runtime guard.
bool test_second_runtime_rejected_narrow(const std::filesystem::path& bundle, UINT code_page) {
    std::string narrow = wide_to_narrow(bundle.wstring(), code_page);
    if (qules::detail::narrow_to_wide(narrow) != bundle.wstring()) return false;
    try {
        qules::Runtime again(narrow);
    } catch (const std::logic_error&) {
        return true;
    }
    return false;
}
#endif

// True if `call` throws an Exception (or a class derived from it).
template <class Exception, class Call>
bool throws(Call call) {
    try {
        call();
    } catch (const Exception&) {
        return true;
    }
    return false;
}

bool test_use_before_runtime() {
    qules::Options options;
    std::vector<std::string> lines;
    qules::Options verbose;
    verbose.verbose = true;
    verbose.log = [&lines](std::string_view line) { lines.emplace_back(line); };
    return throws<std::logic_error>([&] { qules::optimize(quadratic, {3.0, 1.0}, options); }) &&
           throws<std::logic_error>([&] { qules::Session session({3.0, 1.0}, options); }) &&
           throws<std::logic_error>([&] { qules::Session session({3.0, 1.0}, verbose); });
}

bool test_missing_bundle() {
    return throws<std::runtime_error>(
        [] { qules::Runtime runtime(std::filesystem::path("no-such-qules-bundle")); });
}

bool test_null_bundle_string() {
    return throws<std::invalid_argument>(
        [] { qules::Runtime runtime(static_cast<const char*>(nullptr)); });
}

bool is_loaded(std::filesystem::path library) {
    library.make_preferred();
#ifdef _WIN32
    return GetModuleHandleW(library.c_str()) != nullptr;
#else
    void* handle = dlopen(library.c_str(), RTLD_LAZY | RTLD_NOLOAD);
    if (handle != nullptr) dlclose(handle);
    return handle != nullptr;
#endif
}

// A Runtime that fails on a missing export must not leave the library loaded.
bool test_missing_export(const std::filesystem::path& stub) {
#if defined(_WIN32)
    const std::filesystem::path library = stub / "bin" / "qules.dll";
#elif defined(__APPLE__)
    const std::filesystem::path library = stub / "lib" / "libqules.dylib";
#else
    const std::filesystem::path library = stub / "lib" / "libqules.so";
#endif
    if (!std::filesystem::is_regular_file(library)) return false;
    try {
        qules::Runtime runtime(stub);
    } catch (const std::runtime_error& e) {
        return std::strstr(e.what(), "does not export") != nullptr && !is_loaded(library);
    }
    return false;
}

#ifndef _WIN32
// A library symlink that cannot be created (here: its folder does not exist)
// must be reported, not ignored.
bool test_symlink_error(const std::filesystem::path& stub) {
    const std::filesystem::path bundle = stub / "broken-links";
    std::filesystem::create_directories(bundle);
    std::ofstream(bundle / "symlinks.txt") << "no-such-folder/link\ttarget\n";
    try {
        qules::Runtime runtime(bundle);
    } catch (const std::runtime_error& e) {
        return std::strstr(e.what(), "cannot create") != nullptr;
    }
    return false;
}
#endif

// close() must hand the log back, so that later verbose output does not reach
// the closed session's callback.
bool test_close_releases_log() {
    std::size_t received = 0;
    qules::Options options;
    options.max_evals = 40;
    options.verbose = true;
    options.log = [&received](std::string_view) { ++received; };
    qules::Session session({3.0, 1.0}, options);
    std::vector<double> x;
    // The table starts only after the initial samples, so take a few steps.
    for (int step = 0; step < 12 && session.ask(x); ++step) session.tell(quadratic(x));
    session.close();
    const std::size_t after_close = received;

    qules::Options to_stdout;
    to_stdout.max_evals = 10;
    to_stdout.verbose = true;
    qules::optimize(quadratic, {3.0, 1.0}, to_stdout);
    return after_close > 0 && received == after_close;
}

// The Runtime is gone and Julia is shut down: every call must throw instead of
// entering Julia, and `open` (a session that outlived it) must too.
bool test_use_after_runtime(qules::Session& open, const std::filesystem::path& bundle) {
    std::vector<double> x;
    return throws<std::logic_error>([] { qules::optimize(quadratic, {3.0, 1.0}); }) &&
           throws<std::logic_error>([] { qules::Session session({3.0, 1.0}); }) &&
           throws<std::logic_error>([&] { open.ask(x); }) &&
           throws<std::logic_error>([&] { open.tell(1.0); }) &&
           throws<std::logic_error>([&] { open.finished(); }) &&
           throws<std::logic_error>([&] { open.best(); }) &&
           throws<std::logic_error>([&] { open.close(); }) &&
           throws<std::logic_error>([&] { qules::Runtime again(bundle); });
}

}  // namespace

#ifdef _WIN32
int main() {
    // The wide command line keeps non-ASCII bundle directories intact.
    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv == nullptr || argc != 3) {
        std::fprintf(stderr, "usage: test_qules <bundle_dir> <stub_bundle_dir>\n");
        return 2;
    }
    std::filesystem::path bundle(argv[1]);
    std::filesystem::path stub(argv[2]);
    LocalFree(argv);
#else
int main(int argc, char** argv) {
    if (argc != 3) {
        std::fprintf(stderr, "usage: test_qules <bundle_dir> <stub_bundle_dir>\n");
        return 2;
    }
    std::filesystem::path bundle(argv[1]);
    std::filesystem::path stub(argv[2]);
#endif
    std::setvbuf(stdout, nullptr, _IONBF, 0);  // keep the output if a check crashes

    run("use before Runtime throws", test_use_before_runtime);
    run("missing bundle is rejected", test_missing_bundle);
    run("null bundle string is rejected", test_null_bundle_string);
    run("library without the exports is rejected and closed",
        [&stub] { return test_missing_export(stub); });
#ifndef _WIN32
    run("symlink error is reported", [&stub] { return test_symlink_error(stub); });
#endif

    // A verbose session that outlives the Runtime.
    std::unique_ptr<qules::Session> survivor;
    try {
        qules::Runtime runtime(bundle);

        run("quadratic rotation=true", [] { return test_quadratic(true); });
        run("quadratic rotation=false", [] { return test_quadratic(false); });
        run("rosenbrock 3-D", test_rosenbrock);
        run("verbose log contains Termination", test_verbose_log);
        run("objective exception propagates", test_objective_exception);
        run("session matches optimize bit-for-bit", test_session_matches_optimize);
        run("second Runtime is rejected", [&bundle] { return test_second_runtime_rejected(bundle); });
#ifndef _WIN32
        run("second Runtime (string) is rejected",
            [&bundle] { return test_second_runtime_rejected_string(bundle); });
#else
        run("second Runtime (UTF-8 string) is rejected",
            [&bundle] { return test_second_runtime_rejected_narrow(bundle, CP_UTF8); });
        run("second Runtime (ANSI string) is rejected",
            [&bundle] { return test_second_runtime_rejected_narrow(bundle, CP_ACP); });
#endif
        run("close() releases the log", test_close_releases_log);
        qules::Options verbose;
        verbose.verbose = true;
        verbose.log = [](std::string_view) {};
        survivor = std::make_unique<qules::Session>(std::vector<double>{3.0, 1.0}, verbose);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "error: %s\n", e.what());
        return 1;
    }

    run("use after Runtime throws",
        [&] { return test_use_after_runtime(*survivor, bundle); });
    survivor.reset();  // destroying it must not enter Julia either
    report(true, "session destroyed after the Runtime");

    std::printf("%d failure(s)\n", failures);
    return failures;
}
