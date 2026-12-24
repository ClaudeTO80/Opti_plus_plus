// Tests of ProcessPoolExecutor: the test binary is its own worker. The pool starts this program with
// "--optipp-worker <job> <results>", and runWorkerIfRequested() takes over before the tests run.
// Faults (abort, exception, hang) are enabled in the worker through the environment variable
// OPTIPP_TEST_FAULTS, which the child inherits; the serial reference never runs a faulty point.
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>
#include "Algorithm.h"
#include "Explorer.h"
#include "Optimizer.h"
#include "ProcessPoolExecutor.h"
#include "DistributedExecution.h"

using namespace std;
using namespace AnalysisGenerator;

static int failures = 0;
#define CHECK(cond)                                                                 \
	do {                                                                            \
		if (!(cond)) {                                                              \
			++failures;                                                             \
			cerr << __FILE__ << ":" << __LINE__ << ": CHECK failed: " #cond << endl; \
		}                                                                           \
	} while (0)

namespace
{
	enum class Fault { None, Crash, Throw, Hang };

	// x0 in (0.9, 0.95) throws, x0 > 0.99 aborts the process, x0 in (0.5, 0.52) hangs.
	Fault faultOf(double x0)
	{
		if (x0 > 0.99)
			return Fault::Crash;
		if (x0 > 0.9 && x0 < 0.95)
			return Fault::Throw;
		if (x0 > 0.5 && x0 < 0.52)
			return Fault::Hang;
		return Fault::None;
	}

	Fault faultyOf(double x0) { return faultOf(x0); }

	Problem makeProblem(bool faults)
	{
		return Problem({ { 0.0, 1.0 }, { -1.0, 1.0 } }, { Sense::Minimize, Sense::Maximize }, 1,
		               [faults](const vector<double>& x) {
			               if (faults)
			               {
				               switch (faultOf(x[0]))
				               {
				               case Fault::Crash: std::abort();
				               case Fault::Throw: throw runtime_error("evaluation failed");
				               case Fault::Hang: std::this_thread::sleep_for(chrono::seconds(60)); break;
				               case Fault::None: break;
				               }
			               }
			               Evaluation e;
			               e.objectives = { x[0], x[1] * x[1] + x[0] };
			               e.constraints = { x[0] + x[1] - 1.5 };
			               return e;
		               });
	}

	bool faultsRequestedByEnvironment()
	{
		const char* v = std::getenv("OPTIPP_TEST_FAULTS");
		return v != nullptr;
	}

	void setFaultsEnvironment(bool on)
	{
#ifdef _WIN32
		_putenv_s("OPTIPP_TEST_FAULTS", on ? "1" : "");
#else
		if (on)
			setenv("OPTIPP_TEST_FAULTS", "1", 1);
		else
			unsetenv("OPTIPP_TEST_FAULTS");
#endif
	}

	vector<vector<double>> grid(std::size_t n)
	{
		vector<vector<double>> xs;
		for (std::size_t i = 0; i < n; ++i)
		{
			double x0 = static_cast<double>(i) / static_cast<double>(n - 1);
			double x1 = -1.0 + 2.0 * static_cast<double>((i * 7) % 13) / 12.0;
			xs.push_back({ x0, x1 });
		}
		return xs;
	}

	bool sameBits(double a, double b)
	{
		return memcmp(&a, &b, sizeof a) == 0;
	}

	bool sameEvaluation(const Evaluation& a, const Evaluation& b)
	{
		if (a.failed != b.failed || a.objectives.size() != b.objectives.size() || a.constraints.size() != b.constraints.size())
			return false;
		for (std::size_t k = 0; k < a.objectives.size(); ++k)
			if (!sameBits(a.objectives[k], b.objectives[k]))
				return false;
		for (std::size_t k = 0; k < a.constraints.size(); ++k)
			if (!sameBits(a.constraints[k], b.constraints[k]))
				return false;
		return true;
	}

	shared_ptr<ProcessPoolExecutor> makePool(const std::filesystem::path& self, std::size_t chunk, int retries,
	                                         std::chrono::milliseconds timeout)
	{
		ProcessPoolExecutor::Options o;
		o.workerExecutable = self;
		o.workers = 3;
		o.chunkSize = chunk;
		o.timeout = timeout;
		o.maxRetries = retries;
		return make_shared<ProcessPoolExecutor>(o);
	}

	// Serial reference: the in-process evaluation, which is what Algorithm does without an executor.
	vector<Evaluation> serial(const Problem& p, const vector<vector<double>>& xs)
	{
		vector<Evaluation> out;
		for (const auto& x : xs)
			out.push_back(evaluateOrFail(p, x));
		return out;
	}

	void testCleanBatchMatchesSerialBitForBit(const std::filesystem::path& self)
	{
		setFaultsEnvironment(false);
		Problem p = makeProblem(false);
		auto xs = grid(300);
		auto pool = makePool(self, 17, 1, chrono::seconds(20));
		auto got = pool->evaluate(p, xs);
		auto ref = serial(p, xs);
		CHECK(got.size() == ref.size());
		std::size_t same = 0;
		for (std::size_t i = 0; i < got.size() && i < ref.size(); ++i)
			if (sameEvaluation(got[i], ref[i]))
				++same;
		CHECK(same == xs.size());
		CHECK(pool->stats().jobsFailed == 0);
		CHECK(pool->stats().pointsFailed == 0);
		CHECK(pool->stats().jobsRun == (xs.size() + 16) / 17);
	}

	void testAlgorithmThroughPoolMatchesSerial(const std::filesystem::path& self)
	{
		setFaultsEnvironment(false);
		Problem p = makeProblem(false);

		Nsga2 serialAlg;
		serialAlg.setSeed(3);
		serialAlg.options.populationSize = 16;
		serialAlg.options.generations = 4;
		Result a = serialAlg.run(p);

		Nsga2 poolAlg;
		poolAlg.setSeed(3);
		poolAlg.options = serialAlg.options;
		poolAlg.setExecutor(makePool(self, 5, 1, chrono::seconds(20)));
		Result b = poolAlg.run(p);

		CHECK(a.x.size() == b.x.size());
		CHECK(a.pareto == b.pareto);
		bool same = a.x.size() == b.x.size() && a.f.size() == b.f.size();
		for (std::size_t i = 0; same && i < a.x.size(); ++i)
			for (std::size_t k = 0; k < a.x[i].size(); ++k)
				same = same && sameBits(a.x[i][k], b.x[i][k]);
		for (std::size_t i = 0; same && i < a.f.size(); ++i)
			for (std::size_t k = 0; k < a.f[i].size(); ++k)
				same = same && sameBits(a.f[i][k], b.f[i][k]);
		CHECK(same);
	}

	void testFaultsAreIsolatedAndReported(const std::filesystem::path& self)
	{
		setFaultsEnvironment(true);
		Problem p = makeProblem(true);
		auto xs = grid(300);
		auto pool = makePool(self, 17, 1, chrono::milliseconds(1000));
		auto got = pool->evaluate(p, xs);
		setFaultsEnvironment(false);

		std::size_t faultyExpected = 0;
		std::size_t faultyReported = 0;
		std::size_t healthyBad = 0;
		Problem clean = makeProblem(false);
		for (std::size_t i = 0; i < xs.size(); ++i)
		{
			Fault f = faultOf(xs[i][0]);
			if (f != Fault::None)
			{
				++faultyExpected;
				if (got[i].failed && got[i].objectives[0] == numeric_limits<double>::infinity())
					++faultyReported;
			}
			else if (!sameEvaluation(got[i], evaluateOrFail(clean, xs[i])))
			{
				++healthyBad;
			}
		}
		CHECK(faultyExpected > 0);
		CHECK(faultyReported == faultyExpected);
		CHECK(healthyBad == 0);
		// Only crashes and hangs cost the pool a point: a throwing point is reported by the worker itself.
		std::size_t lost = 0;
		for (const auto& x : xs)
			if (faultyOf(x[0]) == Fault::Crash || faultyOf(x[0]) == Fault::Hang)
				++lost;
		CHECK(lost > 0);
		CHECK(pool->stats().pointsFailed == lost);
		CHECK(pool->stats().jobsFailed > 0);
	}

	void testMissingWorkerIsAnError(const std::filesystem::path& self)
	{
		bool threw = false;
		try
		{
			makePool(self.parent_path() / "no-such-worker-program", 8, 0, chrono::seconds(1));
		}
		catch (const runtime_error&)
		{
			threw = true;
		}
		CHECK(threw);
	}
}

int main(int argc, char* argv[])
{
	Problem worker = makeProblem(faultsRequestedByEnvironment());
	if (int rc = runWorkerIfRequested(argc, argv, worker); rc >= 0)
		return rc;

	std::filesystem::path self = std::filesystem::absolute(argv[0]);
	testCleanBatchMatchesSerialBitForBit(self);
	testAlgorithmThroughPoolMatchesSerial(self);
	testFaultsAreIsolatedAndReported(self);
	testMissingWorkerIsAnError(self);

	if (failures == 0)
		cout << "test_process_pool: all checks passed" << endl;
	else
		cout << "test_process_pool: " << failures << " check(s) failed" << endl;
	return failures == 0 ? 0 : 1;
}
