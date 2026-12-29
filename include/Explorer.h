#pragma once
#include <cmath>
#include <cstddef>
#include <stdexcept>
#include <memory>
#include "Algorithm.h"
#include "DesignStrategy.h"
#include "TechniqueParameters.h"

namespace AnalysisGenerator
{
	/**
	 * @brief Parameters of the Explorer technique.
	 * @details Selects the sampling plan and its size. Validation requires at least one level or sample.
	 *          When a design strategy is set, it replaces method and size: the design is built in coded
	 *          units by the strategy and mapped onto the bounds of the problem.
	 * @since 0.1.0.0
	 */
	class ExplorerParameters : public TechniqueParameters
	{
	public:
		/// Sampling plan.
		/// - FullFactorial: grid of `size` levels per variable.
		/// - LatinHypercube: `size` samples, one per stratum of each variable (seeded by Algorithm::seed()).
		/// - RandomSampling: `size` points drawn uniformly from the box (seeded by Algorithm::seed()).
		///   Requires finite bounds on every variable.
		enum class Method { FullFactorial, LatinHypercube, RandomSampling };

		ExplorerParameters() = default;

		/**
		 * @param method FullFactorial or LatinHypercube.
		 * @param size   Levels per variable (FullFactorial) or number of samples (LatinHypercube).
		 */
		ExplorerParameters(Method method, std::size_t size) : method(method), size(size) {}

		/**
		 * @param strategy     Design strategy, e.g. from recommend() or byName().
		 * @param centrePoints Centre runs appended to the design.
		 */
		ExplorerParameters(std::shared_ptr<const DesignStrategy> strategy, std::size_t centrePoints = 0)
			: strategy(std::move(strategy)), centrePoints(centrePoints) {}

		Method method = Method::FullFactorial;  ///< Sampling plan. Ignored when strategy is set.
		std::size_t size = 10;                  ///< Levels per variable (FullFactorial) or number of samples (LatinHypercube). Ignored when strategy is set.

		/// Design strategy. When set, the design is built by the strategy, and method and size are not used.
		std::shared_ptr<const DesignStrategy> strategy;
		/// Centre runs appended to the strategy's design. Ignored without a strategy.
		std::size_t centrePoints = 0;
		/// Run budget of the strategy's design, centre points included. 0 means no limit. Ignored without a strategy.
		/// A design over budget is rejected before any point is evaluated.
		std::size_t maxRuns = 0;

		void validate() const override
		{
			if (!strategy && size == 0)
				throw std::invalid_argument("Explorer: size must be at least 1");
		}

		/// Random sampling draws uniformly from each variable's interval, so the bounds must be finite.
		/// Only checked without a design strategy, since the strategy does not use the method.
		void validateFor(const Problem& problem) const override
		{
			validate();
			if (strategy || method != Method::RandomSampling)
				return;
			for (const auto& b : problem.bounds())
				if (!std::isfinite(b.first) || !std::isfinite(b.second))
					throw std::invalid_argument("Explorer: RandomSampling requires finite bounds on every variable");
		}
	};

	/**
	 * @brief One-shot exploration of the design space with a sampling plan (DOE).
	 * @details Builds the design with the FullFactorial or LatinHypercube generator, by uniform random
	 *          draws for RandomSampling, or with the design strategy when one is set. Evaluates every
	 *          point and reports the Pareto front of the design.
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
