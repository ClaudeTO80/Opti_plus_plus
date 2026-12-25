// Unit tests of opt-aiNet: parameter validation, multimodal search, suppression, budget and constraints.
// Plain executable: returns 0 when every check passes.
#include <cmath>
#include <cstddef>
#include <iostream>
#include <stdexcept>
#include <vector>
#include "OptAiNet.h"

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

// Multi function of the opt-aiNet paper, Eq. (2), maximised on [-2,2]^2.
static Problem multiProblem(size_t* counter = nullptr, bool constrained = false)
{
	auto f = [=](const vector<double>& x) {
		if (counter)
			++*counter;
		const double pi = acos(-1.0);
		Evaluation e;
		e.objectives = { x[0] * sin(4.0 * pi * x[0]) - x[1] * sin(4.0 * pi * x[1] + pi) + 1.0 };
		if (constrained)
			e.constraints = { 0.5 - x[0] };   // feasible (g <= 0) only for x0 >= 0.5
		return e;
	};
	return Problem({ { -2.0, 2.0 }, { -2.0, 2.0 } }, { Sense::Maximize }, constrained ? 1 : 0, f);
}

static double distance(const vector<double>& a, const vector<double>& b)
{
	double s = 0.0;
	for (size_t j = 0; j < a.size(); ++j)
		s += (a[j] - b[j]) * (a[j] - b[j]);
	return sqrt(s);
}

static void testValidation()
{
	OptAiNet alg;
	alg.options.initialCells = 0;
	size_t calls = 0;
	bool threw = false;
	try {
		alg.run(multiProblem(&calls));
	} catch (const invalid_argument&) {
		threw = true;
	}
	CHECK(threw);
	CHECK(calls == 0);

	OptAiNet none;
	none.options.maxGenerations = 0;
	none.options.maxEvaluations = 0;
	threw = false;
	try {
		none.run(multiProblem());
	} catch (const invalid_argument&) {
		threw = true;
	}
	CHECK(threw);

	// Two objectives: rejected before any evaluation.
	calls = 0;
	auto twoObj = Problem({ { 0.0, 1.0 } }, { Sense::Minimize, Sense::Minimize }, 0,
	                      [&](const vector<double>& x) {
		                      ++calls;
		                      Evaluation e;
		                      e.objectives = { x[0], 1.0 - x[0] };
		                      return e;
	                      });
	OptAiNet multi;
	threw = false;
	try {
		multi.run(twoObj);
	} catch (const invalid_argument&) {
		threw = true;
	}
	CHECK(threw);
	CHECK(calls == 0);
}

static void testMultimodal()
{
	OptAiNet alg;
	alg.options.maxGenerations = 500;
	alg.setSeed(1);
	const Result r = alg.run(multiProblem());

	// The paper locates many optima of this function (61 peaks on average); we require a conservative minimum.
	CHECK(r.x.size() >= 5);
	CHECK(r.x.size() == r.f.size());
	CHECK(r.x.size() == r.pareto.size());

	// Affinity suppression: no two memory cells closer than sigma_s in normalised space (width 4 per variable).
	for (size_t i = 0; i < r.x.size(); ++i)
		for (size_t j = i + 1; j < r.x.size(); ++j) {
			vector<double> ui = { (r.x[i][0] + 2.0) / 4.0, (r.x[i][1] + 2.0) / 4.0 };
			vector<double> uj = { (r.x[j][0] + 2.0) / 4.0, (r.x[j][1] + 2.0) / 4.0 };
			CHECK(distance(ui, uj) >= alg.options.suppressionThreshold - 1e-12);
		}

	for (size_t i = 0; i < r.x.size(); ++i) {
		CHECK(r.violation[i] == 0.0);
		CHECK(r.x[i][0] >= -2.0 && r.x[i][0] <= 2.0);
		CHECK(r.x[i][1] >= -2.0 && r.x[i][1] <= 2.0);
	}
}

static void testDeterminismAndSeed()
{
	OptAiNet a;
	a.setSeed(7);
	OptAiNet b;
	b.setSeed(7);
	const Result ra = a.run(multiProblem());
	const Result rb = b.run(multiProblem());
	CHECK(ra.x == rb.x);
	CHECK(ra.f == rb.f);

	OptAiNet c;
	c.setSeed(8);
	const Result rc = c.run(multiProblem());
	CHECK(rc.x != ra.x);
}

static void testBudget()
{
	OptAiNet alg;
	alg.options.maxGenerations = 0;
	alg.options.maxEvaluations = 300;
	alg.setSeed(3);
	size_t calls = 0;
	const Result r = alg.run(multiProblem(&calls));
	CHECK(calls <= 300);
	CHECK(!r.x.empty());
}

static void testConstraints()
{
	OptAiNet alg;
	alg.setSeed(2);
	const Result r = alg.run(multiProblem(nullptr, true));
	CHECK(!r.x.empty());
	for (size_t i = 0; i < r.x.size(); ++i) {
		CHECK(r.violation[i] == 0.0);
		CHECK(r.x[i][0] >= 0.5 - 1e-12);
	}
}

int main()
{
	testValidation();
	testMultimodal();
	testDeterminismAndSeed();
	testBudget();
	testConstraints();
	if (failures == 0)
		cout << "testOptAiNet: all checks passed" << endl;
	return failures == 0 ? 0 : 1;
}
