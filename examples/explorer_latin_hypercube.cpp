/**
 * @file explorer_latin_hypercube.cpp
 * @brief Example: explores a two-variable design space with a Latin hypercube through optimize().
 * @details The objectives are the distance from a target point and its squared norm, both minimised.
 *          The program prints the design with its feasibility and the Pareto flag as CSV.
 */
#include <cmath>
#include <cstddef>
#include <iostream>
#include <utility>
#include <vector>
#include "Explorer.h"
#include "Optimize.h"

using namespace AnalysisGenerator;

int main()
{
	auto evaluate = [](const std::vector<double>& x) {
		Evaluation e;
		e.objectives = { std::hypot(x[0] - 0.3, x[1] - 0.7), x[0] * x[0] + x[1] * x[1] };
		// One constraint, g(x) <= 0 when satisfied: the point must lie in the disk of radius 0.9.
		e.constraints = { x[0] * x[0] + x[1] * x[1] - 0.81 };
		return e;
	};

	Problem problem({ { 0.0, 1.0 }, { 0.0, 1.0 } },
	                { Sense::Minimize, Sense::Minimize }, 1, evaluate);

	Explorer explorer(Explorer::Method::LatinHypercube, 50);
	Result result = optimize(problem, explorer);

	std::cout << "x1,x2,f1,f2,violation,pareto\n";
	std::vector<bool> onFront(result.x.size(), false);
	for (std::size_t i : result.pareto)
		onFront[i] = true;
	for (std::size_t i = 0; i < result.x.size(); ++i)
		std::cout << result.x[i][0] << ',' << result.x[i][1] << ','
		          << result.f[i][0] << ',' << result.f[i][1] << ','
		          << result.violation[i] << ',' << (onFront[i] ? 1 : 0) << '\n';
	return 0;
}
