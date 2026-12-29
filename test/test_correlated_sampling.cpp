// Tests of the correlated sampling primitives: ulhs() and imanConover().
// Checks: marginals preserved exactly, rank correlation close to the target, determinism, input validation.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <cstdint>
#include <numeric>
#include <random>
#include <span>
#include <stdexcept>
#include <vector>

#include "CorrelatedSampling.h"
#include "numina/statistics.hpp"

using namespace AnalysisGenerator;

namespace
{
	int g_failures = 0;
	int g_checks = 0;

#define CHECK(cond)                                                                       \
	do {                                                                                  \
		++g_checks;                                                                       \
		if (!(cond)) {                                                                    \
			++g_failures;                                                                 \
			std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
		}                                                                                 \
	} while (0)

	/// Plain Latin hypercube in [0, 1]^d: one point per stratum in every column.
	SamplePoints latinHypercube(std::size_t n, std::size_t d, std::uint32_t seed)
	{
		std::mt19937 gen(seed);
		std::uniform_real_distribution<double> unit(0.0, 1.0);
		SamplePoints x(n, std::vector<double>(d));
		for (std::size_t j = 0; j < d; ++j)
		{
			std::vector<std::size_t> perm(n);
			std::iota(perm.begin(), perm.end(), std::size_t{ 0 });
			std::shuffle(perm.begin(), perm.end(), gen);
			for (std::size_t i = 0; i < n; ++i)
				x[i][j] = (static_cast<double>(perm[i]) + unit(gen)) / static_cast<double>(n);
		}
		return x;
	}

	std::vector<double> column(const SamplePoints& x, std::size_t j)
	{
		std::vector<double> c;
		c.reserve(x.size());
		for (const auto& row : x)
			c.push_back(row[j]);
		return c;
	}

	/// Exact marginal check: the sorted values of every column are identical before and after.
	bool marginalsPreserved(const SamplePoints& before, const SamplePoints& after)
	{
		if (before.size() != after.size())
			return false;
		const std::size_t d = before.front().size();
		for (std::size_t j = 0; j < d; ++j)
		{
			auto a = column(before, j);
			auto b = column(after, j);
			std::sort(a.begin(), a.end());
			std::sort(b.begin(), b.end());
			if (a != b)
				return false;
		}
		return true;
	}

	/// Spearman rank correlation matrix of the columns of x.
	std::vector<std::vector<double>> spearmanMatrix(const SamplePoints& x)
	{
		const std::size_t d = x.front().size();
		std::vector<std::vector<double>> r(d, std::vector<double>(d, 1.0));
		for (std::size_t i = 0; i < d; ++i)
			for (std::size_t j = 0; j < d; ++j)
				if (i != j)
				{
					const auto ci = column(x, i);
					const auto cj = column(x, j);
					const auto rho = numina::statistics::spearman_correlation(
						std::span<const double>(ci), std::span<const double>(cj));
					r[i][j] = rho ? *rho : std::numeric_limits<double>::quiet_NaN();
				}
		return r;
	}

	template <typename F>
	bool throwsInvalidArgument(F&& f)
	{
		try
		{
			f();
		}
		catch (const std::invalid_argument&)
		{
			return true;
		}
		return false;
	}
}

int main()
{
	// --- ULHS: marginals preserved, rank correlation close to zero.
	{
		const auto lhs = latinHypercube(200, 4, 1);
		const auto out = ulhs(lhs);
		CHECK(marginalsPreserved(lhs, out));
		const auto r = spearmanMatrix(out);
		double worst = 0.0;
		for (std::size_t i = 0; i < 4; ++i)
			for (std::size_t j = 0; j < 4; ++j)
				if (i != j)
					worst = std::max(worst, std::abs(r[i][j]));
		// Baseline: the plain Latin hypercube, whose random pairing gives a rank correlation of order 1/sqrt(n).
		const auto rb = spearmanMatrix(lhs);
		double baseline = 0.0;
		for (std::size_t i = 0; i < 4; ++i)
			for (std::size_t j = 0; j < 4; ++j)
				if (i != j)
					baseline = std::max(baseline, std::abs(rb[i][j]));
		std::printf("ulhs: max |spearman| off-diagonal = %.4f (plain LHS: %.4f)\n", worst, baseline);
		// Iman-Conover on normal scores: the output ranks come from the whitened scores, so the Spearman
		// correlation is zero only up to a small approximation error (measured 0.020 at n = 200).
		CHECK(worst < 0.03);
	}

	// --- Iman-Conover with a target correlation matrix.
	{
		const std::vector<std::vector<double>> target = {
			{ 1.0, 0.6, -0.3 },
			{ 0.6, 1.0, 0.4 },
			{ -0.3, 0.4, 1.0 },
		};
		const auto lhs = latinHypercube(500, 3, 2);
		const auto out = imanConover(lhs, target);
		CHECK(marginalsPreserved(lhs, out));
		const auto r = spearmanMatrix(out);
		double worst = 0.0;
		for (std::size_t i = 0; i < 3; ++i)
			for (std::size_t j = 0; j < 3; ++j)
				if (i != j)
					worst = std::max(worst, std::abs(r[i][j] - target[i][j]));
		std::printf("imanConover: max |spearman - target| = %.4f\n", worst);
		CHECK(worst < 0.05);
	}

	// --- ulhs() is imanConover() with the identity target, bit for bit.
	{
		const auto lhs = latinHypercube(100, 3, 3);
		const std::vector<std::vector<double>> id = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
		CHECK(ulhs(lhs) == imanConover(lhs, id));
	}

	// --- Determinism: same input, same output.
	{
		const auto lhs = latinHypercube(120, 3, 4);
		const std::vector<std::vector<double>> target = { { 1, 0.5, 0 }, { 0.5, 1, 0 }, { 0, 0, 1 } };
		CHECK(imanConover(lhs, target) == imanConover(lhs, target));
	}

	// --- Ties in the sample: marginal multisets still preserved.
	{
		SamplePoints tied = { { 0.1, 0.2 }, { 0.1, 0.9 }, { 0.5, 0.2 }, { 0.5, 0.9 }, { 0.7, 0.4 } };
		const std::vector<std::vector<double>> target = { { 1, 0.6 }, { 0.6, 1 } };
		CHECK(marginalsPreserved(tied, imanConover(tied, target)));
	}

	// --- Validation of the sample.
	CHECK(throwsInvalidArgument([] { (void)ulhs({ { 0.1, 0.2, 0.3 } }); }));                         // one point
	CHECK(throwsInvalidArgument([] { (void)ulhs({ { 0.1, 0.2 }, { 0.3, 0.4 } }); }));                 // n <= d
	{
		const SamplePoints one_var = { { 0.1 }, { 0.3 }, { 0.2 } };                                    // n > d = 1: valid
		CHECK(marginalsPreserved(one_var, ulhs(one_var)));
	}
	CHECK(throwsInvalidArgument([] { (void)ulhs({ { 0.1, 0.2 }, { 0.3 }, { 0.5, 0.6 } }); }));        // ragged
	CHECK(throwsInvalidArgument([] { (void)ulhs({ { 0.1, 0.2 }, { std::nan(""), 0.4 }, { 0.5, 0.6 } }); })); // NaN
	CHECK(throwsInvalidArgument([] { (void)ulhs({}); }));

	// --- Validation of the target correlation matrix.
	const auto lhs3 = latinHypercube(50, 3, 5);
	CHECK(throwsInvalidArgument([&] { (void)imanConover(lhs3, { { 1, 0 }, { 0, 1 } }); }));            // wrong size
	CHECK(throwsInvalidArgument([&] { (void)imanConover(lhs3, { { 1, 0, 0 }, { 0, 1, 0 } }); }));      // not square
	CHECK(throwsInvalidArgument([&] { (void)imanConover(lhs3, { { 1, 0.5, 0 }, { 0.4, 1, 0 }, { 0, 0, 1 } }); })); // asymmetric
	CHECK(throwsInvalidArgument([&] { (void)imanConover(lhs3, { { 2, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } }); }));    // diagonal != 1
	CHECK(throwsInvalidArgument([&] {                                                                             // not positive definite
		(void)imanConover(lhs3, { { 1, 0.99, 0.99 }, { 0.99, 1, -0.99 }, { 0.99, -0.99, 1 } });
	}));
	CHECK(throwsInvalidArgument([&] { (void)imanConover(lhs3, { { 1, std::nan(""), 0 }, { std::nan(""), 1, 0 }, { 0, 0, 1 } }); }));

	std::printf("%d of %d checks passed\n", g_checks - g_failures, g_checks);
	return g_failures == 0 ? 0 : 1;
}
