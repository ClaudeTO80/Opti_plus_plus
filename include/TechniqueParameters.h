#pragma once

namespace AnalysisGenerator
{
	class Problem;

	/**
	 * @brief Base class of the parameter sets of every technique (explorers, optimisers, robust design).
	 * @details A technique owns a derived parameter set that holds the values controlling it (sample sizes,
	 *          evolutionary operators, perturbation sizes). Validation has two steps:
	 *          - validate() checks the values that do not depend on the problem;
	 *          - validateFor() also checks them against a problem (e.g. one standard deviation per variable).
	 *          Algorithm::run() calls validateFor() before every execution, so invalid values are reported
	 *          before any point is evaluated. Invalid values raise std::invalid_argument whose message names
	 *          the offending parameter.
	 * @since 0.1.0.0
	 */
	class TechniqueParameters
	{
	public:
		virtual ~TechniqueParameters() = default;

		/**
		 * @brief Checks the values that do not depend on the problem.
		 * @throws std::invalid_argument if a value is out of range.
		 */
		virtual void validate() const = 0;

		/**
		 * @brief Checks the values against @p problem. The default implementation only calls validate().
		 * @throws std::invalid_argument if a value is out of range for the problem.
		 */
		virtual void validateFor(const Problem& problem) const { (void)problem; validate(); }
	};
}
