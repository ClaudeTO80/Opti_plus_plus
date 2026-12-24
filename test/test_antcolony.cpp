// Unit tests of the ant colony optimisers (Ant System and Ant Colony System).
// Plain executable: returns 0 when every check passes.
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <vector>
#include "AntColony.h"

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

// Two-step path over 4 components: [0,2] costs 1, every other complete path costs 3.
// The cost callback can be made to fail or return a non-positive value on [0,2] to test failed solutions.
static ConstructiveProblem tinyPath(int failMode = 0)
{
	return ConstructiveProblem(
		4,
		[](const AntSolution& s) -> vector<AntComponent> {
			if (s.empty())
				return { 0, 1 };
			if (s.size() == 1)
				return { 2, 3 };
			return {};
		},
		[](AntComponent a, AntComponent b) { return (a == 0 && b == 2) || (a == 1 && b == 3) ? 2.0 : 1.0; },
		[](const AntSolution& s) { return s.size() == 2; },
		[failMode](const AntSolution& s) {
			if (s[0] == 0 && s[1] == 2) {
				if (failMode == 1)
					throw runtime_error("cost failed");
				if (failMode == 2)
					return 0.0;
				return 1.0;
			}
			return 3.0;
		});
}

static void testBothVariantsFindOptimum()
{
	for (auto variant : { AntColonyVariant::AntSystem, AntColonyVariant::AntColonySystem }) {
		AntColonyParameters p;
		p.variant = variant;
		p.ants = 12;
		p.iterations = 20;
		AntColony colony(p);
		colony.setSeed(42);
		const auto r = colony.run(tinyPath());
		CHECK(r.bestCost == 1.0);
		CHECK(r.best == (AntSolution{ 0, 2 }));
		CHECK(r.iterations == 20);
		CHECK(r.bestCostHistory.size() == 20);
		CHECK(r.constructedSolutions > 0);
		// The history is non-increasing: it is the best cost found so far.
		for (size_t i = 1; i < r.bestCostHistory.size(); ++i)
			CHECK(r.bestCostHistory[i] <= r.bestCostHistory[i - 1]);
	}
}

static void testBudget()
{
	AntColonyParameters p;
	p.ants = 12;
	p.iterations = 20;
	p.maxEvaluations = 5;
	AntColony colony(p);
	const auto r = colony.run(tinyPath());
	CHECK(r.evaluations == 5);
	CHECK(r.evaluationLimitReached);
	CHECK(r.iterations < 20);
}

static void testFailedSolutionsAreIgnored()
{
	// The cost of [0,2] fails (exception) or is not positive: that solution is never the best.
	for (int mode : { 1, 2 }) {
		AntColonyParameters p;
		p.ants = 12;
		p.iterations = 10;
		AntColony colony(p);
		const auto r = colony.run(tinyPath(mode));
		CHECK(r.bestCost == 3.0);
		CHECK(r.best != (AntSolution{ 0, 2 }));
	}
}

static void testReproducibility()
{
	AntColonyParameters p;
	p.variant = AntColonyVariant::AntColonySystem;
	p.ants = 8;
	p.iterations = 15;
	AntColony a(p);
	a.setSeed(5);
	AntColony b(p);
	b.setSeed(5);
	CHECK(a.run(tinyPath()).bestCostHistory == b.run(tinyPath()).bestCostHistory);
}

static void testValidation()
{
	auto parametersRejected = [](const function<void(AntColonyParameters&)>& edit) {
		AntColonyParameters p;
		edit(p);
		try {
			AntColony colony(p);
			return false;
		} catch (const invalid_argument&) {
			return true;
		}
	};
	CHECK(parametersRejected([](AntColonyParameters& p) { p.ants = 0; }));
	CHECK(parametersRejected([](AntColonyParameters& p) { p.persistence = 1.5; }));
	CHECK(parametersRejected([](AntColonyParameters& p) { p.initialPheromone = 0.0; }));
	CHECK(parametersRejected([](AntColonyParameters& p) { p.depositScale = -1.0; }));
	CHECK(parametersRejected([](AntColonyParameters& p) { p.q0 = 2.0; }));
	CHECK(parametersRejected([](AntColonyParameters& p) { p.localUpdateRate = -0.1; }));

	auto problemRejected = [](size_t n, bool emptyCallback) {
		try {
			ConstructiveProblem problem(
				n,
				emptyCallback ? ConstructiveProblem::MovesFunction{}
				              : ConstructiveProblem::MovesFunction([](const AntSolution&) { return vector<AntComponent>{}; }),
				[](AntComponent, AntComponent) { return 1.0; },
				[](const AntSolution&) { return true; },
				[](const AntSolution&) { return 1.0; });
			return false;
		} catch (const invalid_argument&) {
			return true;
		}
	};
	CHECK(problemRejected(0, false));
	CHECK(problemRejected(3, true));
}

int main()
{
	testBothVariantsFindOptimum();
	testBudget();
	testFailedSolutionsAreIgnored();
	testReproducibility();
	testValidation();

	if (failures == 0)
		cout << "AntColony tests passed" << endl;
	else
		cerr << failures << " AntColony check(s) failed" << endl;
	return failures == 0 ? 0 : 1;
}
