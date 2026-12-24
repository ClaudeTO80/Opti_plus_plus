// Tests of the distributed exchange format (Wire) and of the worker entry point runWorkerIfRequested().
// Plain executable: returns 0 when every check passes. Needs no child process.
#include <bit>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>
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

static bool sameBits(double a, double b)
{
	return std::bit_cast<std::uint64_t>(a) == std::bit_cast<std::uint64_t>(b);
}

static Problem makeProblem(double infBound)
{
	return Problem({ { -infBound, infBound }, { 0.0, 1.0 } },
	               { Sense::Minimize, Sense::Maximize }, 1,
	               [](const vector<double>& x) {
		               Evaluation e;
		               if (x[0] > 0.5)
			               throw runtime_error("outside the feasible zone");
		               e.objectives = { x[0] * x[1], x[0] + x[1] };
		               e.constraints = { x[1] - 0.25 };
		               return e;
	               });
}

static void testJobRoundTripIsBitExact()
{
	Problem p = makeProblem(numeric_limits<double>::infinity());
	vector<vector<double>> xs = {
		{ -0.0, 1e-308 },
		{ 0.1 + 0.2, 3.141592653589793 },
		{ 5e-324, 1.0 / 3.0 },
	};
	auto back = Wire::decodeJob(Wire::encodeJob(p, xs), p);
	CHECK(back.size() == xs.size());
	for (std::size_t i = 0; i < xs.size() && i < back.size(); ++i)
		for (std::size_t k = 0; k < xs[i].size(); ++k)
			CHECK(sameBits(back[i][k], xs[i][k]));
}

static void testResultsRoundTripWithNonFiniteValues()
{
	Problem p = makeProblem(1.0);
	vector<Evaluation> evals(2);
	evals[0].objectives = { numeric_limits<double>::infinity(), -numeric_limits<double>::infinity() };
	evals[0].constraints = { 1.0 };
	evals[0].failed = true;
	evals[1].objectives = { -0.0, 2.0 / 7.0 };
	evals[1].constraints = { -1e-300 };
	auto back = Wire::decodeResults(Wire::encodeResults(evals), p, 2);
	CHECK(back.size() == 2);
	CHECK(back[0].failed);
	CHECK(sameBits(back[0].objectives[0], evals[0].objectives[0]));
	CHECK(sameBits(back[0].objectives[1], evals[0].objectives[1]));
	CHECK(!back[1].failed);
	CHECK(sameBits(back[1].objectives[0], -0.0));
	CHECK(sameBits(back[1].objectives[1], 2.0 / 7.0));
	CHECK(sameBits(back[1].constraints[0], -1e-300));

	vector<Evaluation> nan(1);
	nan[0].objectives = { numeric_limits<double>::quiet_NaN(), 0.0 };
	nan[0].constraints = { 0.0 };
	auto backNan = Wire::decodeResults(Wire::encodeResults(nan), p, 1);
	CHECK(std::isnan(backNan[0].objectives[0]));
}

static void testDecodeRejectsDifferentProblem()
{
	Problem p = makeProblem(1.0);
	string job = Wire::encodeJob(p, { { 0.1, 0.2 } });

	bool threw = false;
	try
	{
		Problem other({ { 0.0, 2.0 }, { 0.0, 1.0 } }, { Sense::Minimize, Sense::Maximize }, 1,
		              [](const vector<double>&) { return Evaluation{}; });
		Wire::decodeJob(job, other);
	}
	catch (const runtime_error&)
	{
		threw = true;
	}
	CHECK(threw);

	threw = false;
	try
	{
		Problem other({ { -1.0, 1.0 }, { 0.0, 1.0 } }, { Sense::Maximize, Sense::Maximize }, 1,
		              [](const vector<double>&) { return Evaluation{}; });
		Wire::decodeJob(job, other);
	}
	catch (const runtime_error&)
	{
		threw = true;
	}
	CHECK(threw);
}

static void testMalformedTextIsRejected()
{
	Problem p = makeProblem(1.0);
	const vector<string> bad = { "", "{", "[1,2", "{\"format\":\"optipp-job\"}", "{\"format\":\"x\",\"version\":1}",
	                             "{\"format\":\"optipp-results\",\"version\":1,\"count\":1,\"results\":[]} trailing" };
	for (const auto& text : bad)
	{
		bool threw = false;
		try
		{
			Wire::decodeJob(text, p);
			Wire::decodeResults(text, p, 1);
		}
		catch (const runtime_error&)
		{
			threw = true;
		}
		CHECK(threw);
	}
}

static void testWorkerEntryPoint()
{
	namespace fs = std::filesystem;
	Problem p = makeProblem(1.0);

	char prog[] = "prog";
	char flag[] = "--some-other-flag";
	char* notWorker[] = { prog, flag };
	CHECK(runWorkerIfRequested(2, notWorker, p) == -1);

	fs::path dir = fs::temp_directory_path() / "optipp-wire-test";
	fs::create_directories(dir);
	fs::path job = dir / "job.json";
	fs::path result = dir / "result.json";
	{
		ofstream out(job);
		out << Wire::encodeJob(p, { { 0.1, 0.5 }, { 0.9, 0.5 }, { 0.2, 0.1 } });
	}
	string workerFlag = Wire::kWorkerFlag;
	char flagBuf[64];
	char jobBuf[1024];
	char resBuf[1024];
	workerFlag.copy(flagBuf, workerFlag.size());
	flagBuf[workerFlag.size()] = '\0';
	job.string().copy(jobBuf, job.string().size());
	jobBuf[job.string().size()] = '\0';
	result.string().copy(resBuf, result.string().size());
	resBuf[result.string().size()] = '\0';
	char* worker[] = { prog, flagBuf, jobBuf, resBuf };
	CHECK(runWorkerIfRequested(4, worker, p) == 0);

	ifstream in(result);
	string text((istreambuf_iterator<char>(in)), istreambuf_iterator<char>());
	auto evals = Wire::decodeResults(text, p, 3);
	CHECK(!evals[0].failed);
	CHECK(sameBits(evals[0].objectives[0], 0.1 * 0.5));
	CHECK(evals[1].failed);  // 0.9 > 0.5 throws inside the worker: a failed point, not a worker error
	CHECK(evals[1].objectives[0] == numeric_limits<double>::infinity());
	CHECK(evals[1].constraints[0] == 1.0);
	CHECK(!evals[2].failed);

	char* missing[] = { prog, flagBuf, (char*)"/nonexistent/job.json", resBuf };
	CHECK(runWorkerIfRequested(4, missing, p) == 3);

	fs::remove_all(dir);
}

int main()
{
	testJobRoundTripIsBitExact();
	testResultsRoundTripWithNonFiniteValues();
	testDecodeRejectsDifferentProblem();
	testMalformedTextIsRejected();
	testWorkerEntryPoint();

	if (failures == 0)
		cout << "test_distributed_wire: all checks passed" << endl;
	else
		cout << "test_distributed_wire: " << failures << " check(s) failed" << endl;
	return failures == 0 ? 0 : 1;
}
