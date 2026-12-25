#pragma once
#include <cmath>
#include <cstddef>
#include <stdexcept>
#include <vector>
#include "Algorithm.h"
#include "TechniqueParameters.h"

namespace AnalysisGenerator
{
	/**
	 * @brief Parameters of opt-aiNet (de Castro and Timmis, CEC 2002), the optimisation version of aiNet.
	 * @details Symbols follow the paper: N initial cells, N_c clones per cell, sigma_s suppression threshold,
	 *          d newcomer fraction, beta decay of the affinity-proportional mutation, N_gen maximum number of
	 *          local-search iterations. Defaults are the paper's experimental values (N = 20, N_c = 10,
	 *          sigma_s = 0.2, d = 40 %, beta = 100, N_gen = 500).
	 *          At least one termination limit must be enabled: maxGenerations or maxEvaluations.
	 * @since 0.6.0
	 */
	class OptAiNetParameters : public TechniqueParameters
	{
	public:
		std::size_t initialCells = 20;        ///< N, cells of the initial population. At least 1.
		std::size_t clones = 10;              ///< N_c, clones per cell and local-search iteration. At least 1.
		double suppressionThreshold = 0.2;    ///< sigma_s, affinity threshold in normalised decision space. Finite, >= 0.
		double newcomerFraction = 0.40;       ///< d, newcomers added after each suppression as a fraction of the memory. In [0, 1].
		double beta = 100.0;                  ///< Decay of the affinity-proportional mutation. Finite and positive.
		double stabilityTolerance = 1e-6;     ///< Local search stops when the average fitness changes by at most this much.
		std::size_t maxGenerations = 500;     ///< N_gen, local-search iterations in total; 0 disables the limit.
		std::size_t maxEvaluations = 0;       ///< Evaluation budget, counted per point; 0 disables it.

		void validate() const override
		{
			if (initialCells == 0 || clones == 0)
				throw std::invalid_argument("OptAiNet: initialCells and clones must be at least 1");
			if (!(suppressionThreshold >= 0.0) || !std::isfinite(suppressionThreshold))
				throw std::invalid_argument("OptAiNet: suppressionThreshold must be finite and non-negative");
			if (!(newcomerFraction >= 0.0 && newcomerFraction <= 1.0))
				throw std::invalid_argument("OptAiNet: newcomerFraction must be in [0, 1]");
			if (!(beta > 0.0) || !std::isfinite(beta))
				throw std::invalid_argument("OptAiNet: beta must be finite and positive");
			if (!(stabilityTolerance >= 0.0) || !std::isfinite(stabilityTolerance))
				throw std::invalid_argument("OptAiNet: stabilityTolerance must be finite and non-negative");
			if (maxGenerations == 0 && maxEvaluations == 0)
				throw std::invalid_argument("OptAiNet: maxGenerations and maxEvaluations cannot both be zero");
		}

		void validateFor(const Problem& problem) const override
		{
			if (problem.numObjectives() != 1)
				throw std::invalid_argument("OptAiNet: the problem must have exactly one objective");
			validate();
		}
	};

	/**
	 * @brief opt-aiNet: immune network algorithm for multimodal (and single-objective) optimisation.
	 * @details Each iteration clones every cell, mutates the clones with amplitude (1/beta) exp(-f*), where f* is the
	 *          normalised fitness, and replaces each cell by its best clone or by itself. When the average fitness
	 *          stabilises, the cells are suppressed: cells closer than sigma_s are merged, keeping the fittest. The
	 *          memory is then completed with random newcomers. The run stops when the memory size does not change
	 *          between two suppressions, or when a limit is reached. The result is the final memory: one cell per
	 *          located optimum.
	 *
	 *          Choices the paper leaves open, or deviations from it:
	 *          - Mutation and affinity are computed in the normalised box [0,1]^n, so the amplitude does not depend on
	 *            the scale of the variables. The paper works directly in the variables.
	 *          - Constraints are handled with feasibility rules (feasible before infeasible, then lower violation, then
	 *            lower cost), not with a penalty. Infeasible cells are not kept in the memory.
	 *          - A clone that leaves the box is discarded without being evaluated, as the paper prescribes.
	 *          - The stability test uses the average fitness of the feasible cells, with tolerance stabilityTolerance.
	 *          - maxGenerations counts local-search iterations over the whole run.
	 *          - The result lists every memory cell as a solution: Result::pareto holds all their indices, because a
	 *            multimodal optimiser returns several optima on purpose. For a single objective, the non-dominated
	 *            set would be the single best cell.
	 *          - The paper's text says that the mutation ratio between the best and the worst cell is about 1/2, but
	 *            Eq. (1), with f* in [0, 1], gives exp(-1) (about 0.37). The equation is followed here.
	 */
	class OptAiNet : public Algorithm
	{
	public:
		/// Parameters of this algorithm. Validated by run() before every execution.
		OptAiNetParameters options;

		const TechniqueParameters& parameters() const override { return options; }

	protected:
		Result execute(const Problem& problem) override;
	};
}
