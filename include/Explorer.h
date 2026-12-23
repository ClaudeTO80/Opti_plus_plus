#pragma once
#include <cstddef>
#include "Algorithm.h"

namespace AnalysisGenerator
{
	/**
	 * @brief One-shot exploration of the design space with a sampling plan (DOE).
	 * @details Builds the design with the existing generators (FullFactorial, LatinHypercube),
	 *          evaluates every point and reports the Pareto front of the design.
	 */
	class Explorer : public Algorithm
	{
	public:
		enum class Method { FullFactorial, LatinHypercube };

		/**
		 * @param method FullFactorial or LatinHypercube.
		 * @param size   Levels per variable (FullFactorial) or number of samples (LatinHypercube).
		 */
		Explorer(Method method, std::size_t size);

		Result run(const Problem& problem) override;

	private:
		Method method_;
		std::size_t size_;
	};
}
