/**
 * @file test_external.cpp
 * @brief Tests for External.h: key/value parsing, and external-program evaluation (files, process, failures,
 *        concurrent samples). Needs /bin/sh and awk on the host.
 */
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <unistd.h>

#include "External.h"

using namespace AnalysisGenerator;
namespace fs = std::filesystem;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { ++failures; std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

static const char* kAwk =
    "awk -F= '{v[$1]=$2} END{printf \"f1=%.17g\\nf2=%.17g\\ng1=%.17g\\n\", "
    "v[\"x0\"]^2+v[\"x1\"]^2, (v[\"x0\"]-2)^2+(v[\"x1\"]-2)^2, v[\"x0\"]+v[\"x1\"]-1}' input.txt > output.txt";

static ExternalSimulatorSpec analyticSpec()
{
    ExternalSimulatorSpec s;
    s.executable = "/bin/sh";
    s.arguments = {"-c", kAwk};
    s.inputTemplate = "x0={{x0}}\nx1={{x1}}\n";
    s.objectiveKeys = {"f1", "f2"};
    s.constraintKeys = {"g1"};
    s.timeout = std::chrono::seconds(20);
    return s;
}

static void testParsing()
{
    std::vector<double> v;
    std::string err;
    CHECK(parseKeyValueText("# comment\n a = 1.5 \n\nb=-2\n", {"a", "b"}, v, err));
    CHECK(v.size() == 2 && v[0] == 1.5 && v[1] == -2.0);
    CHECK(!parseKeyValueText("a=1\n", {"a", "b"}, v, err));          // missing key
    CHECK(!parseKeyValueText("a=1\na=2\n", {"a"}, v, err));           // duplicate key
    CHECK(!parseKeyValueText("a=nan\n", {"a"}, v, err));              // non-finite
    CHECK(!parseKeyValueText("a=1.0x\n", {"a"}, v, err));             // trailing garbage
    CHECK(!parseKeyValueText("a 1\n", {"a"}, v, err));                // no '='
}

static void testEndToEnd()
{
    auto f = makeExternalFunction(analyticSpec());
    const auto e = f({0.5, 0.25});
    CHECK(!e.failed);
    CHECK(e.objectives.size() == 2 && e.constraints.size() == 1);
    if (e.objectives.size() == 2) {
        CHECK(std::fabs(e.objectives[0] - 0.3125) < 1e-12);
        CHECK(std::fabs(e.objectives[1] - 5.3125) < 1e-12);
    }
    if (e.constraints.size() == 1) CHECK(std::fabs(e.constraints[0] + 0.25) < 1e-12);
}

static void testConcurrentSamples()
{
    auto f = makeExternalFunction(analyticSpec());
    std::atomic<int> bad{0};
    std::vector<std::thread> pool;
    for (int t = 0; t < 4; ++t)
        pool.emplace_back([&, t] {
            for (int i = 0; i < 10; ++i) {
                const double a = 0.1 * t, b = 0.05 * i;
                const auto e = f({a, b});
                const double want = a * a + b * b;
                if (e.failed || std::fabs(e.objectives[0] - want) > 1e-12) ++bad;
            }
        });
    for (auto& th : pool) th.join();
    CHECK(bad.load() == 0);
}

static void testFailureModes()
{
    std::vector<std::string> reasons;
    std::mutex mu;
    auto hook = [&](const std::string& r) { std::lock_guard lk(mu); reasons.push_back(r); };

    ExternalSimulatorSpec exitSpec = analyticSpec();
    exitSpec.arguments = {"-c", "exit 3"};
    exitSpec.onFailure = hook;
    auto e1 = makeExternalFunction(exitSpec)({0.1, 0.1});
    CHECK(e1.failed);

    ExternalSimulatorSpec slow = analyticSpec();
    slow.arguments = {"-c", "sleep 30"};
    slow.timeout = std::chrono::milliseconds(300);
    slow.onFailure = hook;
    auto e2 = makeExternalFunction(slow)({0.1, 0.1});
    CHECK(e2.failed);

    ExternalSimulatorSpec noOut = analyticSpec();
    noOut.arguments = {"-c", "true"};
    noOut.onFailure = hook;
    CHECK(makeExternalFunction(noOut)({0.1, 0.1}).failed);

    ExternalSimulatorSpec nan = analyticSpec();
    nan.arguments = {"-c", "printf 'f1=nan\\nf2=1\\ng1=0\\n' > output.txt"};
    nan.onFailure = hook;
    CHECK(makeExternalFunction(nan)({0.1, 0.1}).failed);

    // Each failing run reports once, with the sample directory before the first ':', and keeps that directory.
    std::lock_guard lk(mu);
    CHECK(reasons.size() == 4);   // exit, timeout, missing output, nan
    for (const auto& r : reasons) {
        const std::string dir = r.substr(0, r.find(':'));
        CHECK(fs::is_directory(dir));
        fs::remove_all(dir);
    }
}

/// Runs one sample with TMPDIR set to @p tmp, restoring the previous value afterwards.
/// @p threw is set if the evaluation let an exception escape.
static Evaluation evaluateWithTmpdir(const fs::path& tmp, ExternalSimulatorSpec spec,
                                     std::vector<std::string>& reasons, bool& threw)
{
    const char* old = std::getenv("TMPDIR");
    const std::string saved = old ? old : "";
    setenv("TMPDIR", tmp.string().c_str(), 1);
    spec.onFailure = [&reasons](const std::string& r) { reasons.push_back(r); };
    Evaluation e;
    threw = false;
    try {
        e = makeExternalFunction(spec)({0.1, 0.1});
    } catch (...) {
        threw = true;
    }
    if (old) setenv("TMPDIR", saved.c_str(), 1);
    else unsetenv("TMPDIR");
    return e;
}

/// Write errors give a failed sample, never an exception, and the program does not run after them.
static void testWriteFailures()
{
    // 1. Input file cannot be created: its parent folder does not exist. This fails whoever runs the test.
    {
        ExternalSimulatorSpec s = analyticSpec();
        s.inputName = "missing/input.txt";
        s.arguments = {"-c", "touch ran.txt"};
        std::vector<std::string> reasons;
        bool threw = true;
        const auto e = evaluateWithTmpdir(fs::temp_directory_path(), s, reasons, threw);
        CHECK(!threw);
        CHECK(e.failed);
        CHECK(e.objectives.size() == 2 && std::isnan(e.objectives[0]));
        CHECK(e.constraints.size() == 1 && std::isnan(e.constraints[0]));
        CHECK(reasons.size() == 1 && reasons[0].find("cannot write missing/input.txt") != std::string::npos);
        if (reasons.size() == 1) {
            // Kept by default: the directory exists, and neither the program nor its logs ran in it.
            const std::string dir = reasons[0].substr(0, reasons[0].find(':'));
            CHECK(fs::is_directory(dir));
            CHECK(!fs::exists(fs::path(dir) / "ran.txt"));
            CHECK(!fs::exists(fs::path(dir) / "stdout.log"));
            fs::remove_all(dir);
        }
    }

    // 2. Same write error with keepFailedDirectories = false: the directory is removed before returning.
    {
        ExternalSimulatorSpec s = analyticSpec();
        s.inputName = "missing/input.txt";
        s.keepFailedDirectories = false;
        std::vector<std::string> reasons;
        bool threw = true;
        const auto e = evaluateWithTmpdir(fs::temp_directory_path(), s, reasons, threw);
        CHECK(!threw && e.failed);
        CHECK(reasons.size() == 1);
        if (reasons.size() == 1) CHECK(!fs::exists(reasons[0].substr(0, reasons[0].find(':'))));
    }

    // 3. The sample directory itself cannot be created: TMPDIR is a regular file, not a folder.
    {
        const fs::path blocker = fs::temp_directory_path() / "optipp-test-tmpdir-is-a-file";
        { std::ofstream(blocker) << "not a folder\n"; }
        std::vector<std::string> reasons;
        bool threw = true;
        const auto e = evaluateWithTmpdir(blocker, analyticSpec(), reasons, threw);
        fs::remove(blocker);
        CHECK(!threw);
        CHECK(e.failed);
        CHECK(reasons.size() == 1 && reasons[0].rfind("cannot create sample directory", 0) == 0);
    }

    // 4. A read-only folder as TMPDIR. Root ignores permissions, so this case runs only for other users.
    if (getuid() != 0) {
        const fs::path ro = fs::temp_directory_path() / "optipp-test-readonly-tmpdir";
        fs::create_directory(ro);
        fs::permissions(ro, fs::perms::owner_read | fs::perms::owner_exec);
        std::vector<std::string> reasons;
        bool threw = true;
        const auto e = evaluateWithTmpdir(ro, analyticSpec(), reasons, threw);
        fs::permissions(ro, fs::perms::owner_all);
        fs::remove(ro);
        CHECK(!threw);
        CHECK(e.failed);
        CHECK(reasons.size() == 1 && reasons[0].rfind("cannot create sample directory", 0) == 0);
    } else {
        std::printf("SKIP read-only TMPDIR: running as root, permissions do not block writes\n");
    }
}

int main()
{
    testParsing();
    testEndToEnd();
    testConcurrentSamples();
    testFailureModes();
    testWriteFailures();
    std::printf("%s: %d failed checks\n", failures ? "FAILED" : "OK", failures);
    return failures ? 1 : 0;
}
