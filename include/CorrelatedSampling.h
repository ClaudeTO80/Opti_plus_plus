#pragma once
#include <cstddef>
#include <vector>

namespace AnalysisGenerator
{
	/**
	 * @brief Sample of points: one inner vector per point (row), one entry per variable (column).
	 */
	using SamplePoints = std::vector<std::vector<double>>;

	/**
	 * @brief Uncorrelated Latin hypercube (ULHS): reorders the values of each column so that the sample has
	 *        zero rank correlation between its variables, in the normal-score sense.
	 * @details Equivalent to imanConover() with the identity as target correlation. The multiset of values of
	 *          every column is unchanged, so the strata of a Latin hypercube are preserved exactly.
	 * @param sample Points to decorrelate: at least two points, more points than variables, all finite.
	 * @return Reordered points, same size as @p sample.
	 * @throws std::invalid_argument if the sample is too small, not rectangular, or not finite.
	 */
	SamplePoints ulhs(const SamplePoints& sample);

	/**
	 * @brief Iman-Conover rank reordering: gives the sample the correlation matrix @p target while keeping
	 *        the marginal values of every column exactly.
	 * @details Steps:
	 *          1. Normal scores of the ranks of every column.
	 *          2. Whitening of the scores (numina::linalg::small::whiten_scores): correlation identity.
	 *          3. Correlation of the scores set to @p target: S = W L^T with target = L L^T (Cholesky).
	 *          4. Each column of the original sample is reordered to follow the ranks of the matching
	 *             column of S.
	 *          The correlation of the output matches @p target in the normal-score sense; the Spearman
	 *          correlation of the output is close to it, up to sampling error of order 1/sqrt(n).
	 * @param sample Points to reorder: at least two points, more points than variables, all finite.
	 * @param target Symmetric positive definite matrix with unit diagonal, one row and column per variable.
	 * @return Reordered points, same size as @p sample.
	 * @throws std::invalid_argument if the sample or the target is invalid, or if target is not positive definite.
	 */
	SamplePoints imanConover(const SamplePoints& sample, const std::vector<std::vector<double>>& target);

	/**
	 * @brief Checks the preconditions shared by ulhs() and imanConover(), without computing anything.
	 * @throws std::invalid_argument with the rule that is violated.
	 */
	void validateSample(const SamplePoints& sample);

	/**
	 * @brief Checks that @p target is a valid target correlation matrix of size @p dimension.
	 * @throws std::invalid_argument if it is not square of that size, not symmetric, does not have unit
	 *         diagonal, or is not positive definite.
	 */
	void validateTargetCorrelation(const std::vector<std::vector<double>>& target, std::size_t dimension);
}
