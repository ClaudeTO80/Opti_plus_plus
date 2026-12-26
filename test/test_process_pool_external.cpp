// Tests of ProcessPoolExecutor with an external-program objective (External.h). The test binary is its own
// worker: the pool runs it with "--optipp-worker <job> <results>", and the worker rebuilds the same objective
// from makeSpec(), so no context beyond the job file is needed (TODO 124).
// Checks: batches equal the serial evaluation bit for bit, including failing and timed-out programs; a pool
// timeout kills the worker and the sample directories are not left in the temporary directory.
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

#include "DistributedExecution.h"
#include "External.h"
#include "ProcessPoolExecutor.h"
#include "Problem.h"

using namespace std;
using namespace AnalysisGenerator;
namespace fs = std::filesystem;

static int failures = 0;
#define CHECK(cond)                                                                  \
	do {                                                                             \
		if (!(cond)) {                                                               \
			++failures;                                                              \
			cerr << __FILE__ << ":" << __LINE__ << ": CHECK failed: " #cond << endl;  \
		}                                                                            \
	} while (0)

namespace
{
	// Program: x0 in (0.9, 0.95) exits with status 3; x1 < -0.9 sleeps for 30 s (a hang). Otherwise the
	// analytic objectives and one constraint are written as key = value.
	const char* kScript =
	    "awk -F= '{v[$1]=$2} END{"
	    " if (v[\"x0\"] > 0.9 && v[\"x0\"] < 0.95) exit 3;"
	    " if (v[\"x1\"] < -0.9) system(\"sleep 30\");"
	    " printf \"f1=%.17g\\nf2=%.17g\\ng1=%.17g\\n\", v[\"x0\"]^2+v[\"x1\"]^2, (v[\"x0\"]-2)^2+(v[\"x1\"]-2)^2, v[\"x0\"]+v[\"x1\"]-1"
	    "}' input.txt > output.txt";

	ExternalSimulatorSpec makeSpec(std::chrono::milliseconds programTimeout)
	{
		ExternalSimulatorSpec s;
		s.executable = "/bin/sh";
		s.arguments = {"-c", kScript};
		s.inputTemplate = "x0={{x0}}\nx1={{x1}}\n";
		s.objectiveKeys = {"f1", "f2"};
		s.constraintKeys = {"g1"};
		s.timeout = programTimeout;
		s.keepFailedDirectories = false; // failed samples must not leave directories behind
		return s;
	}

	Problem makeProblem(std::chrono::milliseconds programTimeout)
	{
		return Problem({ { 0.0, 1.0 }, { -1.0, 1.0 } }, { Sense::Minimize, Sense::Minimize }, 1,
		               makeExternalFunction(makeSpec(programTimeout)));
	}

	bool sameBits(double a, double b) { return memcmp(&a, &b, sizeof a) == 0; }

	bool sameEvaluation(const Evaluation& a, const Evaluation& b)
	{
		if (a.failed != b.failed || a.objectives.size() != b.objectives.size() || a.constraints.size() != b.constraints.size())
			return false;
		for (std::size_t k = 0; k < a.objectives.size(); ++k)
			if (!sameBits(a.objectives[k], b.objectives[k])) return false;
		for (std::size_t k = 0; k < a.constraints.size(); ++k)
			if (!sameBits(a.constraints[k], b.constraints[k])) return false;
		return true;
	}

	vector<vector<double>> grid(std::size_t n)
	{
		vector<vector<double>> xs;
		for (std::size_t i = 0; i < n; ++i) {
			const double x0 = static_cast<double>(i) / static_cast<double>(n - 1);
			const double x1 = -1.0 + 2.0 * static_cast<double>((i * 7) % 13) / 12.0;
			xs.push_back({ x0, x1 });
		}
		return xs;
	}

	vector<Evaluation> serial(const Problem& p, const vector<vector<double>>& xs)
	{
		vector<Evaluation> out;
		for (const auto& x : xs) out.push_back(evaluateOrFail(p, x));
		return out;
	}

	shared_ptr<ProcessPoolExecutor> makePool(const fs::path& self, const fs::path& scratch, std::size_t chunk,
	                                         std::chrono::milliseconds jobTimeout)
	{
		ProcessPoolExecutor::Options o;
		o.workerExecutable = self;
		o.workers = 3;
		o.chunkSize = chunk;
		o.timeout = jobTimeout;
		o.maxRetries = 1;
		o.scratchDirectory = scratch;
		return make_shared<ProcessPoolExecutor>(o);
	}

	std::size_t entriesIn(const fs::path& dir)
	{
		std::size_t n = 0;
		for (const auto& e : fs::directory_iterator(dir)) { (void)e; ++n; }
		return n;
	}
}

// Same objective, same points: the pool must give the serial result bit for bit, failed points included.
static void testBatchMatchesSerialWithFailures(const fs::path& self, const fs::path& scratch)
{
	const auto programTimeout = std::chrono::milliseconds(1000);
	const Problem p = makeProblem(programTimeout);
	const auto xs = grid(30);
	const auto ref = serial(p, xs);
	std::size_t failedRef = 0;
	for (const auto& e : ref) failedRef += e.failed ? 1 : 0;
	CHECK(failedRef > 0);                       // the faults must actually occur

	auto pool = makePool(self, scratch, 8, std::chrono::seconds(60));
	const auto got = pool->evaluate(p, xs);
	CHECK(got.size() == ref.size());
	for (std::size_t i = 0; i < got.size() && i < ref.size(); ++i)
		CHECK(sameEvaluation(got[i], ref[i]));
	CHECK(pool->stats().pointsFailed == 0);     // exit status and timeouts of the program are not worker crashes
	CHECK(entriesIn(scratch) == 0);             // no job files left behind
}

// A worker that does not finish its job within the pool timeout is killed. The hanging point is isolated and
// reported as failed; the other points still match the serial result; nothing is left in the scratch directory.
static void testPoolTimeoutIsolatesAndCleansUp(const fs::path& self, const fs::path& scratch)
{
	setenv("OPTIPP_TEST_PROGRAM_TIMEOUT_MS", "60000", 1);
	const Problem p = makeProblem(std::chrono::seconds(60)); // the program's own timeout is not the one that fires
	vector<vector<double>> xs = { { 0.2, 0.3 }, { 0.4, -0.95 }, { 0.6, 0.1 }, { 0.8, 0.5 } }; // x1 < -0.9 hangs
	vector<vector<double>> good = { xs[0], xs[2], xs[3] };
	const auto ref = serial(makeProblem(std::chrono::seconds(60)), good); // no hang among these points

	const auto t0 = std::chrono::steady_clock::now();
	auto pool = makePool(self, scratch, 4, std::chrono::milliseconds(3000));
	const auto got = pool->evaluate(p, xs);
	const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();

	CHECK(got.size() == 4);
	if (got.size() == 4) {
		CHECK(got[1].failed);
		CHECK(sameEvaluation(got[0], ref[0]));
		CHECK(sameEvaluation(got[2], ref[1]));
		CHECK(sameEvaluation(got[3], ref[2]));
	}
	CHECK(pool->stats().jobsFailed > 0);
	CHECK(secs < 60.0);                          // the 30 s sleep was cut by the pool
	CHECK(entriesIn(scratch) == 0);
	// Sample directories live in TMPDIR (not in the scratch directory) and must be removed, also those of a
	// worker that was killed in the middle of a sample.
	std::size_t residual = 0;
	for (const auto& e : fs::directory_iterator(fs::temp_directory_path()))
		if (e.path().filename().string().rfind("optipp-sample-", 0) == 0) ++residual;
	CHECK(residual == 0);
}

int main(int argc, char* argv[])
{
	// Every sample directory and job file goes to a private temporary directory, so the cleanup checks are exact.
	const fs::path tmp = fs::temp_directory_path() / ("optipp-pool-ext-" + std::to_string(std::rand()));
	fs::create_directories(tmp);
	setenv("TMPDIR", tmp.c_str(), 1);

	// The worker rebuilds the same objective from the same spec.
	// The program timeout is passed through the environment, which the worker inherits: the worker must build
	// the same objective as the coordinator. Default 1 s; the timeout test sets 60 s.
	const char* envT = std::getenv("OPTIPP_TEST_PROGRAM_TIMEOUT_MS");
	const Problem worker = makeProblem(std::chrono::milliseconds(envT ? std::atoi(envT) : 1000));
	if (int rc = runWorkerIfRequested(argc, argv, worker); rc >= 0)
		return rc;

	const fs::path self = fs::absolute(argv[0]);
	const fs::path scratch = tmp / "scratch";
	fs::create_directories(scratch);

	testBatchMatchesSerialWithFailures(self, scratch);
	testPoolTimeoutIsolatesAndCleansUp(self, scratch);

	std::error_code ec;
	fs::remove_all(tmp, ec);
	if (failures == 0) cout << "test_process_pool_external: all checks passed" << endl;
	else cout << "test_process_pool_external: " << failures << " check(s) failed" << endl;
	return failures == 0 ? 0 : 1;
}
