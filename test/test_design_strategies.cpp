// Tests of the design strategies: fractional factorial, face-centred CCF, Box-Behnken, the coded-to-physical
// mapping, recommend() / byName(), and the integration with Explorer.
// Plain executable: returns 0 when every check passes.
#include <cmath>
#include <functional>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>
#include "DesignStrategy.h"
#include "Explorer.h"
#include "Problem.h"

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

// Returns true when @p fn throws std::invalid_argument whose message contains @p fragment.
static bool throwsInvalid(const function<void()>& fn, const string& fragment)
{
	try
	{
		fn();
	}
	catch (const invalid_argument& e)
	{
		return string(e.what()).find(fragment) != string::npos;
	}
	catch (...)
	{
	}
	return false;
}

static DesignSpec specOf(size_t k, double lb = 0.0, double ub = 1.0)
{
	DesignSpec spec;
	spec.bounds.assign(k, { lb, ub });
	return spec;
}

// Largest absolute off-diagonal entry of X^T X, and the largest deviation of the diagonal from @p diag.
static void orthogonality(const DesignMatrix& d, double& offDiag, double& diagDev, double diag)
{
	const size_t k = d.coded.front().size();
	offDiag = 0.0;
	diagDev = 0.0;
	for (size_t a = 0; a < k; ++a)
		for (size_t b = 0; b < k; ++b)
		{
			double s = 0.0;
			for (const auto& row : d.coded)
				s += row[a] * row[b];
			if (a == b)
				diagDev = max(diagDev, fabs(s - diag));
			else
				offDiag = max(offDiag, fabs(s));
		}
}

static void testFullFactorial()
{
	FractionalFactorial full(3, {});
	auto d = full.generate(specOf(3));
	CHECK(d.runs() == 8);
	CHECK(d.resolution == 0);
	CHECK(full.name() == "two-level-factorial");
	double off, dev;
	orthogonality(d, off, dev, 8.0);
	CHECK(off == 0.0 && dev == 0.0);
}

static void testFractionalResolution()
{
	// 2^(4-1) with D = ABC: defining word ABCD, resolution IV.
	FractionalFactorial iv(3, { "D=ABC" });
	auto d4 = iv.generate(specOf(4));
	CHECK(d4.runs() == 8);
	CHECK(d4.resolution == 4);
	double off, dev;
	orthogonality(d4, off, dev, 8.0);
	CHECK(off == 0.0 && dev == 0.0);

	// 2^(5-1) with E = ABCD: defining word ABCDE, resolution V.
	FractionalFactorial v(4, { "E=ABCD" });
	auto d5 = v.generate(specOf(5));
	CHECK(d5.runs() == 16);
	CHECK(d5.resolution == 5);

	// 2^(7-4)_III with D=AB, E=AC, F=BC, G=ABC: resolution III, 8 runs.
	FractionalFactorial iii(3, { "D=AB", "E=AC", "F=BC", "G=ABC" });
	auto d7 = iii.generate(specOf(7));
	CHECK(d7.runs() == 8);
	CHECK(d7.resolution == 3);
	orthogonality(d7, off, dev, 8.0);
	CHECK(off == 0.0 && dev == 0.0);
}

static void testFractionalMalformedGenerators()
{
	CHECK(throwsInvalid([] { FractionalFactorial f(3, { "D=A" }); }, "at least two base letters"));
	CHECK(throwsInvalid([] { FractionalFactorial f(3, { "E=AB" }); }, "must have the form D="));
	CHECK(throwsInvalid([] { FractionalFactorial f(3, { "D=AZ" }); }, "not a base factor"));
	CHECK(throwsInvalid([] { FractionalFactorial f(3, { "D=AAB" }); }, "repeats a letter"));
}

static void testFractionalIncompatibility()
{
	FractionalFactorial f(4, { "E=ABCD" });
	CHECK(throwsInvalid([&] { f.generate(specOf(4)); }, "designed for 5 factors"));

	DesignSpec budget = specOf(5);
	budget.maxRuns = 10;
	CHECK(!f.incompatibility(budget).empty());

	DesignSpec noCorners = specOf(5);
	noCorners.extremeCornersAllowed = false;
	CHECK(throwsInvalid([&] { f.generate(noCorners); }, "not allowed"));
}

static void testCentralComposite()
{
	CentralCompositeFaced ccf;
	DesignSpec spec = specOf(3);
	spec.centrePoints = 1;
	auto d = ccf.generate(spec);
	CHECK(d.runs() == 8 + 6 + 1);  // 2^k + 2k + centre

	size_t axial = 0;
	bool inside = true;
	for (const auto& row : d.coded)
	{
		size_t nonzero = 0;
		for (double v : row)
		{
			if (v != 0.0)
				++nonzero;
			inside = inside && fabs(v) <= 1.0;
		}
		if (nonzero == 1)
			++axial;
	}
	CHECK(axial == 6);   // 2k face-centre star points
	CHECK(inside);       // face-centred: nothing leaves the box
	CHECK(throwsInvalid([&] { ccf.generate(specOf(1)); }, "at least 2 factors"));

	DesignSpec noCorners = specOf(3);
	noCorners.extremeCornersAllowed = false;
	CHECK(throwsInvalid([&] { ccf.generate(noCorners); }, "corners"));
}

static void testBoxBehnken()
{
	BoxBehnken bbd;
	DesignSpec spec = specOf(3);
	spec.centrePoints = 3;
	auto d = bbd.generate(spec);
	CHECK(d.runs() == 4 * 3 + 3);  // 4 * C(k,2) + centre

	// Every non-centre run has exactly two non-zero factors, so no run sets all factors to a bound.
	bool twoNonZero = true;
	size_t centre = 0;
	for (const auto& row : d.coded)
	{
		size_t nonzero = 0;
		for (double v : row)
			if (v != 0.0)
				++nonzero;
		if (nonzero == 0)
			++centre;
		else if (nonzero != 2)
			twoNonZero = false;
	}
	CHECK(twoNonZero);
	CHECK(centre == 3);
	CHECK(throwsInvalid([&] { bbd.generate(specOf(2)); }, "at least 3 factors"));

	DesignSpec budget = specOf(3);
	budget.maxRuns = 10;
	CHECK(!bbd.incompatibility(budget).empty());
}

static void testToPhysical()
{
	DesignMatrix d;
	d.coded = { { -1.0, 0.0, 1.0 } };
	auto x = toPhysical(d, { { 2.0, 4.0 }, { -10.0, 10.0 }, { 0.5, 1.5 } });
	CHECK(x.size() == 1);
	CHECK(x[0][0] == 2.0);   // lower bound, exact
	CHECK(x[0][1] == 0.0);   // midpoint
	CHECK(x[0][2] == 1.5);   // upper bound, exact

	DesignMatrix bad;
	bad.coded = { { 1.5, 0.0 } };
	CHECK(throwsInvalid([&] { toPhysical(bad, { { 0.0, 1.0 }, { 0.0, 1.0 } }); }, "outside [-1, 1]"));

	CHECK(throwsInvalid([&] { toPhysical(d, { { 0.0, 1.0 } }); }, "factors"));
}

static void testRecommendScreening()
{
	// No budget: the full factorial, all runs.
	auto full = recommend(specOf(5));
	CHECK(full.size() == 1);
	CHECK(full[0].runs == 32);
	CHECK(full[0].strategy->name() == "two-level-factorial");

	// Budget 10 on five factors: 2^(5-2) with 8 runs, resolution III is the best achievable.
	DesignSpec budget = specOf(5);
	budget.maxRuns = 10;
	auto frac = recommend(budget);
	CHECK(frac.size() == 1);
	CHECK(frac[0].runs == 8);
	auto d = frac[0].strategy->generate(budget);
	CHECK(d.resolution == 3);

	// Budget 16 on six factors: 2^(6-2) of resolution IV, the best achievable with 16 runs.
	DesignSpec six = specOf(6);
	six.maxRuns = 16;
	auto rec6 = recommend(six);
	CHECK(rec6.size() == 1);
	if (rec6.size() == 1)
	{
		CHECK(rec6[0].runs == 16);
		CHECK(rec6[0].strategy->generate(six).resolution == 4);
	}

	// Budget 16 on seven factors: 2^(7-3) of resolution IV, the best achievable with 16 runs.
	DesignSpec seven = specOf(7);
	seven.maxRuns = 16;
	auto rec7 = recommend(seven);
	CHECK(rec7.size() == 1);
	if (rec7.size() == 1)
	{
		CHECK(rec7[0].runs == 16);
		CHECK(rec7[0].strategy->generate(seven).resolution == 4);
	}

	// Budget smaller than any fractional design for two factors: no candidate.
	DesignSpec tiny = specOf(2);
	tiny.maxRuns = 1;
	CHECK(recommend(tiny).empty());
}

static void testRecommendQuadratic()
{
	DesignSpec spec = specOf(3);
	spec.goal = Goal::Quadratic;
	spec.centrePoints = 1;
	auto list = recommend(spec);
	CHECK(list.size() == 2);
	if (list.size() == 2)
	{
		CHECK(list[0].strategy->name() == "central-composite-faced");
		CHECK(list[0].runs == 15);
		CHECK(list[1].strategy->name() == "box-behnken");
		CHECK(list[1].runs == 13);
	}

	// Corners not allowed: only Box-Behnken survives.
	spec.extremeCornersAllowed = false;
	auto noCorners = recommend(spec);
	CHECK(noCorners.size() == 1);
	if (noCorners.size() == 1)
		CHECK(noCorners[0].strategy->name() == "box-behnken");
}

static void testByName()
{
	CHECK(byName("box-behnken")->name() == "box-behnken");
	CHECK(byName("central-composite-faced")->name() == "central-composite-faced");
	// Plackett-Burman is now available by name (phase 9); a fractional design still needs its generators.
	CHECK(byName("plackett-burman")->name() == "plackett-burman");
	CHECK(throwsInvalid([] { byName("fractional-factorial"); }, "unknown design strategy"));
}

static void testExplorerWithStrategy()
{
	// Linear objective on three variables: the Pareto front of a single objective is the set of minimisers.
	size_t calls = 0;
	Problem problem({ { 0.0, 1.0 }, { 0.0, 2.0 }, { -1.0, 1.0 } }, { Sense::Minimize }, 0,
		[&calls](const vector<double>& x) {
			++calls;
			Evaluation e;
			e.objectives = { x[0] + x[1] + x[2] };
			return e;
		});

	Explorer explorer(ExplorerParameters(byName("central-composite-faced"), 1));
	auto result = explorer.run(problem);

	CHECK(result.x.size() == 15);   // 2^3 + 2*3 + 1
	CHECK(calls == 15);
	CHECK(result.f.size() == 15);

	bool inside = true;
	for (const auto& x : result.x)
		inside = inside && problem.withinBounds(x);
	CHECK(inside);  // every design point is admissible for the problem
	CHECK(!result.pareto.empty());
}

static void testExplorerBudget()
{
	size_t calls = 0;
	Problem problem({ { 0.0, 1.0 }, { 0.0, 1.0 }, { 0.0, 1.0 } }, { Sense::Minimize }, 0,
		[&calls](const vector<double>& x) {
			++calls;
			Evaluation e;
			e.objectives = { x[0] + x[1] + x[2] };
			return e;
		});

	// The face-centred design has 15 runs with one centre point: a budget of 14 must be rejected.
	ExplorerParameters tight(byName("central-composite-faced"), 1);
	tight.maxRuns = 14;
	Explorer rejected(tight);
	CHECK(throwsInvalid([&] { rejected.run(problem); }, "budget is 14"));
	CHECK(calls == 0);  // rejected before any evaluation

	// A budget of exactly 15 runs is accepted.
	ExplorerParameters fits(byName("central-composite-faced"), 1);
	fits.maxRuns = 15;
	Explorer accepted(fits);
	auto result = accepted.run(problem);
	CHECK(result.x.size() == 15);
	CHECK(calls == 15);
}

int main()
{
	testFullFactorial();
	testFractionalResolution();
	testFractionalMalformedGenerators();
	testFractionalIncompatibility();
	testCentralComposite();
	testBoxBehnken();
	testToPhysical();
	testRecommendScreening();
	testRecommendQuadratic();
	testByName();
	testExplorerWithStrategy();
	testExplorerBudget();

	if (failures == 0)
		cout << "test_design_strategies: all checks passed" << endl;
	else
		cerr << "test_design_strategies: " << failures << " check(s) failed" << endl;
	return failures == 0 ? 0 : 1;
}
