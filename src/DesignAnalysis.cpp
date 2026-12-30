/**
 * @file DesignAnalysis.cpp
 * @brief Least squares fit, F and t tests, lack-of-fit test and ANOVA for designed experiments.
 */
#include "DesignAnalysis.h"

#include "numina/linalg/small_dense.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <numeric>
#include <stdexcept>
#include <string>

namespace AnalysisGenerator
{
	namespace
	{
		// Relative tolerance on the diagonal of R: below it the model matrix is treated as rank deficient.
		constexpr double rankTolerance = 1e-10;

		/** @brief True when @p terms includes the two-factor interactions (LinearInteractions and Quadratic). */
		bool hasInteractions(ModelTerms terms) { return terms != ModelTerms::Linear; }
		/** @brief True when @p terms includes the pure quadratic terms. */
		bool hasQuadratic(ModelTerms terms) { return terms == ModelTerms::Quadratic; }

		/**
		 * @brief Continued fraction of the incomplete beta function, evaluated with the modified Lentz method.
		 * @details Converges fast for x < (a+1)/(a+b+2), which is the only range where it is used.
		 */
		double betaContinuedFraction(double x, double a, double b)
		{
			constexpr int maxIterations = 1000;
			constexpr double eps = 1e-15;
			constexpr double tiny = 1e-300;

			const double qab = a + b;
			const double qap = a + 1.0;
			const double qam = a - 1.0;
			double c = 1.0;
			double d = 1.0 - qab * x / qap;
			if (std::fabs(d) < tiny)
				d = tiny;
			d = 1.0 / d;
			double h = d;

			for (int m = 1; m <= maxIterations; ++m)
			{
				const double m2 = 2.0 * m;
				double aa = m * (b - m) * x / ((qam + m2) * (a + m2));
				d = 1.0 + aa * d;
				if (std::fabs(d) < tiny)
					d = tiny;
				c = 1.0 + aa / c;
				if (std::fabs(c) < tiny)
					c = tiny;
				d = 1.0 / d;
				h *= d * c;

				aa = -(a + m) * (qab + m) * x / ((a + m2) * (qap + m2));
				d = 1.0 + aa * d;
				if (std::fabs(d) < tiny)
					d = tiny;
				c = 1.0 + aa / c;
				if (std::fabs(c) < tiny)
					c = tiny;
				d = 1.0 / d;
				const double del = d * c;
				h *= del;
				if (std::fabs(del - 1.0) < eps)
					break;
			}
			return h;
		}

		// Regularised incomplete beta I_x(a, b) for a, b > 0 and 0 <= x <= 1.
		double regularizedIncompleteBeta(double x, double a, double b)
		{
			if (x <= 0.0)
				return 0.0;
			if (x >= 1.0)
				return 1.0;
			const double lnFront = a * std::log(x) + b * std::log1p(-x) -
			                       (std::lgamma(a) + std::lgamma(b) - std::lgamma(a + b));
			// Use the symmetry I_x(a, b) = 1 - I_{1-x}(b, a) where the continued fraction converges slowly.
			if (x < (a + 1.0) / (a + b + 2.0))
				return std::exp(lnFront) * betaContinuedFraction(x, a, b) / a;
			return 1.0 - std::exp(lnFront) * betaContinuedFraction(1.0 - x, b, a) / b;
		}

		/** @brief Label of factor @p j: A, B, ..., Z, then X<j> past the 26th factor. */
		std::string factorName(std::size_t j)
		{
			if (j < 26)
				return std::string(1, static_cast<char>('A' + j));
			return "X" + std::to_string(j);
		}

		/**
		 * @brief Ratio num / den that never produces NaN.
		 * @details For den > 0 the result is num / den. Otherwise it is +infinity when num > 0 and 0 when num <= 0.
		 */
		double safeRatio(double num, double den)
		{
			if (den > 0.0)
				return num / den;
			return num > 0.0 ? std::numeric_limits<double>::infinity() : 0.0;
		}
	}

	double fSurvival(double f, double d1, double d2)
	{
		if (!(d1 > 0.0) || !(d2 > 0.0))
			throw std::invalid_argument("fSurvival: degrees of freedom must be positive");
		if (std::isnan(f))
			return std::numeric_limits<double>::quiet_NaN();
		if (f <= 0.0)
			return 1.0;
		if (std::isinf(f))
			return 0.0;
		return regularizedIncompleteBeta(d2 / (d2 + d1 * f), d2 / 2.0, d1 / 2.0);
	}

	double tTwoSidedP(double t, double df)
	{
		if (!(df > 0.0))
			throw std::invalid_argument("tTwoSidedP: degrees of freedom must be positive");
		if (std::isnan(t))
			return std::numeric_limits<double>::quiet_NaN();
		if (std::isinf(t))
			return 0.0;
		// Student's t tail written as I_{df/(df+t^2)}(df/2, 1/2).
		return regularizedIncompleteBeta(df / (df + t * t), df / 2.0, 0.5);
	}

	std::size_t modelSize(std::size_t k, ModelTerms terms)
	{
		std::size_t p = 1 + k;
		if (hasInteractions(terms))
			p += k * (k - 1) / 2;
		if (hasQuadratic(terms))
			p += k;
		return p;
	}

	std::vector<double> modelRow(const std::vector<double>& x, ModelTerms terms)
	{
		const std::size_t k = x.size();
		std::vector<double> row;
		row.reserve(modelSize(k, terms));
		row.push_back(1.0);
		for (double v : x)
			row.push_back(v);
		if (hasInteractions(terms))
			for (std::size_t i = 0; i < k; ++i)
				for (std::size_t j = i + 1; j < k; ++j)
					row.push_back(x[i] * x[j]);
		if (hasQuadratic(terms))
			for (double v : x)
				row.push_back(v * v);
		return row;
	}

	std::vector<std::vector<double>> modelMatrix(const std::vector<std::vector<double>>& coded, ModelTerms terms)
	{
		std::vector<std::vector<double>> X;
		X.reserve(coded.size());
		for (const auto& x : coded)
			X.push_back(modelRow(x, terms));
		return X;
	}

	OlsFit fitOls(const std::vector<std::vector<double>>& X, const std::vector<double>& y)
	{
		const std::size_t n = X.size();
		if (y.size() != n)
			throw std::invalid_argument("fitOls: " + std::to_string(n) + " rows but " + std::to_string(y.size()) + " responses");
		if (n == 0)
			throw std::invalid_argument("fitOls: empty model matrix");
		const std::size_t p = X[0].size();
		for (const auto& row : X)
			if (row.size() != p)
				throw std::invalid_argument("fitOls: rows of the model matrix have different sizes");
		if (n <= p)
			throw std::invalid_argument("fitOls: needs more runs (" + std::to_string(n) + ") than terms (" + std::to_string(p) + ")");

		// Householder QR of a copy of X, applied to y at the same time: X = Q R, and Q^T y is kept in qty.
		std::vector<std::vector<double>> A = X;
		std::vector<double> qty = y;

		std::vector<double> originalNorm(p, 0.0);
		for (std::size_t j = 0; j < p; ++j)
			for (std::size_t i = 0; i < n; ++i)
				originalNorm[j] += A[i][j] * A[i][j];
		for (double& v : originalNorm)
			v = std::sqrt(v);

		for (std::size_t k = 0; k < p; ++k)
		{
			double colNorm = 0.0;
			for (std::size_t i = k; i < n; ++i)
				colNorm += A[i][k] * A[i][k];
			colNorm = std::sqrt(colNorm);

			// A column whose remaining norm is negligible against its original norm is linearly dependent.
			if (originalNorm[k] == 0.0 || colNorm <= rankTolerance * originalNorm[k])
				throw std::invalid_argument("fitOls: model matrix is rank deficient at column " + std::to_string(k));

			// Sign of alpha opposite to A[k][k], so that v[k] = A[k][k] - alpha does not cancel.
			const double alpha = A[k][k] > 0.0 ? -colNorm : colNorm;
			std::vector<double> v(n, 0.0);
			for (std::size_t i = k; i < n; ++i)
				v[i] = A[i][k];
			v[k] -= alpha;

			double vv = 0.0;
			for (std::size_t i = k; i < n; ++i)
				vv += v[i] * v[i];
			// Zero reflector: the column is left unchanged and no update is applied.
			if (vv == 0.0)
				continue;

			for (std::size_t j = k; j < p; ++j)
			{
				double s = 0.0;
				for (std::size_t i = k; i < n; ++i)
					s += v[i] * A[i][j];
				const double f = 2.0 * s / vv;
				for (std::size_t i = k; i < n; ++i)
					A[i][j] -= f * v[i];
			}
			double s = 0.0;
			for (std::size_t i = k; i < n; ++i)
				s += v[i] * qty[i];
			const double f = 2.0 * s / vv;
			for (std::size_t i = k; i < n; ++i)
				qty[i] -= f * v[i];
		}

		// Back substitution: R b = (Q^T y)[0:p].
		OlsFit fit;
		fit.coefficients.assign(p, 0.0);
		for (std::size_t kk = p; kk-- > 0;)
		{
			double s = qty[kk];
			for (std::size_t j = kk + 1; j < p; ++j)
				s -= A[kk][j] * fit.coefficients[j];
			fit.coefficients[kk] = s / A[kk][kk];
		}

		// Rinv = R^-1 (upper triangular), so that (X'X)^-1 = Rinv Rinv^T. Entry (i, i) of (X'X)^-1 is the squared norm of row i of Rinv.
		std::vector<std::vector<double>> Rinv(p, std::vector<double>(p, 0.0));
		for (std::size_t c = 0; c < p; ++c)
		{
			Rinv[c][c] = 1.0 / A[c][c];
			for (std::size_t i = c; i-- > 0;)
			{
				double s = 0.0;
				for (std::size_t j = i + 1; j <= c; ++j)
					s += A[i][j] * Rinv[j][c];
				Rinv[i][c] = -s / A[i][i];
			}
		}

		fit.residuals.resize(n);
		double mean = 0.0;
		for (double v : y)
			mean += v;
		mean /= static_cast<double>(n);
		for (std::size_t i = 0; i < n; ++i)
		{
			double fitted = 0.0;
			for (std::size_t j = 0; j < p; ++j)
				fitted += X[i][j] * fit.coefficients[j];
			fit.residuals[i] = y[i] - fitted;
			fit.sse += fit.residuals[i] * fit.residuals[i];
			fit.sst += (y[i] - mean) * (y[i] - mean);
		}

		fit.dfResidual = n - p;
		fit.sigma2 = fit.sse / static_cast<double>(fit.dfResidual);
		fit.r2 = fit.sst > 0.0 ? 1.0 - fit.sse / fit.sst : 0.0;
		// Every model built by modelRow() has an intercept, so the adjustment uses n - 1 total df.
		fit.adjustedR2 = fit.sst > 0.0
		                     ? 1.0 - (1.0 - fit.r2) * static_cast<double>(n - 1) / static_cast<double>(fit.dfResidual)
		                     : 0.0;

		// Var(b_i) = sigma2 * (X'X)^-1_ii = sigma2 * sum_j Rinv[i][j]^2.
		fit.standardErrors.resize(p);
		for (std::size_t i = 0; i < p; ++i)
		{
			double diag = 0.0;
			for (std::size_t j = i; j < p; ++j)
				diag += Rinv[i][j] * Rinv[i][j];
			fit.standardErrors[i] = std::sqrt(fit.sigma2 * diag);
		}
		return fit;
	}

	LackOfFit lackOfFit(const std::vector<std::vector<double>>& coded,
	                    const std::vector<double>& y,
	                    ModelTerms terms)
	{
		if (coded.size() != y.size())
			throw std::invalid_argument("lackOfFit: " + std::to_string(coded.size()) + " runs but " +
			                            std::to_string(y.size()) + " responses");

		// Replicates: runs with identical coded values. Their scatter is the pure error.
		std::map<std::vector<double>, std::vector<std::size_t>> groups;
		for (std::size_t i = 0; i < coded.size(); ++i)
			groups[coded[i]].push_back(i);

		LackOfFit out;
		for (const auto& [point, idx] : groups)
		{
			if (idx.size() < 2)
				continue;
			double m = 0.0;
			for (std::size_t i : idx)
				m += y[i];
			m /= static_cast<double>(idx.size());
			for (std::size_t i : idx)
				out.ssPure += (y[i] - m) * (y[i] - m);
			out.dfPure += idx.size() - 1;
		}

		const OlsFit fit = fitOls(modelMatrix(coded, terms), y);
		out.ssLof = fit.sse - out.ssPure;
		// Tiny negative values are rounding noise and are clipped to zero.
		if (out.ssLof < 0.0 && out.ssLof > -rankTolerance * (fit.sst + 1.0))
			out.ssLof = 0.0;
		out.dfLof = fit.dfResidual >= out.dfPure ? fit.dfResidual - out.dfPure : 0;

		// The test needs pure error df, lack-of-fit df, and a non-zero pure error sum of squares
		// (replicates with identical responses give none).
		out.computable = out.dfPure > 0 && out.dfLof > 0 && out.ssPure > 0.0;
		if (out.computable)
			out.fStatistic = (out.ssLof / static_cast<double>(out.dfLof)) / (out.ssPure / static_cast<double>(out.dfPure));
		if (out.computable)
			out.pValue = fSurvival(out.fStatistic, static_cast<double>(out.dfLof), static_cast<double>(out.dfPure));
		return out;
	}

	std::vector<TermEstimate> termEstimates(const std::vector<std::vector<double>>& coded,
	                                        const OlsFit& fit,
	                                        ModelTerms terms)
	{
		if (coded.empty() || coded[0].empty())
			throw std::invalid_argument("termEstimates: the design needs at least one run and one factor");
		const std::size_t k = coded[0].size();

		// Same column order as modelRow(): intercept, main effects, interactions (i < j), quadratic terms.
		std::vector<TermEstimate> out;
		out.push_back({ "1", TermEstimate::Kind::Coefficient, 0.0, 0.0, 0.0, 1.0 });
		for (std::size_t j = 0; j < k; ++j)
			out.push_back({ factorName(j), TermEstimate::Kind::Effect, 0.0, 0.0, 0.0, 1.0 });
		if (hasInteractions(terms))
			for (std::size_t i = 0; i < k; ++i)
				for (std::size_t j = i + 1; j < k; ++j)
					out.push_back({ factorName(i) + factorName(j), TermEstimate::Kind::Effect, 0.0, 0.0, 0.0, 1.0 });
		if (hasQuadratic(terms))
			for (std::size_t j = 0; j < k; ++j)
				out.push_back({ factorName(j) + "^2", TermEstimate::Kind::Coefficient, 0.0, 0.0, 0.0, 1.0 });

		if (out.size() != fit.coefficients.size() || fit.standardErrors.size() != fit.coefficients.size())
			throw std::invalid_argument("termEstimates: the fit does not match the model terms (" +
			                            std::to_string(out.size()) + " terms, " +
			                            std::to_string(fit.coefficients.size()) + " coefficients)");

		const double df = static_cast<double>(fit.dfResidual);
		for (std::size_t t = 0; t < out.size(); ++t)
		{
			TermEstimate& term = out[t];
			const double scale = term.kind == TermEstimate::Kind::Effect ? 2.0 : 1.0;
			term.estimate = scale * fit.coefficients[t];
			term.standardError = scale * fit.standardErrors[t];
			// Zero standard error: t is 0 for a zero estimate and +/-infinity otherwise.
			if (term.standardError > 0.0)
				term.tStatistic = term.estimate / term.standardError;
			else
				term.tStatistic = term.estimate == 0.0 ? 0.0 : std::copysign(std::numeric_limits<double>::infinity(), term.estimate);
			term.pValue = tTwoSidedP(term.tStatistic, df);
		}
		return out;
	}

	std::vector<AnovaRow> anova(const std::vector<std::vector<double>>& coded,
	                            const std::vector<double>& y,
	                            ModelTerms terms)
	{
		if (coded.empty() || coded[0].empty())
			throw std::invalid_argument("anova: the design needs at least one run and one factor");

		const OlsFit fit = fitOls(modelMatrix(coded, terms), y);
		const LackOfFit lof = lackOfFit(coded, y, terms);
		const std::size_t n = y.size();
		const std::size_t p = fit.coefficients.size();

		std::vector<AnovaRow> rows;

		// Model: the sum of squares explained beyond the mean, tested against the residual.
		AnovaRow model;
		model.source = "Model";
		model.ss = std::max(0.0, fit.sst - fit.sse);
		model.df = p - 1;
		model.ms = model.ss / static_cast<double>(model.df);
		model.fStatistic = safeRatio(model.ms, fit.sigma2);
		model.pValue = fSurvival(model.fStatistic, static_cast<double>(model.df), static_cast<double>(fit.dfResidual));
		model.hasTest = true;
		rows.push_back(model);

		AnovaRow residual;
		residual.source = "Residual";
		residual.ss = fit.sse;
		residual.df = fit.dfResidual;
		residual.ms = fit.sigma2;
		rows.push_back(residual);

		if (lof.computable)
		{
			AnovaRow lackRow;
			lackRow.source = "Lack of fit";
			lackRow.ss = lof.ssLof;
			lackRow.df = lof.dfLof;
			lackRow.ms = lof.ssLof / static_cast<double>(lof.dfLof);
			lackRow.fStatistic = lof.fStatistic;
			lackRow.pValue = lof.pValue;
			lackRow.hasTest = true;
			rows.push_back(lackRow);

			AnovaRow pure;
			pure.source = "Pure error";
			pure.ss = lof.ssPure;
			pure.df = lof.dfPure;
			pure.ms = lof.ssPure / static_cast<double>(lof.dfPure);
			rows.push_back(pure);
		}

		AnovaRow total;
		total.source = "Total";
		total.ss = fit.sst;
		total.df = n - 1;
		total.ms = fit.sst / static_cast<double>(n - 1);
		rows.push_back(total);
		return rows;
	}

	StationaryPoint stationaryPoint(const OlsFit& fit, std::size_t factors)
	{
		if (factors == 0)
			throw std::invalid_argument("stationaryPoint: needs at least one factor");
		const std::size_t k = factors;
		const std::size_t p = modelSize(k, ModelTerms::Quadratic);
		if (fit.coefficients.size() != p)
			throw std::invalid_argument("stationaryPoint: expected " + std::to_string(p) + " coefficients for " +
			                            std::to_string(k) + " factors, got " + std::to_string(fit.coefficients.size()));

		// Column order of modelRow(): intercept, k linear terms, k(k-1)/2 interactions (i < j), k squares.
		const auto& c = fit.coefficients;
		const double b0 = c[0];
		std::vector<double> b(c.begin() + 1, c.begin() + 1 + static_cast<std::ptrdiff_t>(k));

		// Symmetric matrix of the second-order form y = b0 + b'x + x'Bx. An interaction coefficient splits evenly
		// between the two off-diagonal entries.
		numina::linalg::small::Matrix B(k, k, 0.0);
		std::size_t idx = 1 + k;
		for (std::size_t i = 0; i < k; ++i)
			for (std::size_t j = i + 1; j < k; ++j)
			{
				B(i, j) = c[idx] / 2.0;
				B(j, i) = c[idx] / 2.0;
				++idx;
			}
		for (std::size_t j = 0; j < k; ++j)
			B(j, j) = c[idx++];

		const auto eig = numina::linalg::small::jacobi_eigen(B);
		std::vector<std::size_t> order(k);
		std::iota(order.begin(), order.end(), std::size_t(0));
		std::sort(order.begin(), order.end(),
		          [&](std::size_t a, std::size_t b2) { return eig.values[a] < eig.values[b2]; });

		StationaryPoint out;
		out.eigenvalues.reserve(k);
		out.axes.reserve(k);
		for (std::size_t i : order)
		{
			out.eigenvalues.push_back(eig.values[i]);
			std::vector<double> axis(k);
			for (std::size_t r = 0; r < k; ++r)
				axis[r] = eig.vectors(r, i);
			out.axes.push_back(std::move(axis));
		}

		// B is singular when an eigenvalue is negligible against the largest one (or all of them are zero).
		double maxAbs = 0.0;
		double minAbs = std::numeric_limits<double>::infinity();
		for (double lambda : out.eigenvalues)
		{
			maxAbs = std::max(maxAbs, std::fabs(lambda));
			minAbs = std::min(minAbs, std::fabs(lambda));
		}
		if (maxAbs == 0.0 || minAbs <= rankTolerance * maxAbs)
			return out;  // exists = false, nature = Undefined

		// x_s = -1/2 B^-1 b = -1/2 V diag(1/lambda) V' b.
		std::vector<double> xs(k, 0.0);
		for (std::size_t i = 0; i < k; ++i)
		{
			double proj = 0.0;
			for (std::size_t r = 0; r < k; ++r)
				proj += out.axes[i][r] * b[r];
			const double factor = -0.5 * proj / out.eigenvalues[i];
			for (std::size_t r = 0; r < k; ++r)
				xs[r] += factor * out.axes[i][r];
		}

		double predicted = b0;
		for (std::size_t r = 0; r < k; ++r)
		{
			predicted += b[r] * xs[r];
			for (std::size_t s = 0; s < k; ++s)
				predicted += B(r, s) * xs[r] * xs[s];
		}

		std::size_t positive = 0;
		std::size_t negative = 0;
		for (double lambda : out.eigenvalues)
			(lambda > 0.0 ? positive : negative)++;

		out.exists = true;
		out.x = std::move(xs);
		out.predicted = predicted;
		if (negative == 0)
			out.nature = StationaryNature::Minimum;
		else if (positive == 0)
			out.nature = StationaryNature::Maximum;
		else
			out.nature = StationaryNature::Saddle;
		out.insideRegion = std::all_of(out.x.begin(), out.x.end(), [](double v) { return std::fabs(v) <= 1.0; });
		return out;
	}

	AscentPath steepestPath(const OlsFit& fit,
	                        std::size_t factors,
	                        double step,
	                        std::size_t steps,
	                        PathSense sense)
	{
		if (factors == 0)
			throw std::invalid_argument("steepestPath: needs at least one factor");
		if (!(step > 0.0) || !std::isfinite(step))
			throw std::invalid_argument("steepestPath: step must be positive and finite");
		if (steps == 0)
			throw std::invalid_argument("steepestPath: needs at least one step");
		const std::size_t k = factors;
		const std::size_t p = modelSize(k, ModelTerms::Linear);
		if (fit.coefficients.size() != p)
			throw std::invalid_argument("steepestPath: expected a first-order fit with " + std::to_string(p) +
			                            " coefficients for " + std::to_string(k) + " factors, got " +
			                            std::to_string(fit.coefficients.size()));

		// Column order of modelRow() for Linear: intercept, then the k main effects.
		const auto& c = fit.coefficients;
		double maxAbs = 0.0;
		for (std::size_t j = 0; j < k; ++j)
			maxAbs = std::max(maxAbs, std::fabs(c[1 + j]));
		if (maxAbs == 0.0)
			throw std::invalid_argument("steepestPath: all main-effect coefficients are zero, there is no direction");

		const double sign = sense == PathSense::Ascent ? 1.0 : -1.0;
		AscentPath out;
		out.direction.resize(k);
		for (std::size_t j = 0; j < k; ++j)
			out.direction[j] = sign * c[1 + j] / maxAbs;

		out.points.reserve(steps + 1);
		out.predicted.reserve(steps + 1);
		out.insideRegion.reserve(steps + 1);
		for (std::size_t s = 0; s <= steps; ++s)
		{
			const double t = step * static_cast<double>(s);
			std::vector<double> x(k);
			double value = c[0];
			bool inside = true;
			for (std::size_t j = 0; j < k; ++j)
			{
				x[j] = t * out.direction[j];
				value += c[1 + j] * x[j];
				inside = inside && std::fabs(x[j]) <= 1.0;
			}
			out.points.push_back(std::move(x));
			out.predicted.push_back(value);
			out.insideRegion.push_back(inside);
		}
		return out;
	}
}
