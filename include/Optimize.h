#pragma once

#include <memory>
#include "Algorithm.h"
#include "BatchExecutor.h"
#include "Problem.h"

namespace AnalysisGenerator
{
	/**
	 * @brief Runs an algorithm on a problem: the single entry point of the library.
	 * @details Equivalent to algorithm.run(problem), with an optional executor for the batches:
	 *          - if @p executor is not null it is installed on @p algorithm with Algorithm::setExecutor(),
	 *            and it evaluates every batch (e.g. in worker processes);
	 *          - if it is null, the executor already set on @p algorithm (if any) is kept, otherwise the
	 *            batches are evaluated in process, with Algorithm::setThreads().
	 *          The executor is not reset on return, so a later call without an executor reuses it.
	 *
	 *          Example (serial, NSGA-II):
	 *          @code
	 *          Problem problem(bounds, { Sense::Minimize, Sense::Minimize }, 0, evaluate);
	 *          Nsga2 nsga2;
	 *          nsga2.options.populationSize = 100;
	 *          nsga2.options.generations = 200;
	 *          Result result = optimize(problem, nsga2);
	 *          @endcode
	 *
	 * @param problem   Problem to solve.
	 * @param algorithm Explorer, Optimizer (e.g. Nsga2), RobustDesignAlgorithm, Amga, Vais, ...
	 * @param executor  Strategy that evaluates the batches, or nullptr to keep the current one.
	 * @return The Result produced by algorithm.run(problem).
	 * @throws std::invalid_argument if the parameters of @p algorithm are not valid for @p problem.
	 *         No point is evaluated in that case.
	 */
	Result optimize(const Problem& problem,
	                Algorithm& algorithm,
	                std::shared_ptr<BatchExecutor> executor = nullptr);
}
