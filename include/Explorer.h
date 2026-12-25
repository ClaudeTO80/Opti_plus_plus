#pragma once
#include <cstddef>
#include <stdexcept>
#include "Algorithm.h"
#include "TechniqueParameters.h"

namespace AnalysisGenerator
{
	/**
	 * @brief Parameters of the Explorer technique.
	 * @details Selects the sampling plan and its size. Validation requires at least one level or sample.
	 * @since 0.1.0.0
	 */
	class ExplorerParameters : public TechniqueParameters
	{
	public:
		/// Sampling plan.
		enum class Method { FullFactorial, LatinHypercube };

		ExplorerParameters() = default;

		/**
		 * @param method FullFactorial or LatinHypercube.
		 * @param size   Levels per variable (FullFactorial) or number of samples (LatinHypercube).
		 */
		ExplorerParameters(Method method, std::size_t size) : method(method), size(size) {}

		Method method = Method::FullFactorial;  ///< Sampling plan.
		std::size_t size = 10;                  ///< Levels per variable (FullFactorial) or number of samples (LatinHypercube).

		void validate() const override
		{
			if (size == 0)
				throw std::invalid_argument("Explorer: size must be at least 1");
		}
	};

	/**
	 * @brief One-shot exploration of the design space with a sampling plan (DOE).
	 * @details Builds the design with the existing generators (FullFactorial, LatinHypercube),
	 *          evaluates every point and reports the Pareto front of the design.
	 */
	class Explorer : public Algorithm
	{
	public:
		/// Sampling plan. Same type as ExplorerParameters::Method.
		using Method = ExplorerParameters::Method;

		/**
		 * @param method FullFactorial or LatinHypercube.
		 * @param size   Levels per variable (FullFactorial) or number of samples (LatinHypercube).
		 * @throws std::invalid_argument if @p size is zero.
		 */
		Explorer(Method method, std::size_t size);

		/**
		 * @param params Parameter set of the explorer.
		 * @throws std::invalid_argument if @p params is not valid.
		 */
		explicit Explorer(const ExplorerParameters& params);

		/// Parameters of this explorer. Validated by run() before every execution.
		ExplorerParameters options;

		const TechniqueParameters& parameters() const override { return options; }

	protected:
		Result execute(const Problem& problem) override;
	};
}
