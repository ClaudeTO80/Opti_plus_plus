/**
 * @file OptimalDesign.cpp
 * @brief D- and I-optimal design by coordinate exchange over a candidate set.
 */
#include "OptimalDesign.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <random>
#include <stdexcept>
#include <string>
#include <utility>

#include "DesignAnalysis.h"

namespace AnalysisGenerator
{
	namespace
	{
		using Matrix = std::vector<std::vector<double>>;

		constexpr double inf = std::numeric_limits<double>::infinity();
		// Relative improvement a candidate must give to replace the current run; avoids cycling on rounding noise.
		constexpr double improvementTolerance = 1e-12;
		// Limit on the exchange passes of one start. Each pass that changes a run strictly improves the criterion.
		constexpr std::size_t maxPasses = 200;
		// Limit on the random draws tried to find a full-rank start.
		constexpr std::size_t maxStartDraws = 1000;

		/// Information matrix X'X of the model rows @p rows (p x p).
		Matrix informationMatrix(const Matrix& rows, std::size_t p)
		{
			Matrix A(p, std::vector<double>(p, 0.0));
			for (const auto& f : rows)
				for (std::size_t i = 0; i < p; ++i)
					for (std::size_t j = 0; j < p; ++j)
						A[i][j] += f[i] * f[j];
			return A;
		}

		/**
		 * @brief Cholesky factor L (lower, A = L L') of a symmetric matrix.
		 * @details A pivot not above 1e-12 times the largest diagonal entry of A is treated as singular.
		 * @return false when A is not numerically positive definite.
		 */
		bool cholesky(const Matrix& A, Matrix& L)
		{
			const std::size_t p = A.size();
			// Scale of the matrix, used as the reference for the pivot test.
			double scale = 0.0;
			for (std::size_t i = 0; i < p; ++i)
				scale = std::max(scale, std::abs(A[i][i]));
			L.assign(p, std::vector<double>(p, 0.0));
			for (std::size_t j = 0; j < p; ++j)
			{
				double d = A[j][j];
				for (std::size_t k = 0; k < j; ++k)
					d -= L[j][k] * L[j][k];
				// Pivot test; a non-finite pivot also fails.
				if (!(d > 1e-12 * scale) || !std::isfinite(d))
					return false;
				L[j][j] = std::sqrt(d);
				for (std::size_t i = j + 1; i < p; ++i)
				{
					double s = A[i][j];
					for (std::size_t k = 0; k < j; ++k)
						s -= L[i][k] * L[j][k];
					L[i][j] = s / L[j][j];
				}
			}
			return true;
		}

		/// Inverse of A = L L' from its Cholesky factor: A^-1 = L^-' L^-1.
		Matrix inverseFromCholesky(const Matrix& L)
		{
			const std::size_t p = L.size();
			// Inverse of the lower triangular factor, column by column.
			Matrix Linv(p, std::vector<double>(p, 0.0));
			for (std::size_t c = 0; c < p; ++c)
			{
				Linv[c][c] = 1.0 / L[c][c];
				for (std::size_t i = c + 1; i < p; ++i)
				{
					double s = 0.0;
					for (std::size_t k = c; k < i; ++k)
						s += L[i][k] * Linv[k][c];
					Linv[i][c] = -s / L[i][i];
				}
			}
			Matrix inv(p, std::vector<double>(p, 0.0));
			for (std::size_t i = 0; i < p; ++i)
				for (std::size_t j = 0; j < p; ++j)
				{
					double s = 0.0;
					for (std::size_t k = std::max(i, j); k < p; ++k)
						s += Linv[k][i] * Linv[k][j];
					inv[i][j] = s;
				}
			return inv;
		}

		/// Moment matrix M = mean over the candidates of f(x) f(x)', used by the I criterion.
		Matrix momentMatrix(const Matrix& candidateModelRows, std::size_t p)
		{
			Matrix M = informationMatrix(candidateModelRows, p);
			for (auto& row : M)
				for (double& v : row)
					v /= static_cast<double>(candidateModelRows.size());
			return M;
		}

		/**
		 * @brief Criterion value of a design, higher is better: log det(X'X) for D, minus the average prediction
		 *        variance for I. -infinity when X'X is singular.
		 * @param rows   Model rows of the design.
		 * @param moment Moment matrix of the candidate set (used by I only).
		 */
		double score(const Matrix& rows, const Matrix& moment, OptimalityCriterion c)
		{
			const std::size_t p = rows.empty() ? 0 : rows[0].size();
			Matrix L;
			if (!cholesky(informationMatrix(rows, p), L))
				return -inf;
			if (c == OptimalityCriterion::D)
			{
				double logdet = 0.0;
				for (std::size_t i = 0; i < p; ++i)
					logdet += 2.0 * std::log(L[i][i]);
				return logdet;
			}
			const Matrix inv = inverseFromCholesky(L);
			double trace = 0.0;
			for (std::size_t i = 0; i < p; ++i)
				for (std::size_t j = 0; j < p; ++j)
					trace += inv[i][j] * moment[j][i];
			return -trace;
		}

		/// Model rows of every candidate.
		Matrix candidateModelRows(const Matrix& candidates, ModelTerms terms)
		{
			return modelMatrix(candidates, terms);
		}

		/**
		 * @brief Checks the factor levels and candidate levels of @p spec.
		 * @details Levels must lie in [-1, 1], levels must have one entry per factor when given, and a continuous
		 *          factor requires candidateLevels.
		 * @return The first violated rule as a message, or an empty string when the levels are valid.
		 */
		std::string levelsMessage(const DesignSpec& spec)
		{
			if (!spec.levels.empty() && spec.levels.size() != spec.numFactors())
				return "levels has " + std::to_string(spec.levels.size()) + " entries, problem has " +
				       std::to_string(spec.numFactors()) + " factors";
			auto outside = [](double v) { return !(v >= -1.0 && v <= 1.0); };
			for (const auto& lv : spec.levels)
				for (double v : lv)
					if (outside(v))
						return "level " + std::to_string(v) + " lies outside [-1, 1]";
			for (double v : spec.candidateLevels)
				if (outside(v))
					return "candidate level " + std::to_string(v) + " lies outside [-1, 1]";
			// A continuous factor takes candidateLevels, so those must exist whenever some factor needs them.
			if (spec.candidateLevels.empty())
				for (std::size_t j = 0; j < spec.numFactors(); ++j)
					if (j >= spec.levels.size() || spec.levels[j].empty())
						return "factor " + std::to_string(j) + " is continuous but candidateLevels is empty";
			return {};
		}
	}

	double logDeterminant(const std::vector<std::vector<double>>& coded, ModelTerms terms)
	{
		// An empty design has no information matrix, so it is treated as singular.
		if (coded.empty())
			return -inf;
		return score(modelMatrix(coded, terms), {}, OptimalityCriterion::D);
	}

	double averagePredictionVariance(const std::vector<std::vector<double>>& coded,
	                                 const std::vector<std::vector<double>>& candidates,
	                                 ModelTerms terms)
	{
		// No design or no candidates: the prediction variance is not defined, reported as +infinity.
		if (coded.empty() || candidates.empty())
			return inf;
		const auto rows = modelMatrix(coded, terms);
		const auto candRows = candidateModelRows(candidates, terms);
		const std::size_t p = rows[0].size();
		const double value = -score(rows, momentMatrix(candRows, p), OptimalityCriterion::I);
		return value;
	}

	OptimalDesign::OptimalDesign(OptimalityCriterion criterion, std::uint32_t seed, std::size_t restarts)
		: criterion_(criterion), seed_(seed), restarts_(restarts)
	{
		if (restarts_ == 0)
			throw std::invalid_argument("OptimalDesign: restarts must be at least 1");
	}

	std::string OptimalDesign::name() const
	{
		return criterion_ == OptimalityCriterion::D ? "d-optimal" : "i-optimal";
	}

	std::vector<std::vector<double>> OptimalDesign::candidateSet(const DesignSpec& spec)
	{
		const std::size_t k = spec.numFactors();
		std::vector<std::vector<double>> levels(k);
		for (std::size_t j = 0; j < k; ++j)
			levels[j] = (j < spec.levels.size() && !spec.levels[j].empty()) ? spec.levels[j] : spec.candidateLevels;

		std::vector<std::vector<double>> out;
		std::vector<std::size_t> idx(k, 0);
		while (true)
		{
			std::vector<double> x(k);
			bool allBound = true;
			for (std::size_t j = 0; j < k; ++j)
			{
				x[j] = levels[j][idx[j]];
				if (x[j] != -1.0 && x[j] != 1.0)
					allBound = false;
			}
			if (spec.extremeCornersAllowed || !allBound)
				out.push_back(std::move(x));

			// Odometer over the levels: first factor varies fastest.
			std::size_t j = 0;
			while (j < k && ++idx[j] == levels[j].size())
				idx[j++] = 0;
			if (j == k)
				break;
		}
		return out;
	}

	std::string OptimalDesign::incompatibility(const DesignSpec& spec) const
	{
		const std::size_t k = spec.numFactors();
		if (k < 1)
			return "needs at least 1 factor";
		if (spec.maxRuns == 0)
			return "optimal designs need a run budget (maxRuns), which sets the number of runs";
		if (spec.centrePoints > spec.maxRuns)
			return "the budget of " + std::to_string(spec.maxRuns) + " runs is smaller than the " +
			       std::to_string(spec.centrePoints) + " centre points";
		if (const std::string msg = levelsMessage(spec); !msg.empty())
			return msg;

		double size = 1.0;
		for (std::size_t j = 0; j < k; ++j)
			size *= (j < spec.levels.size() && !spec.levels[j].empty()) ? double(spec.levels[j].size())
			                                                              : double(spec.candidateLevels.size());
		if (size > double(maxCandidates))
			return "candidate set has " + std::to_string(static_cast<std::size_t>(size)) + " points, the limit is " +
			       std::to_string(maxCandidates);

		const std::size_t runs = spec.maxRuns - spec.centrePoints;
		const std::size_t p = modelSize(k, spec.terms);
		if (runs < p)
			return "the model has " + std::to_string(p) + " terms, which needs at least " + std::to_string(p) +
			       " runs; the budget leaves " + std::to_string(runs);
		return {};
	}

	DesignMatrix OptimalDesign::build(const DesignSpec& spec) const
	{
		const std::size_t k = spec.numFactors();
		const std::size_t n = spec.maxRuns - spec.centrePoints;
		const std::size_t p = modelSize(k, spec.terms);

		const auto candidates = candidateSet(spec);
		if (candidates.empty())
			throw std::invalid_argument(name() + ": the candidate set is empty after the corner restriction");
		const auto candRows = candidateModelRows(candidates, spec.terms);
		const Matrix moment = momentMatrix(candRows, p);

		std::mt19937 rng(seed_);
		std::uniform_int_distribution<std::size_t> pick(0, candidates.size() - 1);

		std::vector<std::size_t> best;
		double bestScore = -inf;

		for (std::size_t r = 0; r < restarts_; ++r)
		{
			// Random full-rank start: candidates drawn with replacement.
			std::vector<std::size_t> rows(n);
			double s = -inf;
			for (std::size_t draw = 0; draw < maxStartDraws && !std::isfinite(s); ++draw)
			{
				for (auto& c : rows)
					c = pick(rng);
				Matrix mr;
				mr.reserve(n);
				for (auto c : rows)
					mr.push_back(candRows[c]);
				s = score(mr, moment, criterion_);
			}
			if (!std::isfinite(s))
				continue;  // This restart found no full-rank start; the others may still succeed.

			// Coordinate exchange: replace one run at a time by the best candidate, until a pass changes nothing.
			for (std::size_t pass = 0; pass < maxPasses; ++pass)
			{
				bool changed = false;
				for (std::size_t i = 0; i < n; ++i)
				{
					const std::size_t original = rows[i];
					std::size_t bestCand = original;
					double localBest = s;
					for (std::size_t c = 0; c < candidates.size(); ++c)
					{
						rows[i] = c;
						Matrix mr;
						mr.reserve(n);
						for (auto cc : rows)
							mr.push_back(candRows[cc]);
						const double trial = score(mr, moment, criterion_);
						if (trial > localBest + improvementTolerance * (std::abs(localBest) + 1.0))
						{
							localBest = trial;
							bestCand = c;
						}
					}
					rows[i] = bestCand;
					if (bestCand != original)
					{
						changed = true;
						s = localBest;
					}
				}
				if (!changed)
					break;
			}

			if (s > bestScore)
			{
				bestScore = s;
				best = rows;
			}
		}

		if (best.empty())
			throw std::runtime_error(name() + ": no full-rank design found in " + std::to_string(restarts_) + " restarts");

		// Candidate indices are sorted, so the rows follow the candidate order and not the exchange order.
		std::sort(best.begin(), best.end());
		DesignMatrix d;
		d.coded.reserve(n + spec.centrePoints);
		for (auto c : best)
			d.coded.push_back(candidates[c]);
		for (std::size_t c = 0; c < spec.centrePoints; ++c)
			d.coded.push_back(std::vector<double>(k, 0.0));
		return d;
	}
}
