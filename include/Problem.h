#pragma once
#include "Bounds.h"
#include <cstddef>
#include <functional>
#include <utility>
#include <vector>

namespace AnalysisGenerator
{
	/**
	 * @brief Direction of optimisation for one objective.
	 */
	enum class Sense { Minimize, Maximize };

	/**
	 * @brief Result of evaluating one decision vector.
	 * @details Constraints follow the convention g(x) <= 0 when satisfied. The total
	 *          violation of a point is the sum of UpperBounded(0).violation(g_k(x)), so a NaN constraint is infinitely violated.
	 */
	struct Evaluation
	{
		std::vector<double> objectives;   ///< One value per objective, in the user's sense.
		std::vector<double> constraints;  ///< One value per constraint; <= 0 means satisfied.
		bool failed = false;              ///< Set when the point could not be evaluated (treated as infeasible).
	};

	/**
	 * @brief Problem definition shared by all algorithms (explorers, optimisers, robust design).
	 * @details The evaluation function must be a pure function of its argument: it may be
	 *          called concurrently from several threads when the algorithm runs in parallel.
	 *          It must not throw for points inside the bounds; a point that cannot be evaluated
	 *          should return infinite objectives and a positive constraint value instead.
	 */
	class Problem
	{
	public:
		/// Evaluation function: maps a decision vector to its Evaluation.
		using Function = std::function<Evaluation(const std::vector<double>&)>;

		/**
		 * @param bounds        Lower and upper bound of each decision variable.
		 * @param senses        Optimisation direction of each objective.
		 * @param numConstraints Number of constraints returned by the evaluation function.
		 * @param f             Evaluation function.
		 */
		Problem(std::vector<std::pair<double, double>> bounds,
		        std::vector<Sense> senses,
		        std::size_t numConstraints,
		        Function f);

		/// Lower and upper bound of each decision variable, as given to the constructor.
		const std::vector<std::pair<double, double>>& bounds() const { return bounds_; }
		/// Optimisation direction of each objective.
		const std::vector<Sense>& senses() const { return senses_; }
		/// Number of decision variables.
		std::size_t numVariables() const { return bounds_.size(); }
		/// Number of objectives.
		std::size_t numObjectives() const { return senses_.size(); }
		/// Number of constraints.
		std::size_t numConstraints() const { return numConstraints_; }

		/// Admissible range of each decision variable, as DoubleBounded objects.
		const std::vector<DoubleBounded>& variableBounds() const { return variableBounds_; }

		/// True when x has numVariables() entries and each one satisfies its DoubleBounded.
		bool withinBounds(const std::vector<double>& x) const;

		/// Evaluates one point. Throws std::invalid_argument if the dimension is wrong.
		Evaluation evaluate(const std::vector<double>& x) const;

	private:
		std::vector<std::pair<double, double>> bounds_;
		std::vector<DoubleBounded> variableBounds_;
		std::vector<Sense> senses_;
		std::size_t numConstraints_;
		Function f_;
	};

	/**
	 * @brief Total constraint violation of a vector of constraint values (0 when all are satisfied).
	 */
	double totalViolation(const std::vector<double>& constraints);
	double violationOf(const Evaluation& e);

	/**
	 * @brief Worst possible evaluation of a point that could not be evaluated.
	 * @details Objectives are +infinity when minimised and -infinity when maximised, constraints are 1
	 *          (violated) and failed is set. Used by every batch executor for the same purpose.
	 */
	Evaluation failedEvaluation(const Problem& problem);

	/**
	 * @brief Evaluates @p x, turning any exception or NaN objective into failedEvaluation().
	 * @details Points with the wrong dimension are also reported as failed, not thrown.
	 */
	Evaluation evaluateOrFail(const Problem& problem, const std::vector<double>& x);
}
