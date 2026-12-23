#pragma once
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
	 *          violation of a point is the sum of max(0, g_k(x)).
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

		const std::vector<std::pair<double, double>>& bounds() const { return bounds_; }
		const std::vector<Sense>& senses() const { return senses_; }
		std::size_t numVariables() const { return bounds_.size(); }
		std::size_t numObjectives() const { return senses_.size(); }
		std::size_t numConstraints() const { return numConstraints_; }

		/// Evaluates one point. Throws std::invalid_argument if the dimension is wrong.
		Evaluation evaluate(const std::vector<double>& x) const;

	private:
		std::vector<std::pair<double, double>> bounds_;
		std::vector<Sense> senses_;
		std::size_t numConstraints_;
		Function f_;
	};

	/**
	 * @brief Total constraint violation of an evaluation (0 when feasible, +infinity when failed).
	 */
	double totalViolation(const std::vector<double>& constraints);
	double violationOf(const Evaluation& e);
}
