#pragma once
#include <cmath>
#include <cstddef>
#include <memory>
#include <stdexcept>
#include <utility>
#include <vector>
#include "Algorithm.h"
#include "TechniqueParameters.h"

namespace AnalysisGenerator
{
	/**
	 * @brief Parameters of the robust design technique.
	 * @details Standard deviation of the perturbation of each decision variable, and number of perturbations
	 *          per solution. validate() checks the values alone; validateFor() also checks that there is exactly
	 *          one standard deviation per decision variable of the problem.
	 * @since 0.1.0.0
	 */
	class RobustDesignParameters : public TechniqueParameters
	{
	public:
		RobustDesignParameters() = default;

		/**
		 * @param sigma   Standard deviation of each decision variable.
		 * @param samples Number of perturbations per solution.
		 */
		RobustDesignParameters(std::vector<double> sigma, std::size_t samples)
			: sigma(std::move(sigma)), samples(samples) {}

		std::vector<double> sigma;      ///< Standard deviation of each decision variable, non-negative and finite.
		std::size_t samples = 10;       ///< Number of perturbations per solution. At least 2.

		void validate() const override
		{
			if (samples < 2)
				throw std::invalid_argument("RobustDesign: at least 2 perturbations are required");
			for (double s : sigma)
				if (!(s >= 0.0) || !std::isfinite(s))
					throw std::invalid_argument("RobustDesign: sigma must be finite and non-negative");
		}

		void validateFor(const Problem& problem) const override
		{
			validate();
			if (sigma.size() != problem.numVariables())
				throw std::invalid_argument("RobustDesign: sigma must have one entry per variable");
		}
	};

	/**
	 * @brief Robust design: evaluates each solution of a base algorithm under random perturbations.
	 * @details For every point of the base result (its Pareto front when available, otherwise all
	 *          points) the decision vector is perturbed with normal noise of standard deviation
	 *          sigma, clipped to the bounds. The result reports, per point, the mean and the
	 *          standard deviation of each objective over the perturbations. The Pareto front is
	 *          computed on the means.
	 *          A perturbation fails when it is marked failed or has a non-finite objective. A point
	 *          with at least one failed perturbation is not robust: its violation is +infinity, so it
	 *          is never in the Pareto front. Mean and spread then use the successful perturbations;
	 *          with fewer than two successes the mean is the worst value and the spread is +infinity.
	 */
	class RobustDesignAlgorithm : public Algorithm
	{
	public:
		/**
		 * @param base    Algorithm that produces the nominal solutions (explorer or optimiser). Its own
		 *                parameters are validated when it runs.
		 * @param params  Parameters of the robust design.
		 * @throws std::invalid_argument if @p base is null or @p params is not valid (samples below 2,
		 *         or a negative or non-finite sigma). The number of sigma entries is checked by run().
		 */
		RobustDesignAlgorithm(std::shared_ptr<Algorithm> base, RobustDesignParameters params);

		/**
		 * @param base    Algorithm that produces the nominal solutions (explorer or optimiser).
		 * @param sigma   Standard deviation of each decision variable (same size as the variables).
		 * @param samples Number of perturbations per solution (at least 2).
		 */
		RobustDesignAlgorithm(std::shared_ptr<Algorithm> base, std::vector<double> sigma, std::size_t samples);

		/// Parameters of the robust design. Validated by run() before every execution.
		RobustDesignParameters options;

		const TechniqueParameters& parameters() const override { return options; }

	protected:
		Result execute(const Problem& problem) override;

	private:
		std::shared_ptr<Algorithm> base_;
	};
}
