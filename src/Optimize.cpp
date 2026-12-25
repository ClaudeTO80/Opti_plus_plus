#include "Optimize.h"

namespace AnalysisGenerator
{
	Result optimize(const Problem& problem,
	                Algorithm& algorithm,
	                std::shared_ptr<BatchExecutor> executor)
	{
		if (executor)
			algorithm.setExecutor(std::move(executor));
		return algorithm.run(problem);
	}
}
