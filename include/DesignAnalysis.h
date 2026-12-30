#pragma once
#include <cstddef>
#include <string>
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
	 * @brief Upper tail of the F distribution: P(F > f) for F with @p d1 and @p d2 degrees of freedom.
	 * @details Evaluated as the regularised incomplete beta I_{d2/(d2+d1 f)}(d2/2, d1/2). Returns 1 for f <= 0 and
	 *          0 for f = +infinity.
	 * @throws std::invalid_argument if d1 or d2 is not positive.
	 */
	double fSurvival(double f, double d1, double d2);

	/**
	 * @brief Two-sided p-value of Student's t: P(|T| > |t|) with @p df degrees of freedom.
	 * @details Returns 1 for t = 0 and 0 for an infinite t. A NaN t gives NaN.
	 * @throws std::invalid_argument if df is not positive.
	 */
	double tTwoSidedP(double t, double df);

	/**
	 * @brief Lack-of-fit test from the replicated runs of a design (for example its centre points).
	 * @details Runs with identical coded values are replicates. Their scatter is the pure error; what the model does
	 *          not explain beyond it is the lack of fit. F = MS_lof / MS_pe, with p-value P(F(dfLof, dfPure) > F).
	 */
	struct LackOfFit
	{
		bool computable = false;   ///< False when there are no replicates, or the model has no residual df left.
		double ssPure = 0.0;       ///< Pure error sum of squares.
		double ssLof = 0.0;        ///< Lack-of-fit sum of squares.
		std::size_t dfPure = 0;    ///< Pure error degrees of freedom.
		std::size_t dfLof = 0;     ///< Lack-of-fit degrees of freedom.
		double fStatistic = 0.0;   ///< MS_lof / MS_pe, valid only when computable.
		double pValue = 0.0;       ///< P(F > fStatistic) with (dfLof, dfPure) df, valid only when computable.
	};

	/**
	 * @brief Lack-of-fit test of the model @p terms on the coded design and responses.
	 * @throws std::invalid_argument if the sizes disagree or the model cannot be fitted (see fitOls()).
	 */
	LackOfFit lackOfFit(const std::vector<std::vector<double>>& coded,
	                    const std::vector<double>& y,
	                    ModelTerms terms);

	/**
	 * @brief Estimate of one model term with its t test.
	 * @details For a linear or interaction term of a factor coded in [-1, 1], the estimate is the effect (the change
	 *          from -1 to +1), which is twice the coefficient; its standard error is scaled the same way. A quadratic
	 *          term and the intercept are reported as coefficients, because a change from -1 to +1 of x^2 is zero.
	 */
	struct TermEstimate
	{
		/// How the estimate is expressed.
		enum class Kind
		{
			Effect,       ///< 2 x coefficient: the change of the response from -1 to +1.
			Coefficient   ///< The coefficient itself (intercept and quadratic terms).
		};

		std::string label;          ///< "1" for the intercept, "A" for a main effect, "AB" for an interaction, "A^2".
		Kind kind = Kind::Coefficient; ///< Whether estimate is an effect or a coefficient.
		double estimate = 0.0;      ///< Effect or coefficient, according to kind.
		double standardError = 0.0; ///< Standard error of estimate.
		double tStatistic = 0.0;    ///< estimate / standardError. Zero when both are zero.
		double pValue = 1.0;        ///< Two-sided p-value of the t test with the residual df.
	};

	/**
	 * @brief Estimates and t tests of every term of @p terms, in the column order of modelRow().
	 * @param coded  Coded design the fit was made on, used to name the factors.
	 * @throws std::invalid_argument if the design is empty or has no factors.
	 */
	std::vector<TermEstimate> termEstimates(const std::vector<std::vector<double>>& coded,
	                                        const OlsFit& fit,
	                                        ModelTerms terms);

	/**
	 * @brief One row of the analysis of variance table.
	 */
	struct AnovaRow
	{
		std::string source;        ///< "Model", "Residual", "Lack of fit", "Pure error" or "Total".
		double ss = 0.0;           ///< Sum of squares.
		std::size_t df = 0;        ///< Degrees of freedom.
		double ms = 0.0;           ///< ss / df.
		double fStatistic = 0.0;   ///< Only on the Model and Lack of fit rows, see hasTest.
		double pValue = 1.0;       ///< P(F > fStatistic), only when hasTest.
		bool hasTest = false;      ///< True on the rows that are tested against the residual or the pure error.
	};

	/**
	 * @brief Analysis of variance of a fitted model, with the regression and lack-of-fit F tests.
	 * @details Model is tested against Residual (F with p-1 and n-p df). When the design has replicates, Residual is
	 *          split into Lack of fit and Pure error, and Lack of fit is tested against Pure error. Model and Residual
	 *          add up to Total, because every model has an intercept. The Lack of fit row is absent when it cannot
	 *          be computed (see lackOfFit()).
	 * @throws std::invalid_argument if the sizes disagree or the model cannot be fitted (see fitOls()).
	 */
	std::vector<AnovaRow> anova(const std::vector<std::vector<double>>& coded,
	                            const std::vector<double>& y,
	                            ModelTerms terms);

	/**
	 * @brief Type of the stationary point of a fitted quadratic surface.
	 */
	enum class StationaryNature
	{
		Minimum,    ///< Every canonical coefficient is positive.
		Maximum,    ///< Every canonical coefficient is negative.
		Saddle,     ///< Canonical coefficients of both signs.
		Undefined   ///< No unique stationary point: the quadratic matrix is singular.
	};

	/**
	 * @brief Stationary point of a fitted second-order model, with its canonical form.
	 * @details For y = b0 + b'x + x'Bx, with B the symmetric matrix of the quadratic and interaction
	 *          coefficients, the gradient vanishes at x_s = -1/2 B^-1 b. Writing B = V diag(lambda) V' gives the
	 *          canonical form y = y_s + sum_i lambda_i w_i^2, with w = V'(x - x_s). The eigenvalues are sorted in
	 *          increasing order, and axes[i] is the eigenvector of lambda_i (the i-th canonical axis).
	 *          When B is singular, x_s does not exist: exists is false and the eigenvalues are still reported.
	 */
	struct StationaryPoint
	{
		bool exists = false;                          ///< False when B is singular (no unique stationary point).
		std::vector<double> x;                        ///< Stationary point in coded units, one entry per factor.
		double predicted = 0.0;                       ///< Fitted response at x.
		StationaryNature nature = StationaryNature::Undefined; ///< Minimum, maximum, saddle or undefined.
		bool insideRegion = false;                    ///< True when every entry of x lies in [-1, 1].
		std::vector<double> eigenvalues;              ///< Canonical coefficients lambda_i, increasing.
		std::vector<std::vector<double>> axes;        ///< axes[i]: unit eigenvector of eigenvalues[i].
	};

	/**
	 * @brief Stationary point and canonical analysis of a second-order fit.
	 * @param fit     Fit of a ModelTerms::Quadratic model, in the column order of modelRow().
	 * @param factors Number k of factors of the model.
	 * @throws std::invalid_argument if factors is zero or fit.coefficients does not have modelSize(k, Quadratic)
	 *         entries.
	 */
	StationaryPoint stationaryPoint(const OlsFit& fit, std::size_t factors);

	/**
	 * @brief Direction of the search: towards the maximum (Ascent) or the minimum (Descent) of the response.
	 */
	enum class PathSense
	{
		Ascent,   ///< Increase the response.
		Descent   ///< Decrease the response.
	};

	/**
	 * @brief Path of steepest ascent or descent from the centre of a first-order fit.
	 * @details The direction is proportional to the main-effect coefficients b_j, scaled so that the factor with the
	 *          largest |b_j| moves by exactly one step per iteration. The points are x_s = s * step * direction
	 *          for s = 0, ..., steps, in coded units, so points[0] is the centre of the first-order design. The
	 *          path is not truncated at the bounds: insideRegion says which points lie in [-1, 1]^k, and the
	 *          caller decides where to stop. Predicted responses are those of the first-order model, so the
	 *          path is a guide to where to run the next experiment, not a verified improvement.
	 */
	struct AscentPath
	{
		std::vector<double> direction;                  ///< Coded direction: the factor with the largest |b_j| has entry +-1.
		std::vector<std::vector<double>> points;        ///< steps + 1 points in coded units, points[0] is the centre.
		std::vector<double> predicted;                  ///< Fitted first-order response at each point.
		std::vector<bool> insideRegion;                 ///< True when every coordinate of the point lies in [-1, 1].
	};

	/**
	 * @brief Steepest ascent or descent path from a first-order fit.
	 * @param fit     Fit of a ModelTerms::Linear model (intercept and main effects only), in modelRow() order.
	 * @param factors Number k of factors.
	 * @param step    Coded increment of the factor with the largest |b_j| at each iteration. Positive and finite.
	 * @param steps   Number of iterations, at least 1.
	 * @param sense   PathSense::Ascent or PathSense::Descent.
	 * @throws std::invalid_argument if factors is zero, step is not positive and finite, steps is zero, the fit does
	 *         not have modelSize(k, Linear) coefficients, or every main-effect coefficient is zero (no direction).
	 */
	AscentPath steepestPath(const OlsFit& fit,
	                        std::size_t factors,
	                        double step,
	                        std::size_t steps,
	                        PathSense sense = PathSense::Ascent);
}
