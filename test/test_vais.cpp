// Unit tests of VAIS: SiSA fitness, mutation operators, clonal selection and the algorithm loop.
// Plain executable: returns 0 when every check passes.
#include <cmath>
#include <iostream>
#include <random>
#include <stdexcept>
#include <vector>
#include "Pareto.h"
#include "Vais.h"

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

// ZDT1-shaped problem in [0,1]^n. The counter records every evaluation; the constraint is x0 >= 0.2.
static Problem zdtProblem(size_t n, size_t* counter = nullptr, bool constrained = false)
{
	auto f = [=](const vector<double>& x) {
		if (counter)
			++*counter;
		double sum = 0.0;
		for (size_t i = 1; i < n; ++i)
			sum += x[i];
		const double g = 1.0 + 9.0 * sum / (double)(n - 1);
		Evaluation e;
		e.objectives = { x[0], g * (1.0 - sqrt(x[0] / g)) };
		if (constrained)
			e.constraints = { 0.2 - x[0] };
		return e;
	};
	return Problem(vector<pair<double, double>>(n, { 0.0, 1.0 }), { Sense::Minimize, Sense::Minimize },
	               constrained ? 1 : 0, f);
}

static void testSisaFitness()
{
	// Same four points as the reference test of the VAIS repository (minimisation form).
	const vector<vector<double>> f = { { 1, 1 }, { 2, 2 }, { 3, 1 }, { 1, 3 } };
	const auto s = VaisOperators::sisaFitness(f);
	CHECK(s.nondominatedCount == 1);
	CHECK(s.dominatedCount == 3);
	CHECK(s.dominatedCounts[0] == 3);
	CHECK(fabs(s.fitness[0] - 3.0 / 4.0) < 1e-12);  // N_i / (1 + N_dom)
	CHECK(s.dominationCounts[1] == 1);
	CHECK(s.fitness[1] == 1.0);                      // dominated: number of dominators
	CHECK(s.dominationCounts[2] == 1);
	CHECK(s.dominationCounts[3] == 1);
	CHECK(VaisOperators::sisaFitness({}).fitness.empty());
}

static void testOperators()
{
	CHECK(fabs(VaisOperators::normalisedFitness(2.0, 1.0, 3.0) - 0.5) < 1e-12);
	CHECK(VaisOperators::normalisedFitness(4.0, 4.0, 4.0) == 0.0);
	CHECK(VaisOperators::mutationAmplitude(0.05, 0.0) == 0.05);
	CHECK(VaisOperators::mutationAmplitude(0.05, 1.0) < 0.05);

	// Displacement is scaled by the variable range: alpha = 0.5 on [0, 2] moves by 1 per unit of direction.
	const auto moved = VaisOperators::displace({ 0.5 }, { { 0.0, 2.0 } }, { 1.0 }, 0.5);
	CHECK(fabs(moved[0] - 1.5) < 1e-12);

	mt19937_64 rng(1234);
	const auto z = VaisOperators::gaussianStep(4, rng);
	CHECK(z.size() == 4);

	// Clonal selection: lowest fitness wins, the parent keeps ties.
	CHECK(VaisOperators::selectBestClone(0.5, { 0.7, 0.3, 0.6 }) == 2);
	CHECK(VaisOperators::selectBestClone(0.5, { 0.5, 0.9 }) == 0);
	CHECK(VaisOperators::selectBestClone(0.5, {}) == 0);

	bool threw = false;
	try {
		VaisOperators::selectBestClone(std::nan(""), { 1.0 });
	} catch (const invalid_argument&) {
		threw = true;
	}
	CHECK(threw);
}

static void testAlgorithmBudgetAndFront()
{
	size_t evals = 0;
	Vais v;
	v.options.populationSize = 30;
	v.options.outerIterations = 0;
	v.options.maxEvaluations = 600;
	v.setSeed(21);
	const Result r = v.run(zdtProblem(3, &evals));

	CHECK(evals <= 600);
	CHECK(!r.x.empty());
	// The memory holds non-dominated points only, all inside the bounds.
	for (size_t i = 0; i < r.x.size(); ++i) {
		CHECK(r.violation[i] == 0.0);
		for (double xi : r.x[i]) {
			CHECK(xi >= 0.0);
			CHECK(xi <= 1.0);
		}
		for (size_t j = 0; j < r.x.size(); ++j)
			if (i != j)
				CHECK(!Pareto::dominates(r.f[j], r.f[i]));
	}
	CHECK(r.pareto.size() == r.x.size());
}

static void testDeterminismAndConstraints()
{
	Vais a;
	a.options.populationSize = 20;
	a.options.outerIterations = 5;
	a.setSeed(8);
	const Result r1 = a.run(zdtProblem(2, nullptr, true));
	Vais b = a;
	const Result r2 = b.run(zdtProblem(2, nullptr, true));
	CHECK(r1.x == r2.x);
	CHECK(!r1.x.empty());
	for (const auto& x : r1.x)
		CHECK(x[0] >= 0.2 - 1e-12);
}

static void testValidation()
{
	size_t evals = 0;
	Vais v;
	v.options.outerIterations = 0;
	v.options.maxEvaluations = 0;
	bool threw = false;
	try {
		v.run(zdtProblem(2, &evals));
	} catch (const invalid_argument&) {
		threw = true;
	}
	CHECK(threw);
	CHECK(evals == 0);
}

int main()
{
	testSisaFitness();
	testOperators();
	testAlgorithmBudgetAndFront();
	testDeterminismAndConstraints();
	testValidation();

	if (failures == 0)
		cout << "VAIS tests passed" << endl;
	else
		cerr << failures << " VAIS check(s) failed" << endl;
	return failures == 0 ? 0 : 1;
}
