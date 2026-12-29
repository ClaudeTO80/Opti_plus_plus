/**
 * @file ArchiveSupport.h
 * @brief Point records and archive helpers shared by the archive-based algorithms (AMGA, VAIS).
 */
#pragma once
#include <cstddef>
#include <vector>
#include "Algorithm.h"
#include "Problem.h"

namespace AnalysisGenerator
{
	namespace Detail
	{
		/**
		 * @brief A point evaluated by an archive-based algorithm (AMGA, VAIS).
		 * @details Private to the library. Decision vectors are in physical units, objectives are kept
		 *          in the user's sense (f) and in minimisation form (fMin).
		 */
		struct EvaluatedPoint
		{
			std::vector<double> x;     ///< Decision vector, physical units.
			std::vector<double> f;     ///< Objective values, user sense.
			std::vector<double> fMin;  ///< Objective values, minimisation sense.
			double violation = 0.0;    ///< Total constraint violation; 0 means feasible.
			double fitness = 0.0;      ///< Fitness assigned by the population the point belongs to (VAIS only).
		};

		/**
		 * @brief Builds the EvaluatedPoint of a point and its evaluation.
		 * @details A point with a non-finite objective is infeasible: the distance metrics need finite values.
		 */
		EvaluatedPoint makeEvaluatedPoint(const Problem& problem, std::vector<double> x, const Evaluation& e);

		/// Column-wise min-max normalisation to [0, 1]. A constant column becomes 0.
		std::vector<std::vector<double>> minMaxNormalised(const std::vector<std::vector<double>>& rows);

		/**
		 * @brief Iterative nearest-neighbour pruning (AMGA, after Kukkonen and Deb).
		 * @details Repeatedly removes one point of the closest pair in normalised space until @p target points remain.
		 *          When @p protectExtremes is set, the points that hold the worst value of some column are removed last.
		 * @param raw            Coordinates of each point, not normalised.
		 * @param target         Number of points to keep.
		 * @param protectExtremes Whether the extreme points are protected (objective space pruning).
		 * @return Indices of the kept points, in increasing order.
		 */
		std::vector<std::size_t> nearestNeighbourPrune(const std::vector<std::vector<double>>& raw,
		                                               std::size_t target, bool protectExtremes);

		/**
		 * @brief Merges the feasible candidates into a non-dominated archive of bounded size.
		 * @details Fronts are taken in order; the last one that does not fit is pruned in objective space.
		 * @return The new archive, at most @p capacity points.
		 */
		std::vector<EvaluatedPoint> updateArchive(const std::vector<EvaluatedPoint>& archive,
		                                          const std::vector<EvaluatedPoint>& candidates,
		                                          std::size_t capacity);
	}
}
