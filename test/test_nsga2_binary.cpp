// Unit tests of Nsga2Binary: bit-string decision vectors, LOTZ front, validation, failed evaluations.
// Plain executable: returns 0 when every check passes.
#include <cmath>
#include <cstddef>
#include <iostream>
#include <set>
#include <stdexcept>
#include <utility>
#include <vector>
#include "Algorithm.h"
#include "Nsga2Binary.h"
#include "Problem.h"
#include "../src/NsgaCommon.h"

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

// LOTZ with n bits, both objectives maximised: leading ones and trailing zeros.
// Pareto front: the n + 1 points (i, n - i), i = 0..n.
static pair<double, double> lotz(const vector<double>& x)
{
	const size_t n = x.size();
	size_t lead = 0;
	while (lead < n && x[lead] == 1.0)
		++lead;
	size_t trail = 0;
	while (trail < n && x[n - 1 - trail] == 0.0)
		++trail;
	return { (double)lead, (double)trail };
}

static Problem lotzProblem(size_t n, size_t* evaluations = nullptr)
{
	auto f = [evaluations](const vector<double>& x) {
		if (evaluations)
			++*evaluations;
		Evaluation e;
		auto v = lotz(x);
		e.objectives = { v.first, v.second };
		return e;
	};
	return Problem(vector<pair<double, double>>(n, { 0.0, 1.0 }), { Sense::Maximize, Sense::Maximize }, 0, f);
}

// Number of points of the LOTZ front reached by the Pareto set of @p r.
static size_t lotzCoverage(const Result& r, size_t n)
{
	set<pair<int, int>> reached;
	for (size_t idx : r.pareto)
		reached.insert({ (int)r.f[idx][0], (int)r.f[idx][1] });
	size_t covered = 0;
	for (size_t i = 0; i <= n; ++i)
		if (reached.count({ (int)i, (int)(n - i) }))
			++covered;
	return covered;
}

static void testLotzFrontReached()
{
	// N = 100 and 199 generations: the front is reached for every seed tried (checked when the test was written).
	const size_t n = 20;
	Problem p = lotzProblem(n);
	for (uint32_t seed = 1; seed <= 5; ++seed) {
		Nsga2Binary alg;
		alg.setSeed(seed);
		alg.options.populationSize = 100;
		alg.options.generations = 199;
		Result r = alg.run(p);
		CHECK(lotzCoverage(r, n) == n + 1);
	}
}

static void testBitsAndObjectivesConsistent()
{
	const size_t n = 20;
	Problem p = lotzProblem(n);
	Nsga2Binary alg;
	alg.setSeed(2);
	alg.options.populationSize = 40;
	alg.options.generations = 50;
	Result r = alg.run(p);

	CHECK(r.x.size() == 40);
	for (size_t i = 0; i < r.x.size(); ++i) {
		CHECK(r.x[i].size() == n);
		bool bits = true;
		for (double v : r.x[i])
			bits = bits && (v == 0.0 || v == 1.0);
		CHECK(bits);
		auto v = lotz(r.x[i]);  // the stored objectives must be those of the stored bits
		CHECK(r.f[i][0] == v.first && r.f[i][1] == v.second);
	}
}

static void testDeterministic()
{
	const size_t n = 16;
	Problem p = lotzProblem(n);
	Nsga2Binary a, b;
	a.setSeed(9);
	b.setSeed(9);
	a.options.populationSize = 30;
	a.options.generations = 40;
	b.options = a.options;
	Result ra = a.run(p);
	Result rb = b.run(p);
	CHECK(ra.x == rb.x);
	CHECK(ra.f == rb.f);
	CHECK(ra.pareto == rb.pareto);
}

static void testEvaluationBudget()
{
	// Initial population plus one batch of populationSize children per generation.
	const size_t n = 12;
	size_t evaluations = 0;
	Problem p = lotzProblem(n, &evaluations);
	Nsga2Binary alg;
	alg.setSeed(3);
	alg.options.populationSize = 20;
	alg.options.generations = 10;
	alg.run(p);
	CHECK(evaluations == 20 * (10 + 1));
}

static void testValidation()
{
	const size_t n = 8;
	size_t evaluations = 0;
	Problem unit = lotzProblem(n, &evaluations);

	// Bounds other than [0, 1] are rejected before any evaluation.
	Problem wide(vector<pair<double, double>>(n, { 0.0, 2.0 }), { Sense::Maximize, Sense::Maximize }, 0,
	             [&evaluations](const vector<double>&) { ++evaluations; return Evaluation{ { 0.0, 0.0 }, {}, false }; });
	Nsga2Binary a;
	bool threw = false;
	try { a.run(wide); } catch (const invalid_argument&) { threw = true; }
	CHECK(threw);
	CHECK(evaluations == 0);

	Nsga2Binary small;
	small.options.populationSize = 1;
	threw = false;
	try { small.run(unit); } catch (const invalid_argument&) { threw = true; }
	CHECK(threw);

	Nsga2Binary badMutation;
	badMutation.options.mutationProbability = 1.5;
	threw = false;
	try { badMutation.run(unit); } catch (const invalid_argument&) { threw = true; }
	CHECK(threw);
	CHECK(evaluations == 0);
}

static void testFailedEvaluations()
{
	// Points whose first bit is 1 cannot be evaluated: the algorithm must go on and keep only feasible points.
	const size_t n = 10;
	auto f = [](const vector<double>& x) -> Evaluation {
		if (x[0] == 1.0)
			throw runtime_error("cannot evaluate");
		Evaluation e;
		auto v = lotz(x);
		e.objectives = { v.first, v.second };
		return e;
	};
	Problem p(vector<pair<double, double>>(n, { 0.0, 1.0 }), { Sense::Maximize, Sense::Maximize }, 0, f);
	Nsga2Binary alg;
	alg.setSeed(5);
	alg.options.populationSize = 40;
	alg.options.generations = 60;
	Result r = alg.run(p);

	CHECK(!r.pareto.empty());
	for (size_t idx : r.pareto) {
		CHECK(r.violation[idx] == 0.0);
		CHECK(std::isfinite(r.f[idx][0]) && std::isfinite(r.f[idx][1]));
		CHECK(r.x[idx][0] == 0.0);
	}
}

static void testDistinctSurvivors()
{
	// 21 distinct objective vectors on the line f1 + f2 = 20 (all mutually non-dominated), each present twice.
	// Selecting 15 out of 42 with distinctSurvivors must keep 15 distinct vectors.
	vector<nsga::Member> pool;
	for (int rep = 0; rep < 2; ++rep)
		for (int i = 0; i <= 20; ++i) {
			nsga::Member m;
			m.x = { (double)i };
			m.f = { (double)i, (double)(20 - i) };
			m.fMin = m.f;
			pool.push_back(m);
		}
	vector<nsga::Member> survivors = nsga::selectNext(pool, 15, true);
	CHECK(survivors.size() == 15);
	set<pair<double, double>> distinct;
	for (const auto& m : survivors)
		distinct.insert({ m.fMin[0], m.fMin[1] });
	CHECK(distinct.size() == 15);
}

int main()
{
	testLotzFrontReached();
	testBitsAndObjectivesConsistent();
	testDeterministic();
	testEvaluationBudget();
	testValidation();
	testFailedEvaluations();
	testDistinctSurvivors();

	if (failures == 0)
		cout << "test_nsga2_binary: all checks passed" << endl;
	else
		cout << "test_nsga2_binary: " << failures << " check(s) failed" << endl;
	return failures == 0 ? 0 : 1;
}
