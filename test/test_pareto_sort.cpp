// Regression test for Pareto::nonDominatedSort (fast path with flat objective storage and
// single-pass dominance). Fronts are checked against values worked out by hand, including the
// order inside each front, which NSGA-II tie-breaking depends on.
#include <cmath>
#include <cstdio>
#include <limits>
#include <stdexcept>
#include <vector>
#include "Pareto.h"

using namespace AnalysisGenerator;

namespace
{
	int failures = 0;

	void check(bool cond, const char* what)
	{
		if (!cond)
		{
			++failures;
			std::printf("FAIL: %s\n", what);
		}
	}
}

int main()
{
	using Fronts = std::vector<std::vector<std::size_t>>;
	const double nan = std::numeric_limits<double>::quiet_NaN();

	// 1. Two objectives, four points: 0 dominates 1; 2 and 3 are non-dominated with 0 and each other.
	{
		std::vector<std::vector<double>> f = { {1, 1}, {2, 2}, {0, 3}, {3, 0} };
		std::vector<double> v = { 0, 0, 0, 0 };
		Fronts expected = { { 0, 2, 3 }, { 1 } };
		check(Pareto::nonDominatedSort(f, v) == expected, "two objectives: fronts and order");
	}

	// 2. Infeasible points: a feasible point dominates any infeasible one, whatever its objectives.
	//    Point 0 is infeasible but has the best objectives; it still goes to the last front.
	//    Among the feasible ones, {1,1} dominates {5,5}.
	{
		std::vector<std::vector<double>> f = { {0, 0}, {5, 5}, {1, 1} };
		std::vector<double> v = { 1.0, 0.0, 0.0 };
		Fronts expected = { { 2 }, { 1 }, { 0 } };
		check(Pareto::nonDominatedSort(f, v) == expected, "infeasible point is ranked behind feasible ones");
	}

	// 3. Two infeasible points: the smaller violation dominates.
	{
		std::vector<std::vector<double>> f = { {0, 9}, {9, 0} };
		std::vector<double> v = { 0.5, 0.2 };
		Fronts expected = { { 1 }, { 0 } };
		check(Pareto::nonDominatedSort(f, v) == expected, "smaller violation dominates between infeasible points");
	}

	// 4. Equal objective vectors do not dominate each other: they share a front, in index order.
	{
		std::vector<std::vector<double>> f = { {2, 2}, {2, 2}, {1, 3} };
		std::vector<double> v = { 0, 0, 0 };
		Fronts expected = { { 0, 1, 2 } };
		check(Pareto::nonDominatedSort(f, v) == expected, "identical points share a front");
	}

	// 5. A NaN component is ignored by the comparisons, as in dominates(): point 0 is never worse
	//    where both values are numbers (1 < 2 in the second objective), so it dominates point 1.
	{
		std::vector<std::vector<double>> f = { {nan, 1}, {0, 2} };
		std::vector<double> v = { 0, 0 };
		Fronts expected = { { 0 }, { 1 } };
		check(Pareto::nonDominatedSort(f, v) == expected, "NaN component behaves as in dominates()");
	}

	// 6. Empty input and a single point.
	check(Pareto::nonDominatedSort({}, {}).empty(), "empty input gives no fronts");
	check(Pareto::nonDominatedSort({ { 4.0 } }, { 0.0 }) == Fronts({ { 0 } }), "single point is front 0");

	// 7. Objective vectors of different sizes are rejected.
	{
		bool threw = false;
		try
		{
			Pareto::nonDominatedSort({ { 1.0, 2.0 }, { 1.0 } }, { 0.0, 0.0 });
		}
		catch (const std::invalid_argument&)
		{
			threw = true;
		}
		check(threw, "mismatched objective sizes are rejected");
	}

	std::printf("%s: %d failure(s)\n", failures == 0 ? "PASS" : "FAIL", failures);
	return failures == 0 ? 0 : 1;
}
