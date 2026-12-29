#pragma once
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <stdexcept>
#include <vector>
#include "TechniqueParameters.h"

namespace AnalysisGenerator
{
	/// Pheromone update rule of the colony.
	enum class AntColonyVariant
	{
		AntSystem,        ///< Dorigo's Ant System: every ant of the colony deposits.
		AntColonySystem   ///< Ant Colony System: local update on each move, global update by the best-so-far solution.
	};

	/**
	 * @brief Parameters of the ant colony optimisers (Ant System and Ant Colony System).
	 * @details Names follow Dorigo and Stützle. persistence is the rho of Ant System: pheromone is multiplied by
	 *          it at each colony. Validation requires positive counts and values in their ranges.
	 * @since 0.6.0
	 */
	class AntColonyParameters : public TechniqueParameters
	{
	public:
		AntColonyVariant variant = AntColonyVariant::AntSystem;  ///< Update rule.
		std::size_t ants = 20;                ///< Ants per iteration. At least 1.
		std::size_t iterations = 200;         ///< Colonies. At least 1.
		double alpha = 1.0;                   ///< Weight of the pheromone in the transition rule, non-negative.
		double beta = 2.0;                    ///< Weight of the heuristic in the transition rule, non-negative.
		double persistence = 0.5;             ///< Pheromone persistence (rho) per colony, in [0, 1].
		double initialPheromone = 1.0;        ///< Initial pheromone (tau0), positive.
		double depositScale = 1.0;            ///< Deposit scale (Q): a deposit is Q / cost of the depositing solution, positive.
		double q0 = 0.9;                      ///< Probability of greedy choice in Ant Colony System, in [0, 1].
		double localUpdateRate = 0.1;         ///< Local update rate (xi) of Ant Colony System, in [0, 1].
		double globalUpdateRate = 0.1;        ///< Global update rate of Ant Colony System, in [0, 1].
		std::size_t maxSteps = 10000;         ///< Maximum moves of one ant. At least 1.
		std::size_t maxEvaluations = 0;       ///< Budget of complete-solution evaluations; 0 disables it.

		void validate() const override
		{
			if (ants == 0 || iterations == 0 || maxSteps == 0)
				throw std::invalid_argument("AntColony: ants, iterations and maxSteps must be at least 1");
			if (!std::isfinite(alpha) || alpha < 0.0)
				throw std::invalid_argument("AntColony: alpha must be finite and non-negative");
			if (!std::isfinite(beta) || beta < 0.0)
				throw std::invalid_argument("AntColony: beta must be finite and non-negative");
			if (!(persistence >= 0.0 && persistence <= 1.0))
				throw std::invalid_argument("AntColony: persistence must be in [0, 1]");
			if (!(initialPheromone > 0.0) || !std::isfinite(initialPheromone))
				throw std::invalid_argument("AntColony: initialPheromone must be finite and positive");
			if (!(depositScale > 0.0) || !std::isfinite(depositScale))
				throw std::invalid_argument("AntColony: depositScale must be finite and positive");
			if (!(q0 >= 0.0 && q0 <= 1.0))
				throw std::invalid_argument("AntColony: q0 must be in [0, 1]");
			if (!(localUpdateRate >= 0.0 && localUpdateRate <= 1.0))
				throw std::invalid_argument("AntColony: localUpdateRate must be in [0, 1]");
			if (!(globalUpdateRate >= 0.0 && globalUpdateRate <= 1.0))
				throw std::invalid_argument("AntColony: globalUpdateRate must be in [0, 1]");
		}
	};

	/// Index of a component of a constructive problem.
	using AntComponent = std::size_t;
	/// A solution of a constructive problem: a sequence of components.
	using AntSolution = std::vector<AntComponent>;

	/**
	 * @brief Constructive (discrete, sequence-based) problem for the ant colony optimisers.
	 * @details Unlike Problem, the decision is a variable-length sequence of components. The callbacks are:
	 *          feasibleMoves(s) the components that can follow the partial solution s; heuristic(from, to) the
	 *          a-priori attractiveness of a move, which must be finite and positive; isComplete(s); cost(s), a
	 *          positive finite cost to minimise. An exception or a non-positive cost marks the solution as failed,
	 *          as failed points are handled by the continuous algorithms.
	 * @since 0.6.0
	 */
	class ConstructiveProblem
	{
	public:
		/// Moves that can extend a partial solution.
		using MovesFunction = std::function<std::vector<AntComponent>(const AntSolution&)>;
		/// Heuristic desirability of the move from one component to another.
		using HeuristicFunction = std::function<double(AntComponent, AntComponent)>;
		/// Returns true when a solution is complete.
		using CompleteFunction = std::function<bool(const AntSolution&)>;
		/// Cost of a complete solution, to be minimised.
		using CostFunction = std::function<double(const AntSolution&)>;

		/**
		 * @throws std::invalid_argument if componentCount is zero or a callback is empty.
		 */
		ConstructiveProblem(std::size_t componentCount, MovesFunction feasibleMoves, HeuristicFunction heuristic,
		                    CompleteFunction isComplete, CostFunction cost);

		/// Number of components of a complete solution.
		std::size_t componentCount() const noexcept { return componentCount_; }
		/// Moves that can extend the partial solution @p s.
		std::vector<AntComponent> feasibleMoves(const AntSolution& s) const { return feasibleMoves_(s); }
		/// Heuristic value of the move from @p from to @p to.
		double heuristic(AntComponent from, AntComponent to) const { return heuristic_(from, to); }
		/// True when @p s is a complete solution.
		bool isComplete(const AntSolution& s) const { return isComplete_(s); }
		/// Cost of the solution @p s, to be minimised.
		double cost(const AntSolution& s) const { return cost_(s); }

	private:
		std::size_t componentCount_;
		MovesFunction feasibleMoves_;
		HeuristicFunction heuristic_;
		CompleteFunction isComplete_;
		CostFunction cost_;
	};

	/**
	 * @brief Output of AntColony::run().
	 * @details bestCostHistory has one entry per iteration: the best cost found up to that iteration.
	 *          When no complete solution was found, best is empty and bestCost is infinity.
	 */
	struct AntColonyResult
	{
		AntSolution best;                          ///< Best complete solution found.
		/// Cost of the best solution; infinity when no complete solution was found.
		double bestCost = std::numeric_limits<double>::infinity();
		std::vector<double> bestCostHistory;       ///< Best cost after each iteration.
		std::size_t iterations = 0;                ///< Iterations performed.
		std::size_t constructedSolutions = 0;      ///< Complete solutions with a valid cost.
		std::size_t evaluations = 0;               ///< Cost evaluations of complete solutions.
		bool evaluationLimitReached = false;       ///< The evaluation budget stopped the run.
	};

	/**
	 * @brief Ant System and Ant Colony System (Dorigo, Maniezzo, Colorni 1996; Dorigo and Gambardella 1997).
	 * @details The variant is chosen by AntColonyParameters::variant. Each run starts from the seed set by
	 *          setSeed(), so the same seed and problem give the same result.
	 * @since 0.6.0
	 */
	class AntColony
	{
	public:
		AntColony() = default;

		/**
		 * @throws std::invalid_argument if @p params is not valid.
		 */
		explicit AntColony(const AntColonyParameters& params);

		/// Parameters of this optimiser. Validated by run() before every execution.
		AntColonyParameters options;

		/// Seed of the random number generator.
		void setSeed(std::uint32_t seed) { seed_ = seed; }
		/// Seed of the random number generator.
		std::uint32_t seed() const { return seed_; }

		/**
		 * @throws std::invalid_argument if options is not valid.
		 */
		AntColonyResult run(const ConstructiveProblem& problem) const;

	private:
		std::uint32_t seed_{ 1 };
	};
}
