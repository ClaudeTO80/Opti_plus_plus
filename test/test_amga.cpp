// Unit tests of AMGA: parameter validation, reference regression against VAIS 0.5.0, budget, constraints,
// failed evaluations and the AMGA crowding metric. Plain executable: returns 0 when every check passes.
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <vector>
#include "Amga.h"
#include "Pareto.h"

using namespace std;
using namespace AnalysisGenerator;

static int failures = 0;
#define CHECK(cond)                                                                  \
	do {                                                                             \
		if (!(cond)) {                                                               \
			++failures;                                                              \
			cerr << __FILE__ << ":" << __LINE__ << ": CHECK failed: " #cond << endl;  \
		}                                                                            \
	} while (0)

// Problem with n variables in [0,1] and two objectives (ZDT1 shape). The counter records every evaluation.
static Problem zdtProblem(size_t n, size_t* counter = nullptr, bool constrained = false, double failBelow = -1.0)
{
	auto f = [=](const vector<double>& x) {
		if (counter)
			++*counter;
		if (failBelow >= 0.0 && x[0] < failBelow)
			throw runtime_error("evaluation failed on purpose");
		double sum = 0.0;
		for (size_t i = 1; i < n; ++i)
			sum += x[i];
		const double g = 1.0 + 9.0 * sum / (double)(n - 1);
		Evaluation e;
		e.objectives = { x[0], g * (1.0 - sqrt(x[0] / g)) };
		if (constrained)
			e.constraints = { 0.2 - x[0] };  // feasible when x[0] >= 0.2
		return e;
	};
	return Problem(vector<pair<double, double>>(n, { 0.0, 1.0 }), { Sense::Minimize, Sense::Minimize },
	               constrained ? 1 : 0, f);
}

static void testParameterValidation()
{
	size_t evals = 0;
	const Problem p = zdtProblem(3, &evals);

	auto rejects = [&](const function<void(AmgaParameters&)>& edit) {
		Amga a;
		edit(a.options);
		bool threw = false;
		try {
			a.run(p);
		} catch (const invalid_argument&) {
			threw = true;
		}
		return threw;
	};
	CHECK(rejects([](AmgaParameters& o) { o.parentPopulationSize = 6; }));   // not a multiple of 4
	CHECK(rejects([](AmgaParameters& o) { o.parentPopulationSize = 0; }));
	CHECK(rejects([](AmgaParameters& o) { o.generations = 0; o.maxEvaluations = 0; }));
	CHECK(rejects([](AmgaParameters& o) { o.initialPopulationSize = 0; }));
	CHECK(rejects([](AmgaParameters& o) { o.archiveCapacity = 0; }));
	CHECK(rejects([](AmgaParameters& o) { o.crossoverProbability = 1.5; }));
	CHECK(rejects([](AmgaParameters& o) { o.mutationProbability = 2.0; }));
	CHECK(rejects([](AmgaParameters& o) { o.etaCrossover = -1.0; }));
	CHECK(rejects([](AmgaParameters& o) { o.etaMutation = std::nan(""); }));
	// Invalid parameters must be reported before any point is evaluated.
	CHECK(evals == 0);
}

// Reference values produced by VAIS 0.5.0 (vais::AMGA) with the configuration of the first run below.
static void testReferenceRegression()
{
	size_t evals = 0;
	Amga a;
	a.options.initialPopulationSize = 40;
	a.options.archiveCapacity = 40;
	a.options.parentPopulationSize = 8;
	a.options.generations = 30;
	a.setSeed(1234);
	const Result r = a.run(zdtProblem(3, &evals));

	double sumX = 0.0, sumF0 = 0.0, sumF1 = 0.0;
	for (size_t i = 0; i < r.x.size(); ++i) {
		for (double v : r.x[i])
			sumX += v;
		sumF0 += r.f[i][0];
		sumF1 += r.f[i][1];
	}
	CHECK(r.x.size() == 40);
	CHECK(fabs(sumX - 18.319588367274569) < 1e-9);
	CHECK(fabs(sumF0 - 7.7188789785544945) < 1e-9);
	CHECK(fabs(sumF1 - 71.861657052897854) < 1e-9);
	CHECK(evals == 40 + 30 * 4);  // initial sample, then parents/2 = 4 offspring per generation
}

static void testBudgetAndDeterminism()
{
	// A budget is respected exactly by the evaluations of the objective function.
	size_t evals = 0;
	Amga a;
	a.options.initialPopulationSize = 50;
	a.options.archiveCapacity = 40;
	a.options.parentPopulationSize = 8;
	a.options.generations = 0;
	a.options.maxEvaluations = 300;
	a.setSeed(1234);
	const Result r1 = a.run(zdtProblem(3, &evals));
	CHECK(evals == 300);
	CHECK(r1.x.size() == 40);

	// Same seed, same problem: identical result.
	Amga b;
	b.options = a.options;
	b.setSeed(1234);
	const Result r2 = b.run(zdtProblem(3));
	CHECK(r1.x == r2.x);
	CHECK(r1.f == r2.f);

	// A different seed explores differently.
	b.setSeed(99);
	CHECK(b.run(zdtProblem(3)).x != r1.x);
}

static void testConstraintsAndPareto()
{
	Amga a;
	a.options.initialPopulationSize = 40;
	a.options.generations = 40;
	a.setSeed(7);
	const Result r = a.run(zdtProblem(2, nullptr, true));

	CHECK(!r.x.empty());
	for (size_t i = 0; i < r.x.size(); ++i) {
		CHECK(r.x[i][0] >= 0.2 - 1e-12);   // only feasible points are archived
		CHECK(r.violation[i] == 0.0);
	}
	CHECK(!r.pareto.empty());
	for (size_t i : r.pareto)
		CHECK(r.violation[i] == 0.0);
}

static void testFailedEvaluations()
{
	// Points with x0 < 0.1 throw: they are failed, never archived, and the run completes.
	Amga a;
	a.options.initialPopulationSize = 30;
	a.options.generations = 20;
	a.setSeed(3);
	const Result r = a.run(zdtProblem(2, nullptr, false, 0.1));
	CHECK(!r.x.empty());
	for (const auto& x : r.x)
		CHECK(x[0] >= 0.1);
}

static void testCrowdingMetric()
{
	// Five points on a line in objective space: boundaries are infinite, interior points finite.
	vector<vector<double>> f = { { 0, 4 }, { 1, 3 }, { 2, 2 }, { 3, 1 }, { 4, 0 } };
	vector<size_t> front = { 0, 1, 2, 3, 4 };
	const auto d = Pareto::amgaCrowdingDistance(f, front);
	CHECK(std::isinf(d[0]) && std::isinf(d[4]));
	CHECK(std::isfinite(d[1]) && std::isfinite(d[2]) && std::isfinite(d[3]));
	// Evenly spaced interior points: each normalised gap is 0.25, so l * r = 0.0625 per objective.
	CHECK(fabs(d[2] - 2 * 0.0625) < 1e-12);

	// Identical objective vectors: the first copy keeps its value, the later copies get zero.
	vector<vector<double>> g = { { 0, 4 }, { 2, 2 }, { 2, 2 }, { 4, 0 }, { 5, -1 } };
	const auto dg = Pareto::amgaCrowdingDistance(g, { 0, 1, 2, 3, 4 });
	CHECK(dg[2] == 0.0);

	// Two points: both boundaries.
	const auto d2 = Pareto::amgaCrowdingDistance(f, { 0, 4 });
	CHECK(std::isinf(d2[0]) && std::isinf(d2[1]));
}

static void testThreadsMatchSerial()
{
#ifdef OPTIPP_WITH_THREADPOOL
	// Parallel evaluation of the batches must not change the result.
	Amga serial;
	serial.options.initialPopulationSize = 40;
	serial.options.generations = 20;
	serial.setSeed(11);
	Amga parallel = serial;
	parallel.setThreads(4);
	CHECK(serial.run(zdtProblem(3)).x == parallel.run(zdtProblem(3)).x);
#endif
}

int main()
{
	testParameterValidation();
	testReferenceRegression();
	testBudgetAndDeterminism();
	testConstraintsAndPareto();
	testFailedEvaluations();
	testCrowdingMetric();
	testThreadsMatchSerial();

	if (failures == 0)
		cout << "AMGA tests passed" << endl;
	else
		cerr << failures << " AMGA check(s) failed" << endl;
	return failures == 0 ? 0 : 1;
}
