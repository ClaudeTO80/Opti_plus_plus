#pragma once
#include <cstddef>
#include <memory>
#include <vector>
#include "Algorithm.h"

namespace AnalysisGenerator
{
	/**
	 * @brief Robust design: evaluates each solution of a base algorithm under random perturbations.
	 * @details For every point of the base result (its Pareto front when available, otherwise all
	 *          points) the decision vector is perturbed with normal noise of standard deviation
	 *          sigma, clipped to the bounds. The result reports, per point, the mean and the
	 *          standard deviation of each objective over the perturbations. The Pareto front is
	 *          computed on the means.
	 */
	class RobustDesignAlgorithm : public Algorithm
	{
	public:
		/**
		 * @param base    Algorithm that produces the nominal solutions (explorer or optimiser).
		 * @param sigma   Standard deviation of each decision variable (same size as the variables).
		 * @param samples Number of perturbations per solution (at least 2).
		 */
		RobustDesignAlgorithm(std::shared_ptr<Algorithm> base, std::vector<double> sigma, std::size_t samples);

		Result run(const Problem& problem) override;

	private:
		std::shared_ptr<Algorithm> base_;
		std::vector<double> sigma_;
		std::size_t samples_;
	};
}
