/**
 * @file CorrelatedSampling.cpp
 * @brief Iman-Conover rank reordering and uncorrelated Latin hypercube (ULHS) of sample points.
 */
#include "CorrelatedSampling.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <numeric>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include "numina/linalg/small_dense.hpp"
#include "numina/statistics.hpp"

namespace AnalysisGenerator
{
	namespace
	{
		using Matrix = numina::linalg::small::Matrix;

		/// Tolerance on the asymmetry of the target correlation matrix.
		constexpr double kSymmetryTolerance = 1e-12;
		/// Tolerance on the distance of the diagonal of the target correlation matrix from one.
		constexpr double kDiagonalTolerance = 1e-9;

		/** @brief Copies a square vector-of-rows matrix into a numina small matrix of the same size. */
		Matrix toMatrix(const std::vector<std::vector<double>>& rows)
		{
			const std::size_t n = rows.size();
			Matrix m(n, n);
			for (std::size_t i = 0; i < n; ++i)
				for (std::size_t j = 0; j < n; ++j)
					m(i, j) = rows[i][j];
			return m;
		}

		/** @brief Identity matrix of order @p n as a vector of rows. */
		std::vector<std::vector<double>> identity(std::size_t n)
		{
			std::vector<std::vector<double>> id(n, std::vector<double>(n, 0.0));
			for (std::size_t i = 0; i < n; ++i)
				id[i][i] = 1.0;
			return id;
		}
	}

	void validateSample(const SamplePoints& sample)
	{
		if (sample.size() < 2)
			throw std::invalid_argument("correlated sampling: at least two points are required");
		const std::size_t d = sample.front().size();
		if (d == 0)
			throw std::invalid_argument("correlated sampling: points must have at least one variable");
		if (sample.size() <= d)
			throw std::invalid_argument("correlated sampling: the number of points must exceed the number of variables");
		for (const auto& row : sample)
		{
			if (row.size() != d)
				throw std::invalid_argument("correlated sampling: all points must have the same number of variables");
			for (double v : row)
				if (!std::isfinite(v))
					throw std::invalid_argument("correlated sampling: point coordinates must be finite");
		}
	}

	void validateTargetCorrelation(const std::vector<std::vector<double>>& target, std::size_t dimension)
	{
		if (target.size() != dimension)
			throw std::invalid_argument("correlated sampling: target correlation must have one row per variable");
		for (std::size_t i = 0; i < dimension; ++i)
		{
			if (target[i].size() != dimension)
				throw std::invalid_argument("correlated sampling: target correlation must be square");
			for (std::size_t j = 0; j < dimension; ++j)
			{
				if (!std::isfinite(target[i][j]))
					throw std::invalid_argument("correlated sampling: target correlation must be finite");
				if (std::abs(target[i][j] - target[j][i]) > kSymmetryTolerance)
					throw std::invalid_argument("correlated sampling: target correlation must be symmetric");
			}
			if (std::abs(target[i][i] - 1.0) > kDiagonalTolerance)
				throw std::invalid_argument("correlated sampling: target correlation must have unit diagonal");
		}
		if (!numina::linalg::small::cholesky(toMatrix(target)).has_value())
			throw std::invalid_argument("correlated sampling: target correlation must be positive definite");
	}

	SamplePoints imanConover(const SamplePoints& sample, const std::vector<std::vector<double>>& target)
	{
		validateSample(sample);
		const std::size_t n = sample.size();
		const std::size_t d = sample.front().size();
		validateTargetCorrelation(target, d);

		// 1. Normal scores of the ranks of every column.
		Matrix z(n, d);
		std::vector<double> column(n);
		for (std::size_t j = 0; j < d; ++j)
		{
			for (std::size_t i = 0; i < n; ++i)
				column[i] = sample[i][j];
			// Each average rank is divided by n + 1 before the normal quantile is taken.
			const auto ranks = numina::statistics::average_ranks(std::span<const double>(column));
			if (!ranks)
				throw std::invalid_argument("correlated sampling: ranks could not be computed");
			for (std::size_t i = 0; i < n; ++i)
			{
				const auto score = numina::statistics::normal_quantile((*ranks)[i] / static_cast<double>(n + 1));
				if (!score)
					throw std::invalid_argument("correlated sampling: normal score could not be computed");
				z(i, j) = *score;
			}
		}

		// 2. Whitening: the scores get identity correlation. The fast path is required, so that the
		//    correlation is exact and not the projection produced by the fallback.
		const auto whitened = numina::linalg::small::whiten_scores(z);
		if (!whitened.used_cholesky)
			throw std::invalid_argument("correlated sampling: the sample is degenerate, its scores cannot be whitened");

		// 3. Correlation set to the target: target = L L^T, so S = W L^T has correlation L I L^T = target.
		const auto factor = numina::linalg::small::cholesky(toMatrix(target));
		const Matrix s = numina::linalg::small::multiply(whitened.w, numina::linalg::small::transpose(*factor));

		// 4. Reordering: the k-th smallest value of each column goes to the point with the k-th smallest score.
		SamplePoints out = sample;
		for (std::size_t j = 0; j < d; ++j)
		{
			for (std::size_t i = 0; i < n; ++i)
				column[i] = sample[i][j];
			std::sort(column.begin(), column.end());

			std::vector<std::size_t> order(n);
			std::iota(order.begin(), order.end(), std::size_t{ 0 });
			std::stable_sort(order.begin(), order.end(),
				[&s, j](std::size_t a, std::size_t b) { return s(a, j) < s(b, j); });

			for (std::size_t k = 0; k < n; ++k)
				out[order[k]][j] = column[k];
		}
		return out;
	}

	SamplePoints ulhs(const SamplePoints& sample)
	{
		validateSample(sample);
		return imanConover(sample, identity(sample.front().size()));
	}
}
