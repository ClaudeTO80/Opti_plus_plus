#pragma once
#include <cmath>
#include <cstddef>
#include <stdexcept>
#include "Algorithm.h"
#include "TechniqueParameters.h"

namespace AnalysisGenerator
{
	/**
	 * @brief Parameters shared by evolutionary optimisers.
	 * @details Population and generation sizes, and the operators of the genetic search. Validation rejects
	 *          empty populations, probabilities outside [0, 1] (a negative mutation probability is allowed and
	 *          means 1 / numVariables) and negative or non-finite distribution indices.
	 * @since 0.1.0.0
	 */
	class OptimizerParameters : public TechniqueParameters
	{
	public:
		std::size_t populationSize = 100;         ///< Individuals kept between generations. At least 2.
		std::size_t generations = 100;            ///< Number of generations after the initial population.
		double crossoverProbability = 0.9;        ///< Probability that a pair of parents is recombined, in [0, 1].
		double etaCrossover = 15.0;               ///< Distribution index of simulated binary crossover, non-negative.
		double mutationProbability = -1.0;        ///< Per-variable mutation probability in [0, 1]; negative means 1/numVariables.
		double etaMutation = 5.0;  ///< Distribution index of polynomial mutation, non-negative. Default 5 (was 20), see doc/status/TODO.md, voce 39.

		void validate() const override
		{
			if (populationSize < 2)
				throw std::invalid_argument("Optimizer: populationSize must be at least 2");
			if (!(crossoverProbability >= 0.0 && crossoverProbability <= 1.0))
				throw std::invalid_argument("Optimizer: crossoverProbability must be in [0, 1]");
			if (!(mutationProbability < 0.0 || mutationProbability <= 1.0))
				throw std::invalid_argument("Optimizer: mutationProbability must be negative (default) or in [0, 1]");
			if (!(etaCrossover >= 0.0) || !std::isfinite(etaCrossover))
				throw std::invalid_argument("Optimizer: etaCrossover must be finite and non-negative");
			if (!(etaMutation >= 0.0) || !std::isfinite(etaMutation))
				throw std::invalid_argument("Optimizer: etaMutation must be finite and non-negative");
		}
	};

	/// Former name of OptimizerParameters, kept so that existing code keeps compiling.
	using OptimizerOptions = OptimizerParameters;

	/**
	 * @brief Base class of iterative optimisers. Derived classes implement execute().
	 */
	class Optimizer : public Algorithm
	{
	public:
		/// Parameters of this optimiser. Validated by run() before every execution.
		OptimizerParameters options;

		const TechniqueParameters& parameters() const override { return options; }
	};

	/**
	 * @brief NSGA-II (Deb, Pratap, Agarwal, Meyarivan, 2002) for real-coded variables.
	 * @details Constrained domination, fast non-dominated sort, crowding distance,
	 *          binary tournament selection, simulated binary crossover and polynomial mutation.
	 *          Each individual is evaluated once, when it is created.
	 */
	class Nsga2 : public Optimizer
	{
	protected:
		Result execute(const Problem& problem) override;
	};
}
