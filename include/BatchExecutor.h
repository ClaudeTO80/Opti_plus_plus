#pragma once
#include <vector>
#include "Problem.h"

namespace AnalysisGenerator
{
	/**
	 * @brief Strategy that evaluates a batch of decision vectors on behalf of an Algorithm.
	 * @details Installed with Algorithm::setExecutor(). When an executor is set it takes precedence
	 *          over the thread pool (Algorithm::setThreads is then ignored).
	 *          Contract:
	 *          - one Evaluation per input point, in the same order;
	 *          - a point that cannot be evaluated is returned with failed == true, it is not an error;
	 *          - an exception is thrown only when the executor itself cannot work (e.g. no worker program),
	 *            and it propagates out of Algorithm::run().
	 *          Not required to be thread-safe: Algorithm does not call it concurrently.
	 */
	class BatchExecutor
	{
	public:
		virtual ~BatchExecutor() = default;

		/**
		 * @brief Evaluates @p xs with @p problem.
		 * @param problem The problem whose evaluation function must be used.
		 * @param xs      Decision vectors, each with problem.numVariables() entries.
		 * @return One Evaluation per point of @p xs, in the same order.
		 */
		virtual std::vector<Evaluation> evaluate(const Problem& problem,
		                                         const std::vector<std::vector<double>>& xs) = 0;
	};
}
