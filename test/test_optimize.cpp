// Tests of optimize(): same result as run(), executor installation, and validation before evaluation.
// Plain executable: returns 0 when every check passes.
#include <cstddef>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <utility>
#include <vector>
#include "Explorer.h"
#include "Optimize.h"
#include "Optimizer.h"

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

// Executor that evaluates in order and counts the batches it receives.
class CountingExecutor : public BatchExecutor
{
public:
	size_t batches = 0;
	vector<Evaluation> evaluate(const Problem& problem, const vector<vector<double>>& xs) override
	{
		++batches;
		vector<Evaluation> out;
		for (const auto& x : xs)
			out.push_back(evaluateOrFail(problem, x));
		return out;
	}
};

static Problem sphere(size_t n, size_t* calls)
{
	auto f = [n, calls](const vector<double>& x) {
		if (calls)
			++*calls;
		double s = 0.0, t = 0.0;
		for (size_t i = 0; i < n; ++i) {
			s += x[i] * x[i];
			t += (x[i] - 1.0) * (x[i] - 1.0);
		}
		Evaluation e;
		e.objectives = { s, t };
		return e;
	};
	return Problem(vector<pair<double, double>>(n, { -2.0, 2.0 }), { Sense::Minimize, Sense::Minimize }, 0, f);
}

static void testSameAsRun()
{
	Problem p = sphere(3, nullptr);
	Nsga2 a;
	a.options.populationSize = 20;
	a.options.generations = 10;
	a.setSeed(7);
	Nsga2 b = a;

	Result viaRun = a.run(p);
	Result viaOptimize = optimize(p, b);

	CHECK(viaRun.f == viaOptimize.f);
	CHECK(viaRun.x == viaOptimize.x);
	CHECK(viaRun.pareto == viaOptimize.pareto);
}

static void testExecutorInstalled()
{
	Problem p = sphere(2, nullptr);
	Explorer e(Explorer::Method::LatinHypercube, 12);
	auto exec = make_shared<CountingExecutor>();

	Result r = optimize(p, e, exec);

	CHECK(exec->batches > 0);
	CHECK(e.executor() == exec);
	CHECK(r.f.size() == 12);

	// Without an executor the installed one is kept.
	optimize(p, e);
	CHECK(exec->batches > 1);
	CHECK(e.executor() == exec);
}

static void testInvalidParametersEvaluateNothing()
{
	size_t calls = 0;
	Problem p = sphere(2, &calls);
	Nsga2 alg;
	alg.options.populationSize = 1;  // invalid: at least 2

	bool thrown = false;
	try {
		optimize(p, alg);
	} catch (const invalid_argument&) {
		thrown = true;
	}
	CHECK(thrown);
	CHECK(calls == 0);
}

int main()
{
	testSameAsRun();
	testExecutorInstalled();
	testInvalidParametersEvaluateNothing();
	if (failures == 0)
		cout << "test_optimize: all checks passed" << endl;
	return failures == 0 ? 0 : 1;
}
