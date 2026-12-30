#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

#include "Algorithm.h"
#include "TechniqueParameters.h"

namespace AnalysisGenerator
{
	/**
	 * @brief Design of the initial screening points.
	 * @details LatinHypercube is the plain Latin hypercube. Ulhs decorrelates it (see ulhs()). ImanConover
	 *          gives it the correlation matrix SdiParameters::screeningCorrelation (see imanConover()).
	 *          Both correlated designs keep the strata of the Latin hypercube in every variable.
	 */
	enum class ScreeningDesign { LatinHypercube, Ulhs, ImanConover };

	/**
	 * @brief Parameters of the Stochastic Design Improvement technique.
	 * @details The search moves a cloud of samples towards a target vector of objective values. Each iteration
	 *          draws batchSize normal perturbations around the current centre and moves the centre to the
	 *          feasible sample closest to the target. One step, a fraction of each variable's range, is
	 *          adapted with the 1/5 rule.
	 * @since 0.1.0.0
	 */
	class SdiParameters : public TechniqueParameters
	{
	public:
		SdiParameters() = default;

		/**
		 * @param target Target value of each objective, in the user's units. One entry per objective.
		 */
		explicit SdiParameters(std::vector<double> target) : target(std::move(target)) {}

		std::vector<double> target;           ///< Target value of each objective (user units). Size = numObjectives.
		std::size_t initialSamples = 100;     ///< Latin hypercube points of the initial screening. At least 2.
		std::size_t batchSize = 16;           ///< Evaluations per iteration. At least 2.
		std::size_t iterations = 6;           ///< Maximum number of iterations after the screening. Zero is allowed.
		double initialStep = 0.1;             ///< Initial step as a fraction of each variable's range, in (0, 1].
		double stagnationThreshold = 0.05;    ///< Improving-feasible fraction below which a batch counts as stagnant, in [0, 1].
		std::size_t stagnantBatchesToStop = 2; ///< Consecutive stagnant batches that stop the search early. At least 1.
		bool adaptStep = true;                ///< Apply the 1/5 rule to the step. False keeps the step fixed, as in the SDI paper.
		ScreeningDesign screening = ScreeningDesign::LatinHypercube; ///< Design of the initial screening points.
		/// Target correlation of the screening points, used by ScreeningDesign::ImanConover only.
		/// Square, one row per variable, unit diagonal, symmetric, positive definite.
		std::vector<std::vector<double>> screeningCorrelation;

		void validate() const override;
		void validateFor(const Problem& problem) const override;
	};

	/**
	 * @brief Summary of a verification run around a point: statistics of each objective over the sampled points.
	 * @details A point is counted as failed when its evaluation failed (exception or NaN). Statistics use the
	 *          points that are not failed, whether feasible or not; infeasible ones are counted separately.
	 *          The coefficient of variation is NaN when the mean is zero or fewer than two points are usable.
	 */
	struct VerificationResult
	{
		std::vector<double> mean;   ///< Mean of each objective.
		std::vector<double> stddev; ///< Sample standard deviation (n - 1) of each objective.
		std::vector<double> cov;    ///< Coefficient of variation stddev / |mean| of each objective.
		std::size_t samples = 0;    ///< Number of points evaluated.
		std::size_t failed = 0;     ///< Points whose evaluation failed.
		std::size_t infeasible = 0; ///< Points that are not failed but violate a constraint.
	};

	/**
	 * @brief Stochastic Design Improvement (SDI): target-seeking search with a cloud of normal perturbations.
	 * @details Steps of execute():
	 *          1. Latin hypercube screening of the bounds (initialSamples points).
	 *          2. Scale of each objective: standard deviation of the successful screening points, so the
	 *             distance to the target is dimensionless. Scale 1 when the spread is zero or undefined.
	 *          3. Centre: the feasible successful point closest to the target. When no point is feasible,
	 *             the successful point with the smallest total violation.
	 *          4. For each iteration: batchSize normal perturbations of the centre, clipped to the bounds,
	 *             evaluated as one batch. The centre moves to the best successful sample of the batch under
	 *             the ordering of step 3, when that sample is better than the centre. The step is multiplied
	 *             by 1.15 when more than 25% of the batch improves and by 0.80 when less than 15% does (1/5 rule).
	 *             With adaptStep false the step stays at initialStep, as in the SDI paper.
	 *          5. The search stops after iterations iterations, or early when stagnantBatchesToStop
	 *             consecutive batches have an improving-feasible fraction below stagnationThreshold.
	 *          SDI is a local, regional improvement method: it does not guarantee a global optimum on
	 *          multimodal problems.
	 *
	 *          Result contains every evaluated point, screening and iterations included, in evaluation order.
	 */
	class Sdi : public Algorithm
	{
	public:
		/**
		 * @param params Parameters of the technique. Validated by run() before every execution.
		 */
		explicit Sdi(SdiParameters params);

		/// Parameters of the technique. Validated by run() before every execution.
		SdiParameters options;

		const TechniqueParameters& parameters() const override { return options; }

		/// True when the last run() stopped early because of stagnation.
		bool stagnated() const noexcept { return stagnated_; }

		/// Number of failed evaluations (exception or NaN) in the last run(), screening included.
		std::size_t failedEvaluations() const noexcept { return failed_; }

		/// Step (fraction of each variable's range) at the end of the last run(). Equals initialStep when adaptStep is false.
		double finalStep() const noexcept { return finalStep_; }

		/**
		 * @brief Verification around a point, as in the SDI paper: n normal perturbations of the point,
		 *        evaluated as one batch, with the statistics of each objective.
		 * @details Perturbations have standard deviation relativeStep times each variable's range, clipped to
		 *          the bounds. Failed points are counted in the result, not dropped silently.
		 * @param problem Problem to evaluate.
		 * @param centre Point to verify: one value per variable, inside the bounds.
		 * @param samples Number of points, at least 2. The paper suggests 50 to 100.
		 * @param relativeStep Standard deviation of the perturbation as a fraction of the range, in (0, 1].
		 * @param seed Seed of the perturbations: the same seed gives the same points.
		 * @throws std::invalid_argument on invalid arguments.
		 */
		VerificationResult verify(const Problem& problem, const std::vector<double>& centre,
		                          std::size_t samples = 100, double relativeStep = 0.01, std::uint32_t seed = 1);

		/**
		 * @brief Target estimate from a result, typically the screening of a run with iterations = 0.
		 * @details For each objective, the q-quantile of the points that are not failed, with linear interpolation
		 *          between order statistics. NaN for an objective with no usable point.
		 * @param result Result to summarise.
		 * @param q Quantile in [0, 1]: 0.5 gives the median.
		 * @return One value per objective.
		 * @throws std::invalid_argument if q is outside [0, 1].
		 */
		static std::vector<double> targetQuantiles(const Result& result, double q);

		/**
		 * @brief Spearman rank correlation between every decision variable and every objective.
		 * @details Built from the points of @p result whose objectives are all finite. Entry
		 *          (i, j) is the correlation of variable i with objective j; NaN where it is undefined
		 *          (a constant variable or objective).
		 * @return Matrix as a vector of rows: numVariables rows of numObjectives entries.
		 */
		static std::vector<std::vector<double>> spearmanMap(const Result& result);

		/**
		 * @brief Partial rank correlation coefficient (PRCC) between every decision variable and every objective.
		 * @details Computed from the inverse of the rank correlation matrix of the variables and objectives
		 *          together, so each entry measures the effect of one variable on one objective with the
		 *          others held fixed in rank. NaN where undefined or where the correlation matrix is singular.
		 * @return Matrix as a vector of rows: numVariables rows of numObjectives entries.
		 */
		static std::vector<std::vector<double>> prccMap(const Result& result);

	protected:
		Result execute(const Problem& problem) override;

	private:
		bool stagnated_ = false;
		std::size_t failed_ = 0;
		double finalStep_ = 0.0;
	};
}
