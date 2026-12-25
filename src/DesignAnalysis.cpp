#include "DesignAnalysis.h"

#include <cmath>
#include <map>
#include <stdexcept>
#include <string>

namespace AnalysisGenerator
{
	namespace
	{
		// Relative tolerance on the diagonal of R: below it the model matrix is treated as rank deficient.
		constexpr double rankTolerance = 1e-10;

		bool hasInteractions(ModelTerms terms) { return terms != ModelTerms::Linear; }
		bool hasQuadratic(ModelTerms terms) { return terms == ModelTerms::Quadratic; }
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

			if (originalNorm[k] == 0.0 || colNorm <= rankTolerance * originalNorm[k])
				throw std::invalid_argument("fitOls: model matrix is rank deficient at column " + std::to_string(k));

			const double alpha = A[k][k] > 0.0 ? -colNorm : colNorm;
			std::vector<double> v(n, 0.0);
			for (std::size_t i = k; i < n; ++i)
				v[i] = A[i][k];
			v[k] -= alpha;

			double vv = 0.0;
			for (std::size_t i = k; i < n; ++i)
				vv += v[i] * v[i];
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

		// Rinv (upper triangular), so that (X'X)^-1 = Rinv Rinv^T. Its diagonal gives the coefficient variances.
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
		if (out.ssLof < 0.0 && out.ssLof > -rankTolerance * (fit.sst + 1.0))
			out.ssLof = 0.0;  // Rounding noise only.
		out.dfLof = fit.dfResidual >= out.dfPure ? fit.dfResidual - out.dfPure : 0;

		out.computable = out.dfPure > 0 && out.dfLof > 0 && out.ssPure > 0.0;
		if (out.computable)
			out.fStatistic = (out.ssLof / static_cast<double>(out.dfLof)) / (out.ssPure / static_cast<double>(out.dfPure));
		return out;
	}
}
