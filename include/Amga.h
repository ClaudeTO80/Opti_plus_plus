#pragma once
#include <cmath>
#include <cstddef>
#include <stdexcept>
#include "Algorithm.h"
#include "TechniqueParameters.h"

namespace AnalysisGenerator
{
	/**
	 * @brief Parameters of the Archive-based Micro Genetic Algorithm (AMGA).
	 * @details Defaults are the settings reported by Tiwari, Koch, Fadel and Deb (GECCO 2008): initial sample
	 *          100, archive capacity 100, parent population 8, crossover probability 1, SBX distribution index 15,
	 *          polynomial mutation distribution index 20. At least one termination limit must be enabled:
	 *          generations (0 disables it) or maxEvaluations (0 disables it).
	 * @since 0.6.0
	 */
	class AmgaParameters : public TechniqueParameters
	{
	public:
		std::size_t initialPopulationSize = 100;  ///< Latin hypercube sample evaluated before the first archive update. At least 1.
		std::size_t archiveCapacity = 100;        ///< Maximum number of points kept in the external archive. At least 1.
		std::size_t parentPopulationSize = 8;     ///< Parents pruned from the archive each generation. Positive multiple of 4.
		std::size_t generations = 1000;           ///< Generation limit; 0 disables it.
		std::size_t maxEvaluations = 0;           ///< Evaluation budget, counted per point; 0 disables it.
		double crossoverProbability = 1.0;        ///< Probability that a pair of parents is recombined, in [0, 1].
		double mutationProbability = -1.0;        ///< Per-variable mutation probability in [0, 1]; negative means 1 / numVariables.
		double etaCrossover = 15.0;               ///< Distribution index of SBX, positive and finite.
		double etaMutation = 20.0;                ///< Distribution index of polynomial mutation, positive and finite.

		void validate() const override
		{
			if (initialPopulationSize == 0)
				throw std::invalid_argument("Amga: initialPopulationSize must be at least 1");
			if (archiveCapacity == 0)
				throw std::invalid_argument("Amga: archiveCapacity must be at least 1");
			if (parentPopulationSize < 4 || parentPopulationSize % 4 != 0)
				throw std::invalid_argument("Amga: parentPopulationSize must be a positive multiple of 4");
			if (generations == 0 && maxEvaluations == 0)
				throw std::invalid_argument("Amga: generations and maxEvaluations cannot both be zero");
			if (!(crossoverProbability >= 0.0 && crossoverProbability <= 1.0))
				throw std::invalid_argument("Amga: crossoverProbability must be in [0, 1]");
			if (!(mutationProbability < 0.0 || mutationProbability <= 1.0))
				throw std::invalid_argument("Amga: mutationProbability must be negative (default) or in [0, 1]");
			if (!(etaCrossover > 0.0) || !std::isfinite(etaCrossover))
				throw std::invalid_argument("Amga: etaCrossover must be finite and positive");
			if (!(etaMutation > 0.0) || !std::isfinite(etaMutation))
				throw std::invalid_argument("Amga: etaMutation must be finite and positive");
		}
	};

	/**
	 * @brief AMGA: archive-based micro genetic algorithm for real-coded problems.
	 * @details Latin hypercube initial sample, external archive of non-dominated feasible points with
	 *          nearest-neighbour pruning, pruning of the archive to a small parent population in decision
	 *          space, binary tournament without replacement on (rank, AMGA crowding), SBX and polynomial
	 *          mutation with randomised distribution indices. Known deviations from the paper are listed
	 *          in doc/status/TODO.md.
	 *          AMGA does not derive from Optimizer: its archive-based cycle and its parameter set differ from the
	 *          generational optimisers, so it only shares the Algorithm base (validation, batch evaluation, threads).
	 */
	class Amga : public Algorithm
	{
	public:
		/// Parameters of this algorithm. Validated by run() before every execution.
		AmgaParameters options;

		const TechniqueParameters& parameters() const override { return options; }

	protected:
		Result execute(const Problem& problem) override;
	};
}
