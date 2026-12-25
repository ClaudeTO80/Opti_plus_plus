#pragma once
#include <cstddef>
#include <vector>

namespace AnalysisGenerator
{
	/**
	 * @brief Pareto dominance and sorting helpers.
	 * @details All functions take objective vectors already converted to minimisation form
	 *          (see Algorithm::toMinimisation) and the total constraint violation of each point
	 *          (0 means feasible).
	 */
	namespace Pareto
	{
		/**
		 * @brief Pareto dominance between two minimisation vectors.
		 * @return true if a is no worse than b in every component and strictly better in one.
		 */
		bool dominates(const std::vector<double>& a, const std::vector<double>& b);

		/**
		 * @brief Constrained dominance (Deb, 2002).
		 * @details A feasible point dominates an infeasible one; between two infeasible points the
		 *          one with smaller violation dominates; between two feasible points Pareto
		 *          dominance decides.
		 */
		bool constrainedDominates(const std::vector<double>& fa, double violA,
		                          const std::vector<double>& fb, double violB);

		/**
		 * @brief Fast non-dominated sort (Deb, 2002). Each pair is compared once.
		 * @return Fronts, front 0 first. Every index appears in exactly one front.
		 */
		std::vector<std::vector<std::size_t>> nonDominatedSort(
			const std::vector<std::vector<double>>& f,
			const std::vector<double>& violation);

		/**
		 * @brief Crowding distance of the points of one front.
		 * @return One value per element of @p front, in the same order. Boundary points get infinity.
		 */
		std::vector<double> crowdingDistance(
			const std::vector<std::vector<double>>& f,
			const std::vector<std::size_t>& front);

		/**
		 * @brief Crowding metric of AMGA (Tiwari, Koch, Fadel and Deb, GECCO 2008).
		 * @details Like crowdingDistance(), but each interior point of a front adds the product
		 *          l_k * r_k of its normalised gaps to the neighbours in each objective, instead of
		 *          their sum. Boundary points get infinity. Among points with identical objective
		 *          vectors, all copies but one are removed before the computation and get zero.
		 * @return One value per element of @p front, in the same order.
		 */
		std::vector<double> amgaCrowdingDistance(
			const std::vector<std::vector<double>>& f,
			const std::vector<std::size_t>& front);
	}
}
