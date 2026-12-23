#pragma once
#include <cstddef>
#include "Algorithm.h"

namespace AnalysisGenerator
{
	/**
	 * @brief Settings shared by evolutionary optimisers.
	 */
	struct OptimizerOptions
	{
		std::size_t populationSize = 100;         ///< Individuals kept between generations.
		std::size_t generations = 100;            ///< Number of generations after the initial population.
		double crossoverProbability = 0.9;        ///< Probability that a pair of parents is recombined.
		double etaCrossover = 15.0;               ///< Distribution index of simulated binary crossover.
		double mutationProbability = -1.0;        ///< Per-variable mutation probability; negative means 1/numVariables.
		double etaMutation = 20.0;                ///< Distribution index of polynomial mutation.
	};

	/**
	 * @brief Base class of iterative optimisers. Derived classes implement run().
	 */
	class Optimizer : public Algorithm
	{
	public:
		OptimizerOptions options;
	};

	/**
	 * @brief NSGA-II (Deb, Pratap, Agarwal, Meyarivan, 2002) for real-coded variables.
	 * @details Constrained domination, fast non-dominated sort, crowding distance,
	 *          binary tournament selection, simulated binary crossover and polynomial mutation.
	 *          Each individual is evaluated once, when it is created.
	 */
	class Nsga2 : public Optimizer
	{
	public:
		Result run(const Problem& problem) override;
	};
}
