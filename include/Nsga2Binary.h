#pragma once
#include <cmath>
#include <cstddef>
#include <stdexcept>
#include "Algorithm.h"
#include "TechniqueParameters.h"

namespace AnalysisGenerator
{
	/**
	 * @brief Parameters of Nsga2Binary.
	 * @details Validation rejects populations smaller than 2 and mutation probabilities outside [0, 1]
	 *          (a negative value is allowed and means 1 / numVariables). validateFor() rejects every
	 *          variable whose bounds are not exactly [0, 1], because the decision vectors are bit strings.
	 * @since 0.1.0.0
	 */
	class BinaryNsga2Parameters : public TechniqueParameters
	{
	public:
		std::size_t populationSize = 100;   ///< Individuals kept between generations. At least 2.
		std::size_t generations = 100;      ///< Number of generations after the initial population.
		double mutationProbability = -1.0;  ///< Per-bit flip probability in [0, 1]; negative means 1/numVariables.
		/// When true, the last front that fits only partially keeps one member per objective vector while
		/// distinct vectors remain. Copies of an objective vector are then selected only after them.
		/// Default true: it removes the order dependence of crowding distance on identical points (see
		/// doc/status/TODO.md, voce 39). False gives the plain NSGA-II selection.
		bool distinctSurvivors = true;

		void validate() const override
		{
			if (populationSize < 2)
				throw std::invalid_argument("Nsga2Binary: populationSize must be at least 2");
			if (!(mutationProbability < 0.0 || mutationProbability <= 1.0))
				throw std::invalid_argument("Nsga2Binary: mutationProbability must be negative (default) or in [0, 1]");
		}

		void validateFor(const Problem& problem) const override;
	};

	/**
	 * @brief Binary-coded NSGA-II (Deb et al., 2002) with bit-flip mutation as the only variation operator.
	 * @details Each variable is a bit: the evaluation function receives exactly 0.0 or 1.0 for every
	 *          variable. The population is initialised with independent fair bits. Every generation
	 *          creates one child per parent by flipping each bit with probability mutationProbability,
	 *          then keeps the best populationSize individuals of parents and children by constrained
	 *          non-dominated sorting and crowding distance.
	 *          Same operator set as the NSGA-II-cpp reference used as oracle (no crossover, no tournament),
	 *          so that the two can be compared with equal operators. Evaluations: populationSize *
	 *          (generations + 1) per run.
	 * @since 0.1.0.0
	 */
	class Nsga2Binary : public Algorithm
	{
	public:
		/// Parameters of this optimiser. Validated by run() before every execution.
		BinaryNsga2Parameters options;

		const TechniqueParameters& parameters() const override { return options; }

	protected:
		Result execute(const Problem& problem) override;
	};
}
