/**
 * @file Sdi.cpp
 * @brief Stochastic Design Improvement: target-seeking search, and the Spearman and PRCC sensitivity maps.
 */
#include "Sdi.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstddef>
#include <limits>
#include <numeric>
#include <optional>
#include <random>
#include <stdexcept>
#include <utility>

#include "CorrelatedSampling.h"
#include "Problem.h"
#include "numina/linalg/small_dense.hpp"
#include "numina/statistics.hpp"

namespace AnalysisGenerator
{
	namespace
	{
		constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
		constexpr double kInf = std::numeric_limits<double>::infinity();

		/// Key used to order points: feasible points first (by distance to target), then infeasible ones (by violation).
		using Key = std::pair<int, double>;

		/// True when an evaluation produced usable objectives: not failed and every objective finite.
		bool isSuccessful(const Evaluation& e)
		{
			if (e.failed)
				return false;
			for (double v : e.objectives)
				if (!std::isfinite(v))
					return false;
			return true;
		}

		/// Ordering key of a successful evaluation. Smaller is better.
		Key keyOf(const Evaluation& e, const std::vector<double>& target, const std::vector<double>& scale)
		{
			const double v = violationOf(e);
			if (v > 0.0)
				return { 1, v };
			double s = 0.0;
			for (std::size_t k = 0; k < target.size(); ++k)
			{
				const double d = (e.objectives[k] - target[k]) / scale[k];
				s += d * d;
			}
			return { 0, std::sqrt(s) };
		}

		/**
		 * @brief Index of the best successful evaluation of a batch.
		 * @return The index, or static_cast<std::size_t>(-1) when no evaluation of the batch is successful.
		 */
		std::size_t bestIndex(const std::vector<Evaluation>& evals, const std::vector<double>& target,
		                      const std::vector<double>& scale)
		{
			std::size_t best = static_cast<std::size_t>(-1);
			Key bestKey{ 2, kInf };
			for (std::size_t i = 0; i < evals.size(); ++i)
			{
				if (!isSuccessful(evals[i]))
					continue;
				const Key k = keyOf(evals[i], target, scale);
				if (best == static_cast<std::size_t>(-1) || k < bestKey)
				{
					best = i;
					bestKey = k;
				}
			}
			return best;
		}

		/**
		 * @brief Latin hypercube sample of the bounds: each variable is split into n equiprobable strata,
		 *        one point per stratum, strata assigned to points by an independent random permutation.
		 */
		std::vector<std::vector<double>> latinHypercube(std::size_t n,
		                                                const std::vector<std::pair<double, double>>& bounds,
		                                                std::mt19937& gen)
		{
			std::vector<std::vector<double>> xs(n, std::vector<double>(bounds.size()));
			std::uniform_real_distribution<double> unit(0.0, 1.0);
			for (std::size_t j = 0; j < bounds.size(); ++j)
			{
				std::vector<std::size_t> perm(n);
				std::iota(perm.begin(), perm.end(), std::size_t{ 0 });
				std::shuffle(perm.begin(), perm.end(), gen);
				const auto [lo, hi] = bounds[j];
				for (std::size_t i = 0; i < n; ++i)
				{
					const double u = (static_cast<double>(perm[i]) + unit(gen)) / static_cast<double>(n);
					xs[i][j] = lo + u * (hi - lo);
				}
			}
			return xs;
		}

		/// Rank-correlation matrix of the columns of @p columns (each column a vector of equal length).
		/// Returns std::nullopt if any column is constant.
		std::optional<numina::linalg::small::Matrix> rankCorrelation(const std::vector<std::vector<double>>& columns)
		{
			const std::size_t c = columns.size();
			std::vector<std::vector<double>> ranks;
			ranks.reserve(c);
			for (const auto& col : columns)
			{
				auto r = numina::statistics::average_ranks(col);
				if (!r)
					return std::nullopt;
				ranks.push_back(std::move(*r));
			}
			numina::linalg::small::Matrix m(c, c);
			for (std::size_t a = 0; a < c; ++a)
				for (std::size_t b = 0; b < c; ++b)
				{
					if (a == b)
					{
						m(a, b) = 1.0;
						continue;
					}
					auto r = numina::statistics::pearson_correlation(ranks[a], ranks[b]);
					if (!r)
						return std::nullopt;
					m(a, b) = *r;
				}
			return m;
		}

		/**
		 * @brief Row indices of the points of @p result whose objectives are all finite.
		 * @details Result does not store the failed flag of Evaluation. Failed points carry infinite objectives
		 *          (see failedEvaluation()), so finiteness is the only test applied.
		 */
		std::vector<std::size_t> usablePoints(const Result& result)
		{
			std::vector<std::size_t> rows;
			for (std::size_t i = 0; i < result.f.size(); ++i)
			{
				bool ok = true;
				for (double v : result.f[i])
					ok = ok && std::isfinite(v);
				if (ok)
					rows.push_back(i);
			}
			return rows;
		}
	}

	void SdiParameters::validate() const
	{
		if (initialSamples < 2)
			throw std::invalid_argument("Sdi: initialSamples must be at least 2");
		if (batchSize < 2)
			throw std::invalid_argument("Sdi: batchSize must be at least 2");
		if (!(initialStep > 0.0) || !(initialStep <= 1.0))
			throw std::invalid_argument("Sdi: initialStep must be in (0, 1]");
		if (!(stagnationThreshold >= 0.0) || !(stagnationThreshold <= 1.0))
			throw std::invalid_argument("Sdi: stagnationThreshold must be in [0, 1]");
		if (stagnantBatchesToStop < 1)
			throw std::invalid_argument("Sdi: stagnantBatchesToStop must be at least 1");
		for (double t : target)
			if (!std::isfinite(t))
				throw std::invalid_argument("Sdi: target values must be finite");
	}

	void SdiParameters::validateFor(const Problem& problem) const
	{
		validate();
		if (target.size() != problem.numObjectives())
			throw std::invalid_argument("Sdi: target must have one value per objective");
		if (screening != ScreeningDesign::LatinHypercube)
		{
			if (initialSamples <= problem.numVariables())
				throw std::invalid_argument("Sdi: correlated screening needs more initial samples than variables");
		}
		if (screening == ScreeningDesign::ImanConover)
			validateTargetCorrelation(screeningCorrelation, problem.numVariables());
	}

	Sdi::Sdi(SdiParameters params) : options(std::move(params))
	{
		options.validate();
	}

	VerificationResult Sdi::verify(const Problem& problem, const std::vector<double>& centre, std::size_t samples,
	                               double relativeStep, std::uint32_t seed)
	{
		if (samples < 2)
			throw std::invalid_argument("Sdi::verify: samples must be at least 2");
		if (!(relativeStep > 0.0) || !(relativeStep <= 1.0))
			throw std::invalid_argument("Sdi::verify: relativeStep must be in (0, 1]");
		const auto& bounds = problem.bounds();
		if (centre.size() != bounds.size())
			throw std::invalid_argument("Sdi::verify: centre must have one value per variable");

		std::mt19937 gen(seed);
		std::normal_distribution<double> noise(0.0, 1.0);
		std::vector<std::vector<double>> batch(samples, centre);
		for (auto& x : batch)
			for (std::size_t i = 0; i < bounds.size(); ++i)
			{
				const auto [lo, hi] = bounds[i];
				x[i] = std::clamp(centre[i] + relativeStep * (hi - lo) * noise(gen), lo, hi);
			}
		const auto evals = evaluateBatch(problem, batch);

		const std::size_t m = problem.numObjectives();
		VerificationResult out;
		out.samples = samples;
		std::vector<std::vector<double>> values(m);
		for (const auto& e : evals)
		{
			if (!isSuccessful(e))
			{
				++out.failed;
				continue;
			}
			if (violationOf(e) > 0.0)
				++out.infeasible;
			for (std::size_t k = 0; k < m; ++k)
				values[k].push_back(e.objectives[k]);
		}

		out.mean.assign(m, kNaN);
		out.stddev.assign(m, kNaN);
		out.cov.assign(m, kNaN);
		for (std::size_t k = 0; k < m; ++k)
		{
			const auto& v = values[k];
			if (v.size() < 2)
				continue;
			const double n = static_cast<double>(v.size());
			const double mean = std::accumulate(v.begin(), v.end(), 0.0) / n;
			double ss = 0.0;
			for (double value : v)
				ss += (value - mean) * (value - mean);
			const double sd = std::sqrt(ss / (n - 1.0));
			out.mean[k] = mean;
			out.stddev[k] = sd;
			if (mean != 0.0)
				out.cov[k] = sd / std::abs(mean);
		}
		return out;
	}

	std::vector<double> Sdi::targetQuantiles(const Result& result, double q)
	{
		if (!(q >= 0.0) || !(q <= 1.0))
			throw std::invalid_argument("Sdi::targetQuantiles: q must be in [0, 1]");
		const std::size_t m = result.f.empty() ? 0 : result.f.front().size();
		std::vector<double> out(m, kNaN);
		const auto rows = usablePoints(result);
		for (std::size_t k = 0; k < m; ++k)
		{
			std::vector<double> v;
			v.reserve(rows.size());
			for (std::size_t r : rows)
				v.push_back(result.f[r][k]);
			if (v.empty())
				continue;
			std::sort(v.begin(), v.end());
			const double pos = q * static_cast<double>(v.size() - 1);
			const auto lo = static_cast<std::size_t>(std::floor(pos));
			const auto hi = static_cast<std::size_t>(std::ceil(pos));
			out[k] = v[lo] + (pos - static_cast<double>(lo)) * (v[hi] - v[lo]);
		}
		return out;
	}

	Result Sdi::execute(const Problem& problem)
	{
		stagnated_ = false;
		failed_ = 0;
		finalStep_ = options.initialStep;
		const auto& bounds = problem.bounds();
		const std::size_t dim = problem.numVariables();
		const std::size_t m = problem.numObjectives();
		std::mt19937 gen(seed());

		Result result;
		auto record = [&result](const std::vector<std::vector<double>>& xs, const std::vector<Evaluation>& evals)
		{
			for (std::size_t i = 0; i < xs.size(); ++i)
			{
				result.x.push_back(xs[i]);
				result.f.push_back(evals[i].objectives);
				result.violation.push_back(violationOf(evals[i]));
			}
		};

		// 1. Screening. Ulhs and ImanConover only reorder the values of each column, so every stratum is kept.
		auto screen = latinHypercube(options.initialSamples, bounds, gen);
		if (options.screening == ScreeningDesign::Ulhs)
			screen = ulhs(screen);
		else if (options.screening == ScreeningDesign::ImanConover)
			screen = imanConover(screen, options.screeningCorrelation);
		auto screenEvals = evaluateBatch(problem, screen);
		record(screen, screenEvals);
		for (const auto& e : screenEvals)
			if (!isSuccessful(e))
				++failed_;

		// 2. Scale of each objective: spread of the successful screening points; 1 when undefined.
		std::vector<double> scale(m, 1.0);
		for (std::size_t k = 0; k < m; ++k)
		{
			std::vector<double> values;
			for (const auto& e : screenEvals)
				if (isSuccessful(e))
					values.push_back(e.objectives[k]);
			auto sd = numina::statistics::standard_deviation(values);
			if (sd && *sd > 0.0 && std::isfinite(*sd))
				scale[k] = *sd;
		}

		// 3. Initial centre: best successful screening point. No successful point: nothing to move from.
		// The result then holds only the screening points, and its Pareto front is empty.
		std::size_t best = bestIndex(screenEvals, options.target, scale);
		if (best == static_cast<std::size_t>(-1))
		{
			fillPareto(result, {});
			return result;
		}
		std::vector<double> centre = screen[best];
		Key centreKey = keyOf(screenEvals[best], options.target, scale);

		// 4. Iterations with the 1/5 rule on the step (step as a fraction of each variable's range).
		// One step value is shared by all variables.
		double step = options.initialStep;
		std::normal_distribution<double> noise(0.0, 1.0);
		std::size_t stagnantRun = 0;
		for (std::size_t it = 0; it < options.iterations; ++it)
		{
			std::vector<std::vector<double>> batch(options.batchSize, centre);
			for (auto& x : batch)
				for (std::size_t i = 0; i < dim; ++i)
				{
					const auto [lo, hi] = bounds[i];
					x[i] = std::clamp(centre[i] + step * (hi - lo) * noise(gen), lo, hi);
				}
			auto evals = evaluateBatch(problem, batch);
			record(batch, evals);
			for (const auto& e : evals)
				if (!isSuccessful(e))
					++failed_;

			// Improving-feasible samples of the batch.
			std::size_t improving = 0;
			for (const auto& e : evals)
			{
				if (!isSuccessful(e))
					continue;
				const Key k = keyOf(e, options.target, scale);
				if (k.first == 0 && k < centreKey)
					++improving;
			}
			const double fraction = static_cast<double>(improving) / static_cast<double>(options.batchSize);

			const std::size_t candidate = bestIndex(evals, options.target, scale);
			if (candidate != static_cast<std::size_t>(-1))
			{
				const Key k = keyOf(evals[candidate], options.target, scale);
				if (k < centreKey)
				{
					centre = batch[candidate];
					centreKey = k;
				}
			}

			if (options.adaptStep)
			{
				if (fraction > 0.25)
					step *= 1.15;
				else if (fraction < 0.15)
					step *= 0.80;
			}

			if (fraction < options.stagnationThreshold)
			{
				if (++stagnantRun >= options.stagnantBatchesToStop)
				{
					stagnated_ = true;
					break;
				}
			}
			else
			{
				stagnantRun = 0;
			}
			// Step shrunk to numerical zero: no further progress is possible.
			if (!(step > 1e-12))
				break;
		}

		finalStep_ = step;

		std::vector<std::vector<double>> fMin;
		fMin.reserve(result.f.size());
		for (const auto& f : result.f)
			fMin.push_back(toMinimisation(problem, f));
		fillPareto(result, fMin);
		return result;
	}

	std::vector<std::vector<double>> Sdi::spearmanMap(const Result& result)
	{
		const auto rows = usablePoints(result);
		const std::size_t dim = result.x.empty() ? 0 : result.x.front().size();
		const std::size_t m = result.f.empty() ? 0 : result.f.front().size();
		std::vector<std::vector<double>> map(dim, std::vector<double>(m, kNaN));
		if (rows.size() < 2)
			return map;

		for (std::size_t i = 0; i < dim; ++i)
		{
			std::vector<double> xi;
			xi.reserve(rows.size());
			for (std::size_t r : rows)
				xi.push_back(result.x[r][i]);
			for (std::size_t j = 0; j < m; ++j)
			{
				std::vector<double> fj;
				fj.reserve(rows.size());
				for (std::size_t r : rows)
					fj.push_back(result.f[r][j]);
				auto rho = numina::statistics::spearman_correlation(xi, fj);
				if (rho)
					map[i][j] = *rho;
			}
		}
		return map;
	}

	std::vector<std::vector<double>> Sdi::prccMap(const Result& result)
	{
		const auto rows = usablePoints(result);
		const std::size_t dim = result.x.empty() ? 0 : result.x.front().size();
		const std::size_t m = result.f.empty() ? 0 : result.f.front().size();
		std::vector<std::vector<double>> map(dim, std::vector<double>(m, kNaN));
		// Fewer usable points than the number of columns plus two: the map stays NaN.
		if (rows.size() < dim + m + 2)
			return map;

		// Columns: variables first, then objectives.
		std::vector<std::vector<double>> columns(dim + m, std::vector<double>(rows.size()));
		for (std::size_t c = 0; c < rows.size(); ++c)
		{
			for (std::size_t i = 0; i < dim; ++i)
				columns[i][c] = result.x[rows[c]][i];
			for (std::size_t j = 0; j < m; ++j)
				columns[dim + j][c] = result.f[rows[c]][j];
		}

		auto corr = rankCorrelation(columns);
		if (!corr)
			return map;
		auto precision = numina::linalg::small::spd_inverse(*corr);
		if (!precision)
			return map;

		const auto& p = *precision;
		for (std::size_t i = 0; i < dim; ++i)
			for (std::size_t j = 0; j < m; ++j)
			{
				const std::size_t b = dim + j;
				const double denom = std::sqrt(p(i, i) * p(b, b));
				if (std::isfinite(denom) && denom > 0.0)
					map[i][j] = -p(i, b) / denom;
			}
		return map;
	}
}
