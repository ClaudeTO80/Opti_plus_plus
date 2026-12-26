/**
 * @file test_external.cpp
 * @brief Tests for External.h: key/value parsing, and external-program evaluation (files, process, failures,
 *        concurrent samples). Needs /bin/sh and awk on the host.
 */
#include <atomic>
#include <stdexcept>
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

static void testCases()
{
    // Two identical cases: Sum, Mean and Max of the objectives must be 2x, 1x and 1x the single-case value;
    // constraints always use Max.
    const Evaluation single = makeExternalFunction(analyticSpec())({0.3, 0.6});
    auto twoCases = [](Aggregation how) {
        ExternalSimulatorSpec s = analyticSpec();
        s.caseTemplates = {"x0={{x0}}\nx1={{x1}}\n", "x0={{x0}}\nx1={{x1}}\n"};
        s.aggregation = how;
        return makeExternalFunction(s)({0.3, 0.6});
    };
    const Evaluation sum = twoCases(Aggregation::Sum), mean = twoCases(Aggregation::Mean), mx = twoCases(Aggregation::Max);
    CHECK(!sum.failed && !mean.failed && !mx.failed);
    for (std::size_t j = 0; j < 2 && !sum.failed; ++j) {
        CHECK(std::fabs(sum.objectives[j] - 2 * single.objectives[j]) < 1e-12);
        CHECK(std::fabs(mean.objectives[j] - single.objectives[j]) < 1e-12);
        CHECK(std::fabs(mx.objectives[j] - single.objectives[j]) < 1e-12);
    }
    CHECK(std::fabs(mx.constraints[0] - single.constraints[0]) < 1e-12);

    // Case 0 fails at once (exit 3); case 1 would sleep 30 s. The failure must stop case 1 well before that.
    ExternalSimulatorSpec bad = analyticSpec();
    bad.arguments = {"-c", "if grep -q fail=1 input.txt; then exit 3; fi; sleep 30; " + std::string(kAwk)};
    bad.caseTemplates = {"fail=1\nx0={{x0}}\nx1={{x1}}\n", "x0={{x0}}\nx1={{x1}}\n"};
    bad.retention = Retention::Never;
    std::string reason;
    bad.onFailure = [&](const std::string& why) { reason = why; };
    const auto t0 = std::chrono::steady_clock::now();
    const Evaluation e = makeExternalFunction(bad)({0.3, 0.6});
    const auto secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    CHECK(e.failed);
    CHECK(secs < 10.0);
    CHECK(reason.find("did not exit with status 0") != std::string::npos);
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

static void testCsvParsing()
{
    std::vector<double> v;
    std::string err;
    CHECK(parseCsvText("a, b\n\n 1.5 ,-2\n", {"b", "a"}, v, err));   // blank lines and spaces ignored
    CHECK(v.size() == 2 && v[0] == -2.0 && v[1] == 1.5);
    CHECK(!parseCsvText("a,b\n", {"a"}, v, err));                     // header only
    CHECK(!parseCsvText("a,b\n1,2\n3,4\n", {"a"}, v, err));           // two data lines
    CHECK(!parseCsvText("a,b\n1\n", {"a"}, v, err));                  // field count differs
    CHECK(!parseCsvText("a,a\n1,2\n", {"a"}, v, err));                // duplicate column
    CHECK(!parseCsvText("a,b\n1,2\n", {"c"}, v, err));                // missing column
    CHECK(!parseCsvText("a,b\n\"1\",2\n", {"a"}, v, err));            // quoting not supported
    CHECK(!parseCsvText("a,b\nnan,2\n", {"a"}, v, err));              // non-finite
    CHECK(!parseCsvText("a,b\n1.0x,2\n", {"a"}, v, err));             // trailing garbage
}

static void testJsonParsing()
{
    std::vector<double> v;
    std::string err;
    CHECK(parseJsonText("{\"f1\": 1.5, \"f2\": -2, \"g1\": 0}", {"f1", "g1"}, v, err));
    CHECK(v.size() == 2 && v[0] == 1.5 && v[1] == 0.0);
    CHECK(!parseJsonText("{\"f1\": 1.5", {"f1"}, v, err));             // invalid JSON
    CHECK(!parseJsonText("[1, 2]", {"f1"}, v, err));                   // not an object
    CHECK(!parseJsonText("{\"f1\": 1}", {"f2"}, v, err));              // missing member
    CHECK(!parseJsonText("{\"f1\": \"1\"}", {"f1"}, v, err));          // not a number
    CHECK(!parseJsonText("{\"f1\": 1e400}", {"f1"}, v, err));          // rejected: parser error or non-finite value
}

static void testOutputFormats()
{
    // Same problem as analyticSpec(), with the output written as CSV or JSON by awk.
    ExternalSimulatorSpec csv = analyticSpec();
    csv.outputFormat = OutputFormat::Csv;
    csv.arguments = {"-c",
        "awk -F= '{v[$1]=$2} END{printf \"f1,f2,g1\\n%.17g,%.17g,%.17g\\n\", "
        "v[\"x0\"]^2+v[\"x1\"]^2, (v[\"x0\"]-2)^2+(v[\"x1\"]-2)^2, v[\"x0\"]+v[\"x1\"]-1}' input.txt > output.txt"};
    const auto ec = makeExternalFunction(csv)({0.5, 0.25});
    CHECK(!ec.failed);
    if (ec.objectives.size() == 2) {
        CHECK(std::fabs(ec.objectives[0] - 0.3125) < 1e-12);
        CHECK(std::fabs(ec.objectives[1] - 5.3125) < 1e-12);
    }
    if (ec.constraints.size() == 1) CHECK(std::fabs(ec.constraints[0] + 0.25) < 1e-12);

    ExternalSimulatorSpec json = analyticSpec();
    json.outputFormat = OutputFormat::Json;
    json.arguments = {"-c",
        "awk -F= '{v[$1]=$2} END{printf \"{\\\"f1\\\": %.17g, \\\"f2\\\": %.17g, \\\"g1\\\": %.17g}\\n\", "
        "v[\"x0\"]^2+v[\"x1\"]^2, (v[\"x0\"]-2)^2+(v[\"x1\"]-2)^2, v[\"x0\"]+v[\"x1\"]-1}' input.txt > output.txt"};
    const auto ej = makeExternalFunction(json)({0.5, 0.25});
    CHECK(!ej.failed);
    if (ej.objectives.size() == 2) {
        CHECK(std::fabs(ej.objectives[0] - 0.3125) < 1e-12);
        CHECK(std::fabs(ej.objectives[1] - 5.3125) < 1e-12);
    }
    if (ej.constraints.size() == 1) CHECK(std::fabs(ej.constraints[0] + 0.25) < 1e-12);

    // A CSV file read as key/value is a failed sample: the formats are not interchangeable.
    ExternalSimulatorSpec wrong = csv;
    wrong.outputFormat = OutputFormat::KeyValue;
    CHECK(makeExternalFunction(wrong)({0.5, 0.25}).failed);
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

    // 2. Same write error with retention = Never: the directory is removed before returning.
    {
        ExternalSimulatorSpec s = analyticSpec();
        s.inputName = "missing/input.txt";
        s.retention = Retention::Never;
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

/// Number of sample directories ("optipp-sample-*") left in @p tmp.
static int sampleDirsIn(const fs::path& tmp)
{
    int n = 0;
    for (const auto& e : fs::directory_iterator(tmp))
        if (e.path().filename().string().rfind("optipp-sample-", 0) == 0) ++n;
    return n;
}

/// Copied files (118): a parameter file is copied from the host with its placeholders filled, and the program
/// reads that copy instead of the input.
static void testCopiedFiles()
{
    const fs::path dir = fs::temp_directory_path() / "optipp-test-copied-files";
    fs::create_directories(dir);
    const fs::path tmpl = dir / "params.template";
    { std::ofstream(tmpl, std::ios::binary) << "# parameters\nx0={{x0}}\nx1={{x1}}\n"; }

    // Same program as analyticSpec(), but it reads params.txt; the input file holds nothing it needs.
    std::string awkParams = kAwk;
    awkParams.replace(awkParams.find("input.txt"), 9, "params.txt");
    ExternalSimulatorSpec s = analyticSpec();
    s.arguments = {"-c", awkParams};
    s.inputTemplate = "unused=1\n";
    s.copiedFiles = {{tmpl, "params.txt"}};
    const Evaluation e = makeExternalFunction(s)({0.5, 0.25});
    CHECK(!e.failed);
    if (!e.failed && e.objectives.size() == 2) {
        CHECK(std::fabs(e.objectives[0] - 0.3125) < 1e-12);
        CHECK(std::fabs(e.objectives[1] - 5.3125) < 1e-12);
    }

    // The fingerprint follows the content of the source: an edited template is a different simulator.
    const std::string fp1 = simulatorFingerprint(s);
    { std::ofstream(tmpl, std::ios::binary) << "# parameters, edited\nx0={{x0}}\nx1={{x1}}\n"; }
    const std::string fp2 = simulatorFingerprint(s);
    CHECK(fp1 != fp2);

    // A missing source fails the sample with a read error, and nothing is thrown.
    ExternalSimulatorSpec missing = s;
    missing.copiedFiles = {{dir / "absent.template", "params.txt"}};
    missing.retention = Retention::Never;
    std::string reason;
    missing.onFailure = [&](const std::string& why) { reason = why; };
    const Evaluation m = makeExternalFunction(missing)({0.5, 0.25});
    CHECK(m.failed);
    CHECK(reason.find("cannot read") != std::string::npos);
    CHECK(simulatorFingerprint(missing) != fp2); // an unreadable source is recorded, not ignored

    // Targets that would leave the case directory are refused when the function is built.
    for (const char* bad : {"../escape.txt", "/abs/escape.txt", ""}) {
        ExternalSimulatorSpec b = s;
        b.copiedFiles = {{tmpl, bad}};
        bool threw = false;
        try { (void)makeExternalFunction(b); } catch (const std::invalid_argument&) { threw = true; }
        CHECK(threw);
    }
    fs::remove_all(dir);
}

/// Non-cooperative programs (130): a program that ignores SIGTERM and does not watch any stop token must still be
/// stopped, by the kill of its tree, when a sibling case fails and when its own timeout expires.
static void testNonCooperativeCases()
{
    const std::string ignoreTerm = "trap '' TERM INT; ";

    // Sibling failure: case 0 fails at once, case 1 ignores SIGTERM and would sleep 30 s.
    ExternalSimulatorSpec sib = analyticSpec();
    sib.arguments = {"-c", ignoreTerm + "if grep -q fail=1 input.txt; then exit 3; fi; sleep 30; " + std::string(kAwk)};
    sib.caseTemplates = {"fail=1\nx0={{x0}}\nx1={{x1}}\n", "x0={{x0}}\nx1={{x1}}\n"};
    sib.retention = Retention::Never;
    const auto t0 = std::chrono::steady_clock::now();
    const Evaluation a = makeExternalFunction(sib)({0.3, 0.6});
    const auto secsA = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    CHECK(a.failed);
    CHECK(secsA < 10.0);

    // Own timeout: one case, 0.5 s limit, the program ignores SIGTERM and would sleep 30 s.
    ExternalSimulatorSpec to = analyticSpec();
    to.arguments = {"-c", ignoreTerm + "sleep 30"};
    to.timeout = std::chrono::milliseconds(500);
    to.retention = Retention::Never;
    std::string reason;
    to.onFailure = [&](const std::string& why) { reason = why; };
    const auto t1 = std::chrono::steady_clock::now();
    const Evaluation b = makeExternalFunction(to)({0.3, 0.6});
    const auto secsB = std::chrono::duration<double>(std::chrono::steady_clock::now() - t1).count();
    CHECK(b.failed);
    CHECK(secsB < 10.0);
    CHECK(reason.find("timeout") != std::string::npos);
}

/// Retention (122): each row runs one sample in a private TMPDIR and checks whether its directory survived.
static void testRetention()
{
    struct Row {
        const char* name;
        ExternalSimulatorSpec spec;
        Retention retention;
        std::map<FailureKind, bool> keepForFailure;
        bool expectFailed;
        int expectKept;   ///< Sample directories left after the call.
    };
    auto exitFailure = [] { ExternalSimulatorSpec s = analyticSpec(); s.arguments = {"-c", "exit 3"}; return s; };
    auto timeoutFailure = [] { ExternalSimulatorSpec s = analyticSpec(); s.arguments = {"-c", "sleep 30"};
                               s.timeout = std::chrono::milliseconds(300); return s; };
    auto writeFailure = [] { ExternalSimulatorSpec s = analyticSpec(); s.inputName = "missing/input.txt"; return s; };
    auto parseFailure = [] { ExternalSimulatorSpec s = analyticSpec();
                             s.arguments = {"-c", "printf 'f1=nan\\nf2=1\\ng1=0\\n' > output.txt"}; return s; };

    const std::vector<Row> rows = {
        // The three modes, for a successful and for a failed sample.
        {"always/ok",        analyticSpec(), Retention::Always,    {}, false, 1},
        {"always/fail",      exitFailure(),  Retention::Always,    {}, true,  1},
        {"onfailure/ok",     analyticSpec(), Retention::OnFailure, {}, false, 0},
        {"onfailure/fail",   exitFailure(),  Retention::OnFailure, {}, true,  1},
        {"never/ok",         analyticSpec(), Retention::Never,     {}, false, 0},
        {"never/fail",       exitFailure(),  Retention::Never,     {}, true,  0},
        // Per failure kind: the override wins over the mode, for failed samples only.
        {"never+timeout/timeout", timeoutFailure(), Retention::Never, {{FailureKind::Timeout, true}}, true, 1},
        {"never+timeout/exit",    exitFailure(),    Retention::Never, {{FailureKind::Timeout, true}}, true, 0},
        {"never+write/write",     writeFailure(),   Retention::Never, {{FailureKind::WriteInput, true}}, true, 1},
        {"never+write/parse",     parseFailure(),   Retention::Never, {{FailureKind::WriteInput, true}}, true, 0},
        {"onfailure-exit-off/exit", exitFailure(), Retention::OnFailure, {{FailureKind::ExitStatus, false}}, true, 0},
        {"onfailure-exit-off/timeout", timeoutFailure(), Retention::OnFailure, {{FailureKind::ExitStatus, false}}, true, 1},
        {"always+exit-off/exit",  exitFailure(),  Retention::Always, {{FailureKind::ExitStatus, false}}, true, 0},
        {"always+exit-off/ok",    analyticSpec(), Retention::Always, {{FailureKind::ExitStatus, false}}, false, 1},
    };

    const fs::path base = fs::temp_directory_path() / "optipp-test-retention";
    fs::remove_all(base);
    for (const auto& row : rows) {
        const fs::path tmp = base / row.name;
        fs::create_directories(tmp);
        ExternalSimulatorSpec s = row.spec;
        s.retention = row.retention;
        s.keepForFailure = row.keepForFailure;
        std::vector<std::string> reasons;
        bool threw = true;
        const Evaluation e = evaluateWithTmpdir(tmp, s, reasons, threw);
        const int kept = sampleDirsIn(tmp);
        if (threw || e.failed != row.expectFailed || kept != row.expectKept) {
            ++failures;
            std::fprintf(stderr, "FAIL retention row %s: threw=%d failed=%d (want %d) kept=%d (want %d)\n",
                         row.name, threw, e.failed, row.expectFailed, kept, row.expectKept);
        }
    }
    fs::remove_all(base);
}

int main()
{
    testParsing();
    testCsvParsing();
    testJsonParsing();
    testEndToEnd();
    testOutputFormats();
    testConcurrentSamples();
    testFailureModes();
    testWriteFailures();
    testRetention();
    testCases();
    testCopiedFiles();
    testNonCooperativeCases();
    std::printf("%s: %d failed checks\n", failures ? "FAILED" : "OK", failures);
    return failures ? 1 : 0;
}
