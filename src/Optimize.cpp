/** @file Optimize.cpp  @brief Implementation of optimize(): installs an optional executor, then runs the algorithm. */
#include "Optimize.h"

namespace AnalysisGenerator
{
	Result optimize(const Problem& problem,
	                Algorithm& algorithm,
	                std::shared_ptr<BatchExecutor> executor)
	{
		// The executor is installed before run(), so it stays set if run() throws.
		if (executor)
			algorithm.setExecutor(std::move(executor));
		return algorithm.run(problem);
	}
}
