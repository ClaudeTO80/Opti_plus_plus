#pragma once
#include <cmath>
#include <cstddef>
#include <random>
#include <stdexcept>
#include <utility>
#include <vector>
#include "Algorithm.h"
#include "TechniqueParameters.h"

namespace AnalysisGenerator
{
	/**
	 * @brief Parameters of the Vector Artificial Immune System (VAIS, Freschi and Repetto).
	 * @details Symbols follow the paper: N cells, N_clones, N_in inner iterations, N_out outer iterations,
	 *          N_memory memory size, beta the maximum mutation amplitude. Defaults are the values used in the
	 *          paper's experiments: 100 cells, 4 clones, 5 inner iterations, beta 0.05, 20% newcomers.
	 *          At least one termination limit must be enabled: outerIterations or maxEvaluations.
	 * @since 0.6.0
	 */
	class VaisParameters : public TechniqueParameters
	{
	public:
		std::size_t populationSize = 100;     ///< N, cells of the population. At least 1.
		std::size_t clones = 4;               ///< N_clones, mutated copies per cell and inner iteration. At least 1.
		std::size_t innerIterations = 5;      ///< N_in, clone and selection rounds per outer iteration. At least 1.
		std::size_t outerIterations = 100;    ///< N_out, affinity and renewal rounds; 0 disables the limit.
		std::size_t memorySize = 100;         ///< N_memory, capacity of the memory of non-dominated cells. At least 1.
		std::size_t maxEvaluations = 0;       ///< Evaluation budget, counted per point; 0 disables it.
		double beta = 0.05;                   ///< Maximum mutation amplitude, positive and finite.
		double newcomerFraction = 0.20;       ///< Minimum fraction of random newcomers in each population, in [0, 1].
		std::size_t maxRepairIterations = 64; ///< Bisection steps used to restore the feasibility of a mutated clone.

		void validate() const override
		{
			if (populationSize == 0)
				throw std::invalid_argument("Vais: populationSize must be at least 1");
			if (clones == 0 || innerIterations == 0 || memorySize == 0 || maxRepairIterations == 0)
				throw std::invalid_argument("Vais: clones, innerIterations, memorySize and maxRepairIterations must be at least 1");
			if (outerIterations == 0 && maxEvaluations == 0)
				throw std::invalid_argument("Vais: outerIterations and maxEvaluations cannot both be zero");
			if (!(beta > 0.0) || !std::isfinite(beta))
				throw std::invalid_argument("Vais: beta must be finite and positive");
			if (!(newcomerFraction >= 0.0 && newcomerFraction <= 1.0))
				throw std::invalid_argument("Vais: newcomerFraction must be in [0, 1]");
		}
	};

	/// Operators of VAIS, usable on their own. Decision vectors are in physical units.
	namespace VaisOperators
	{
		/// Result of the Simple Strength Approach fitness assignment.
		struct SisaResult
		{
			std::vector<double> fitness;                 ///< One value per point; lower is better.
			std::vector<std::size_t> dominationCounts;   ///< Number of points that dominate each point.
			std::vector<std::size_t> dominatedCounts;    ///< Number of points each point dominates.
			/// Number of non-dominated points.
			std::size_t nondominatedCount = 0;
			/// Number of dominated points.
			std::size_t dominatedCount = 0;
		};

		/**
		 * @brief Simple Strength Approach (Freschi and Repetto).
		 * @details A non-dominated point i gets N_i / (1 + N_dom), where N_i is the number of points it dominates
		 *          and N_dom the number of dominated points. A dominated point j gets the number of points that
		 *          dominate it. The text of the paper is followed here; its Eq. (8) is written differently.
		 * @param fMin Objective vectors in minimisation form.
		 */
		SisaResult sisaFitness(const std::vector<std::vector<double>>& fMin);

		/// Maps a fitness from [fMin, fMax] to [0, 1]. A degenerate interval maps to 0.
		double normalisedFitness(double fitness, double fMin, double fMax);

		/// Mutation amplitude alpha = beta * exp(-f*), with f* the normalised fitness in [0, 1].
		double mutationAmplitude(double beta, double normalisedFitness);

		/// Vector of independent standard normal numbers.
		std::vector<double> gaussianStep(std::size_t dimension, std::mt19937_64& rng);

		/**
		 * @brief Moves @p x along @p direction by @p alpha in normalised units.
		 * @details Each component moves by alpha * (ub - lb) * direction[i]. The result is not clamped to the bounds:
		 *          feasibility is restored by the caller (bisection of the amplitude in Vais).
		 */
		std::vector<double> displace(const std::vector<double>& x,
		                             const std::vector<std::pair<double, double>>& bounds,
		                             const std::vector<double>& direction, double alpha);

		/**
		 * @brief Clonal selection: index of the lowest-fitness candidate among the parent and its clones.
		 * @return 0 for the parent, i + 1 for clones[i]. The parent wins ties.
		 * @throws std::invalid_argument if a fitness is not finite.
		 */
		std::size_t selectBestClone(double parentFitness, const std::vector<double>& cloneFitness);
	}

	/**
	 * @brief VAIS: multi-objective clonal selection algorithm (Freschi and Repetto).
	 * @details Each cell is cloned N_clones times and mutated with amplitude beta * exp(-f*) (f* normalised
	 *          SiSA fitness of the cell). Infeasible clones are repaired by bisection of the amplitude, or discarded.
	 *          The lowest-fitness candidate replaces each cell. Non-dominated cells go to a memory with affinity
	 *          suppression (threshold sqrt(m) / N_memory in normalised objective space). The next population is
	 *          the memory plus random newcomers.
	 *          Choices the paper leaves open: the suppression keeps the cell with the lower fitness (the convention
	 *          of clonal selection); the memory members kept when it is larger than the population are the
	 *          lowest-fitness ones; repair stops at the best feasible amplitude found.
	 */
	class Vais : public Algorithm
	{
	public:
		/// Parameters of this algorithm. Validated by run() before every execution.
		VaisParameters options;

		const TechniqueParameters& parameters() const override { return options; }

	protected:
		Result execute(const Problem& problem) override;
	};
}
