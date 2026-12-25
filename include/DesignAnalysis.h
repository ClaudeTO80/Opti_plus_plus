#pragma once
#include <cstddef>
#include <vector>

#include "DesignStrategy.h"

namespace AnalysisGenerator
{
	/**
	 * @brief Number of columns of the model matrix for @p k factors and @p terms (intercept included).
	 */
	std::size_t modelSize(std::size_t k, ModelTerms terms);

	/**
	 * @brief Model row of one run: 1, x_j, then x_i*x_j for i < j, then x_j^2, as @p terms requires.
	 * @param x Coded run, one entry per factor.
	 */
	std::vector<double> modelRow(const std::vector<double>& x, ModelTerms terms);

	/**
	 * @brief Model matrix of a coded design: one modelRow() per run.
	 */
	std::vector<std::vector<double>> modelMatrix(const std::vector<std::vector<double>>& coded, ModelTerms terms);

	/**
	 * @brief Result of an ordinary least squares fit.
	 */
	struct OlsFit
	{
		/// One per column of the model matrix, in coded units. For a factor coded in [-1, 1] the effect (the change
		/// from -1 to +1) is twice its coefficient.
		std::vector<double> coefficients;
		std::vector<double> standardErrors;    ///< Standard error of each coefficient, from sigma^2 (X'X)^-1.
		std::vector<double> residuals;         ///< y - X * coefficients.
		double sse = 0.0;                      ///< Residual sum of squares.
		double sst = 0.0;                      ///< Total sum of squares about the mean of y.
		double r2 = 0.0;                       ///< 1 - sse / sst. Zero when sst is zero.
		double adjustedR2 = 0.0;               ///< R^2 adjusted for the number of terms.
		double sigma2 = 0.0;                   ///< Residual variance, sse / dfResidual.
		std::size_t dfResidual = 0;            ///< n - p.
	};

	/**
	 * @brief Ordinary least squares via Householder QR.
	 * @param X Model matrix, one row per run. Every row has the same size p.
	 * @param y Responses, one per row of X.
	 * @throws std::invalid_argument if the sizes disagree, if n <= p, or if X is rank deficient.
	 */
	OlsFit fitOls(const std::vector<std::vector<double>>& X, const std::vector<double>& y);

	/**
	 * @brief Lack-of-fit test from the replicated runs of a design (for example its centre points).
	 * @details Runs with identical coded values are replicates. Their scatter is the pure error; what the model does
	 *          not explain beyond it is the lack of fit. F = MS_lof / MS_pe.
	 *          The F statistic is returned without a p-value: compare it with the F(dfLof, dfPure) quantile.
	 */
	struct LackOfFit
	{
		bool computable = false;   ///< False when there are no replicates, or the model has no residual df left.
		double ssPure = 0.0;       ///< Pure error sum of squares.
		double ssLof = 0.0;        ///< Lack-of-fit sum of squares.
		std::size_t dfPure = 0;    ///< Pure error degrees of freedom.
		std::size_t dfLof = 0;     ///< Lack-of-fit degrees of freedom.
		double fStatistic = 0.0;   ///< MS_lof / MS_pe, valid only when computable.
	};

	/**
	 * @brief Lack-of-fit test of the model @p terms on the coded design and responses.
	 * @throws std::invalid_argument if the sizes disagree or the model cannot be fitted (see fitOls()).
	 */
	LackOfFit lackOfFit(const std::vector<std::vector<double>>& coded,
	                    const std::vector<double>& y,
	                    ModelTerms terms);
}
