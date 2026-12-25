/**
 * @file nsga2_zdt1.cpp
 * @brief Example: optimises the ZDT1 benchmark with NSGA-II through optimize().
 * @details Two objectives, minimised, ten variables in [0, 1]. The true Pareto front is
 *          f2 = 1 - sqrt(f1) with x[i] = 0 for i >= 1. The program prints the front, sorted by f1,
 *          as CSV on standard output.
 */
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <iostream>
#include <utility>
#include <vector>
#include "Optimize.h"
#include "Optimizer.h"

using namespace AnalysisGenerator;

int main()
{
	const std::size_t n = 10;

	auto evaluate = [n](const std::vector<double>& x) {
		double sum = 0.0;
		for (std::size_t i = 1; i < n; ++i)
			sum += x[i];
		const double g = 1.0 + 9.0 * sum / static_cast<double>(n - 1);
		Evaluation e;
		e.objectives = { x[0], g * (1.0 - std::sqrt(x[0] / g)) };
		return e;
	};

	Problem problem(std::vector<std::pair<double, double>>(n, { 0.0, 1.0 }),
	                { Sense::Minimize, Sense::Minimize }, 0, evaluate);

	Nsga2 nsga2;
	nsga2.options.populationSize = 100;
	nsga2.options.generations = 200;
	nsga2.setSeed(1);

	Result result = optimize(problem, nsga2);

	std::vector<std::vector<double>> front;
	for (std::size_t i : result.pareto)
		front.push_back(result.f[i]);
	std::sort(front.begin(), front.end());

	std::cout << "f1,f2\n";
	for (const auto& f : front)
		std::cout << f[0] << ',' << f[1] << '\n';
	return 0;
}
