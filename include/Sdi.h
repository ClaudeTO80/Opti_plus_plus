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
	 * @details SDI looks for a design whose objective vector f(x) is close to a target vector t. It follows
	 *          the process of Allen (2006), SAE Technical Paper 2006-01-0392, with the differences listed
	 *          at the end of this section.
	 *
	 *          Distance and ordering. With s_k the scale of objective k (step 2 below), the distance of a
	 *          successful point x from the target is
	 *          \f[ d(x) = \sqrt{ \sum_{k=1}^{m} \left( \frac{f_k(x) - t_k}{s_k} \right)^{2} }, \f]
	 *          and the total violation is v(x) = sum of the positive constraint violations (zero when feasible).
	 *          The ordering key of a successful point is the pair (0, d(x)) when v(x) = 0 and (1, v(x)) otherwise,
	 *          compared lexicographically: every feasible point precedes every infeasible one. Smaller is better.
	 *
	 *          Steps of execute():
	 *          1. Screening: initialSamples points of the bounds, from a Latin hypercube (or a correlated
	 *             variant, see ScreeningDesign).
	 *          2. Scale: s_k is the standard deviation of objective k over the successful screening points;
	 *             s_k = 1 when that value is zero or not finite.
	 *          3. Centre c: the successful screening point with the smallest key. When no screening point
	 *             is successful, execute() returns the screening points only and an empty Pareto front.
	 *          4. Iteration: draw batchSize points x_i = clip(c + sigma (u - l) z_i, l, u), with z_i a vector
	 *             of independent standard normal values, l and u the bounds, and sigma the step (a fraction of
	 *             each variable's range, shared by all variables). Evaluate the batch as one unit. Let p be
	 *             the fraction of the batch that is successful, feasible, and has a key smaller than the
	 *             centre's key. The centre moves to the best successful point of the batch when its key is
	 *             smaller than the centre's key.
	 *          5. Step (1/5 rule, adaptStep): sigma <- 1.15 sigma when p > 0.25, sigma <- 0.80 sigma when
	 *             p < 0.15, unchanged otherwise. The band 0.15 to 0.25 brackets the classical success rate
	 *             of 1/5 = 0.20. With adaptStep false, sigma stays at initialStep, as in the paper.
	 *          6. Stop after iterations iterations; or early when stagnantBatchesToStop consecutive batches
	 *             have p < stagnationThreshold; or when sigma falls below 1e-12.
	 *
	 *          Batch size. The paper states that for n independent samples the probability of at least one
	 *          sample closer to the target is
	 *          \f[ p(n) = 1 - \left( \tfrac{1}{2} \right)^{n}, \f]
	 *          so p(1) = 0.5. The paper quotes 0.99998474 for n = 15; that value is p(16), while p(15) = 0.99996948.
	 *          This is the origin of the default batchSize = 16. The formula assumes the centre is not close
	 *          to a physical limit of the model.
	 *
	 *          Differences from the paper. (a) The paper keeps the step fixed; here it adapts by default
	 *          (adaptStep). (b) The paper uses the plain Euclidean distance of the objectives from the target;
	 *          here each term is divided by s_k so that objectives with different units weigh the same.
	 *          (c) Failed evaluations are counted (failedEvaluations()). (d) The paper's verification run
	 *          is available as verify(); targetQuantiles() gives a target estimate from the screening.
	 *
	 *          SDI is a local, regional improvement method: it does not guarantee a global optimum on
	 *          multimodal problems.
	 *
	 *          Result contains every evaluated point, screening and iterations included, in evaluation order.
	 *
	 *          @par References
	 *          - G. Allen, "Stochastic Design Improvement: An Efficient Process for an Improved Robust Product
	 *            Design", SAE Technical Paper 2006-01-0392, 2006. https://doi.org/10.4271/2006-01-0392
	 *          - R. L. Iman and J. C. Helton, "A Comparison of Uncertainty and Sensitivity Analysis Techniques
	 *            for Computer Models", NUREG/CR-3904, SAND84-1461, Sandia National Laboratories, 1985.
	 *            https://www.nrc.gov/docs/ML2012/ML20126J501.pdf
	 *          - R. L. Iman, M. J. Shortencarier and J. D. Johnson, "A FORTRAN 77 Program and User's Guide for the
	 *            Calculation of Partial Correlation and Standardized Regression Coefficients", NUREG/CR-4122,
	 *            SAND85-0044, Sandia National Laboratories, 1985.
	 *          - J. C. Helton, J. D. Johnson, C. J. Sallaberry and C. B. Storlie, "Survey of Sampling-Based Methods
	 *            for Uncertainty and Sensitivity Analysis", SAND2006-2901, Sandia National Laboratories, 2006.
	 *            https://digital.library.unt.edu/ark:/67531/metadc891681/m2/1/high_res_d/886897.pdf
	 *          - A. Saltelli, K. Chan and M. Scott, "Sensitivity Analysis", Wiley, 2000.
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
		 * @details Entry (i, j) is the Spearman correlation between variable i and objective j, computed on the
		 *          points of @p result whose objectives are all finite. With R_ip and S_jp the average ranks
		 *          (tied values receive the mean of their ranks), the coefficient is the Pearson correlation of
		 *          the ranks:
		 *          \f[ \rho_{ij} = \frac{\sum_{p} (R_{ip} - \bar R_i)(S_{jp} - \bar S_j)}
		 *                             {\sqrt{\sum_{p} (R_{ip} - \bar R_i)^2 \, \sum_{p} (S_{jp} - \bar S_j)^2}}. \f]
		 *          It measures monotone association, linear or not, and lies in [-1, 1]. NaN where undefined
		 *          (a constant variable or objective, or fewer than two usable points).
		 *
		 *          Sensitivity is meaningful on the screening sample (run with iterations = 0): the points of an
		 *          optimisation run are concentrated by the search itself, which biases the coefficients.
		 *
		 *          @par References
		 *          - Helton, Johnson, Sallaberry and Storlie (2006), SAND2006-2901,
		 *            https://digital.library.unt.edu/ark:/67531/metadc891681/m2/1/high_res_d/886897.pdf
		 *
		 * @return Matrix as a vector of rows: numVariables rows of numObjectives entries.
		 */
		static std::vector<std::vector<double>> spearmanMap(const Result& result);

		/**
		 * @brief Partial rank correlation coefficient (PRCC) between every decision variable and every objective.
		 * @details Let R be the Spearman correlation matrix of the variables and objectives taken together (the
		 *          columns of the points with finite objectives), and P = R^{-1} its inverse. Then
		 *          \f[ \mathrm{PRCC}_{ij} = -\frac{P_{ij}}{\sqrt{P_{ii} P_{jj}}}, \f]
		 *          the correlation between variable i and objective j after the linear rank effect of all other
		 *          variables and objectives has been removed. An entry is NaN where undefined, and the whole map is
		 *          NaN when R is singular: f = 3 x_0 is an exact rank dependence and gives a singular R.
		 *
		 *          PRCC controls for the other inputs, so it can be large where the marginal Spearman coefficient
		 *          is small. Use it to rank inputs, not as a marginal measure.
		 *
		 *          @par References
		 *          - Iman and Helton (1985), NUREG/CR-3904, SAND84-1461, https://www.nrc.gov/docs/ML2012/ML20126J501.pdf
		 *          - Iman, Shortencarier and Johnson (1985), NUREG/CR-4122, SAND85-0044, Sandia National Laboratories.
		 *          - Saltelli, Chan and Scott (2000), "Sensitivity Analysis", Wiley.
		 *
		 * @return Matrix as a vector of rows: numVariables rows, each with numObjectives entries of the PRCC.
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
