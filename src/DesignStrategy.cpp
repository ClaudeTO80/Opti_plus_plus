/** @file DesignStrategy.cpp  @brief Implementation of the design generators declared in DesignStrategy.h. */
#include "DesignStrategy.h"
#include "OptimalDesign.h"

#include "TK4CPP/Sampling/Sobol.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <limits>
#include <numeric>
#include <random>
#include <stdexcept>
#include <string>
#include <utility>

namespace AnalysisGenerator
{
	namespace
	{
		/// Slack allowed on coded values outside [-1, 1] in toPhysical().
		constexpr double tolerance = 1e-12;

		/// Largest number of factors (base plus generated). The defining words are 64-bit masks, and
		/// minWordLength() enumerates the 2^p subsets of p words.
		constexpr std::size_t maxFactors = 20;

		/// Message when @p runs exceeds the budget of @p spec, empty otherwise.
		std::string budgetMessage(std::size_t runs, const DesignSpec& spec)
		{
			if (spec.maxRuns != 0 && runs > spec.maxRuns)
				return "needs " + std::to_string(runs) + " runs, budget is " + std::to_string(spec.maxRuns);
			return {};
		}

		/// Letters of the base factors in @p mask, in increasing order (bit j is letter 'A' + j).
		std::string lettersOf(std::uint64_t mask)
		{
			std::string s;
			for (std::size_t j = 0; mask >> j; ++j)
				if ((mask >> j) & 1u)
					s.push_back(static_cast<char>('A' + j));
			return s;
		}

		/**
		 * @brief Length of the shortest nonempty product of @p words, and how many products reach that length.
		 * @details Each nonempty subset of @p words gives one product, computed as the XOR of the bit masks
		 *          (a letter occurs in the product when it occurs an odd number of times). Two users:
		 *          - FractionalFactorial: each generator word contains its own target bit, so no product is
		 *            empty and the result is the resolution of the design;
		 *          - BlockedFactorial: the block words contain no target bit, so a product can be empty (the
		 *            identity). The result is then 0, which means the words are dependent.
		 *          The function enumerates all 2^n - 1 subsets, so it is meant for the few words of a design.
		 * @return (0, 0) when @p words is empty; otherwise (length, count) with length 0 for dependent words.
		 */
		std::pair<std::size_t, std::size_t> minWordLength(const std::vector<std::uint64_t>& words)
		{
			if (words.empty())
				return { 0, 0 };

			std::size_t best = 0;
			std::size_t count = 0;
			std::vector<std::uint64_t> xr(std::size_t(1) << words.size(), 0);
			for (std::size_t mask = 1; mask < xr.size(); ++mask)
			{
				const auto low = static_cast<std::size_t>(std::countr_zero(mask));
				xr[mask] = xr[mask & (mask - 1)] ^ words[low];
				const auto len = static_cast<std::size_t>(std::popcount(xr[mask]));
				// 'count == 0' (not 'best == 0') marks "nothing seen yet": a zero-length product must be kept
				// even when a nonzero word comes after it.
				if (count == 0 || len < best)
				{
					best = len;
					count = 1;
				}
				else if (len == best)
					++count;
			}
			return { best, count };
		}

		/**
		 * @brief Coded rows of the full two-level factorial on @p k factors.
		 * @details Run r (0 to 2^k - 1) sets factor j to +1 when bit j of r is set and to -1 otherwise, so factor 0
		 *          changes fastest.
		 * @return 2^k rows of k entries each.
		 */
		std::vector<std::vector<double>> factorialRows(std::size_t k)
		{
			std::vector<std::vector<double>> rows;
			rows.reserve(std::size_t(1) << k);
			for (std::size_t r = 0; r < (std::size_t(1) << k); ++r)
			{
				std::vector<double> row(k);
				for (std::size_t j = 0; j < k; ++j)
					row[j] = ((r >> j) & 1u) ? 1.0 : -1.0;
				rows.push_back(std::move(row));
			}
			return rows;
		}

		/// Appends @p centrePoints rows of k zeros (the centre of the coded space) to @p rows.
		void appendCentre(std::vector<std::vector<double>>& rows, std::size_t k, std::size_t centrePoints)
		{
			for (std::size_t c = 0; c < centrePoints; ++c)
				rows.push_back(std::vector<double>(k, 0.0));
		}

		/**
		 * @brief Generators chosen greedily to maximise the resolution of a design with m base and p extra factors (2^m runs).
		 * @details For each extra factor, tries every base word of at least two letters and keeps the one that gives
		 *          the largest resolution, breaking ties by the fewest shortest words. This is a heuristic: it does
		 *          not search all combinations, so it can miss the best design for large p.
		 * @return One "X=<base letters>" string per extra factor X, in letter order.
		 */
		std::vector<std::string> greedyGenerators(std::size_t m, std::size_t p)
		{
			std::vector<std::uint64_t> words;
			std::vector<std::string> out;
			for (std::size_t i = 0; i < p; ++i)
			{
				const std::uint64_t target = std::uint64_t(1) << (m + i);
				bool found = false;
				std::uint64_t bestMask = 0;
				std::size_t bestRes = 0;
				std::size_t bestCount = 0;
				for (std::uint64_t s = 1; s < (std::uint64_t(1) << m); ++s)
				{
					if (std::popcount(s) < 2)
						continue;
					auto trial = words;
					trial.push_back(s | target);
					const auto [res, cnt] = minWordLength(trial);
					if (!found || res > bestRes || (res == bestRes && cnt < bestCount))
					{
						found = true;
						bestMask = s;
						bestRes = res;
						bestCount = cnt;
					}
				}
				words.push_back(bestMask | target);
				out.push_back(std::string(1, static_cast<char>('A' + m + i)) + "=" + lettersOf(bestMask));
			}
			return out;
		}

		/**
		 * @brief Generators that maximise the resolution, found by exhaustive search over distinct base words.
		 * @details Each combination of p distinct base words (at least two letters each) is assigned to the extra
		 *          factors in order. The best combination maximises the resolution, then minimises the number of
		 *          shortest defining words. Falls back to greedyGenerators() when the search would be too large.
		 * @throws std::invalid_argument if p > 0 and there are fewer than p candidate base words.
		 */
		std::vector<std::string> bestGenerators(std::size_t m, std::size_t p)
		{
			constexpr double maxCombinations = 2.0e6;

			std::vector<std::uint64_t> cand;
			for (std::uint64_t s = 1; s < (std::uint64_t(1) << m); ++s)
				if (std::popcount(s) >= 2)
					cand.push_back(s);

			// Number of combinations C(n, p), computed in floating point to avoid overflow.
			double combos = 1.0;
			for (std::size_t i = 0; i < p; ++i)
				combos = combos * double(cand.size() - i) / double(i + 1);
			if (combos > maxCombinations)
				return greedyGenerators(m, p);

			std::vector<std::uint64_t> chosen;  // base words of the current combination
			std::vector<std::uint64_t> bestChosen;
			std::size_t bestRes = 0;
			std::size_t bestCount = 0;
			bool found = false;

			// Recursive enumeration of increasing index sequences: no repeated or permuted combinations.
			auto search = [&](auto& self, std::size_t from) -> void {
				if (chosen.size() == p)
				{
					std::vector<std::uint64_t> words;
					for (std::size_t i = 0; i < p; ++i)
						words.push_back(chosen[i] | (std::uint64_t(1) << (m + i)));
					const auto [res, cnt] = minWordLength(words);
					if (!found || res > bestRes || (res == bestRes && cnt < bestCount))
					{
						found = true;
						bestRes = res;
						bestCount = cnt;
						bestChosen = chosen;
					}
					return;
				}
				for (std::size_t c = from; c < cand.size(); ++c)
				{
					chosen.push_back(cand[c]);
					self(self, c + 1);
					chosen.pop_back();
				}
			};
			search(search, 0);
			if (!found && p > 0)
				throw std::invalid_argument("bestGenerators: not enough base words for " + std::to_string(p) + " generators");

			std::vector<std::string> out;
			for (std::size_t i = 0; i < p; ++i)
				out.push_back(std::string(1, static_cast<char>('A' + m + i)) + "=" + lettersOf(bestChosen[i]));
			return out;
		}

		/// Describes the resolution @p res in words. 0 means no defining word, that is a full factorial.
		std::string resolutionReason(std::size_t res)
		{
			if (res == 0)
				return "full two-level factorial, no aliasing";
			if (res <= 3)
				return "resolution III: main effects are aliased with two-factor interactions";
			if (res == 4)
				return "resolution IV: two-factor interactions are aliased with each other, main effects are clear";
			return "resolution V or higher: main effects and two-factor interactions are not aliased with each other";
		}

		/// Message when @p spec has discrete factors, which only optimal designs accept; empty otherwise.
		std::string continuousOnly(const DesignSpec& spec)
		{
			for (const auto& lv : spec.levels)
				if (!lv.empty())
					return "discrete factors are supported only by optimal designs";
			return {};
		}

		/// Trial division up to sqrt(n). Returns false for n < 2.
		bool isPrime(std::size_t n)
		{
			if (n < 2)
				return false;
			for (std::size_t d = 2; d * d <= n; ++d)
				if (n % d == 0)
					return false;
			return true;
		}

		/**
		 * @brief Paley I conference matrix of order q+1, for a prime q with q = 1 (mod 4).
		 * @details C = [[0, 1'], [1, Q]], where Q is the Jacobsthal matrix Q_ab = chi(b - a) and chi is the quadratic
		 *          character mod q. C is symmetric, has a zero diagonal, +-1 elsewhere, and C'C = q I.
		 * @param q Prime with q = 1 (mod 4). The caller checks this, see DefinitiveScreening::supports().
		 * @return The conference matrix C of order q+1.
		 */
		std::vector<std::vector<double>> paleyConference(std::size_t q)
		{
			std::vector<int> chi(q, -1);
			chi[0] = 0;
			for (std::size_t x = 1; x < q; ++x)
				chi[(x * x) % q] = 1;

			const std::size_t n = q + 1;
			std::vector<std::vector<double>> C(n, std::vector<double>(n, 0.0));
			for (std::size_t j = 1; j < n; ++j)
			{
				C[0][j] = 1.0;
				C[j][0] = 1.0;
			}
			for (std::size_t a = 0; a < q; ++a)
				for (std::size_t b = 0; b < q; ++b)
					C[a + 1][b + 1] = static_cast<double>(chi[(b + q - a) % q]);
			return C;
		}

		/// Plackett-Burman generator rows: the first N-1 entries of the cyclic row, '+' = +1, '-' = -1.
		struct PlackettBurmanRow
		{
			std::size_t runs;
			const char* generator;
		};

		/// Generators of the Plackett-Burman designs with N = 8, 12, 20 and 24 runs.
		constexpr PlackettBurmanRow plackettBurmanTable[] = {
			{ 8, "+++-+--" },
			{ 12, "++-+++---+-" },
			{ 20, "++--++++-+-+----++-" },
			{ 24, "+++++-+-++--++--+-+----" },
		};
	}

	DesignMatrix DesignStrategy::generate(const DesignSpec& spec) const
	{
		const std::string why = incompatibility(spec);
		if (!why.empty())
			throw std::invalid_argument(name() + ": " + why);
		return build(spec);
	}

	/**
	 * @details Generator i (for the factor letter 'A' + baseFactors + i) is stored as one defining word: the bit of
	 *          that factor together with the bits of its base letters. The masks drive build() and resolution().
	 */
	FractionalFactorial::FractionalFactorial(std::size_t baseFactors, std::vector<std::string> generators)
		: baseFactors_(baseFactors), generators_(generators)
	{
		if (baseFactors_ < 1 || baseFactors_ + generators.size() > maxFactors)
			throw std::invalid_argument("FractionalFactorial: needs between 1 and " + std::to_string(maxFactors) + " factors in total");

		for (std::size_t i = 0; i < generators.size(); ++i)
		{
			const std::string& g = generators[i];
			const char target = static_cast<char>('A' + baseFactors_ + i);
			if (g.size() < 3 || g[0] != target || g[1] != '=')
				throw std::invalid_argument("FractionalFactorial: generator '" + g + "' must have the form " + target + "=<base letters>");

			std::uint64_t word = std::uint64_t(1) << (baseFactors_ + i);
			std::size_t count = 0;
			for (std::size_t c = 2; c < g.size(); ++c)
			{
				const int j = g[c] - 'A';
				if (j < 0 || static_cast<std::size_t>(j) >= baseFactors_)
					throw std::invalid_argument("FractionalFactorial: generator '" + g + "' uses '" + g[c] + "', which is not a base factor");
				const std::uint64_t bit = std::uint64_t(1) << j;
				if (word & bit)
					throw std::invalid_argument("FractionalFactorial: generator '" + g + "' repeats a letter");
				word |= bit;
				++count;
			}
			if (count < 2)
				throw std::invalid_argument("FractionalFactorial: generator '" + g + "' needs at least two base letters");
			masks_.push_back(word);
		}
	}

	std::string FractionalFactorial::name() const
	{
		return masks_.empty() ? "two-level-factorial" : "fractional-factorial";
	}

	std::size_t FractionalFactorial::resolution() const
	{
		return minWordLength(masks_).first;
	}

	std::string FractionalFactorial::incompatibility(const DesignSpec& spec) const
	{
		if (auto msg = continuousOnly(spec); !msg.empty())
			return msg;
		if (spec.numFactors() != numFactors())
			return "designed for " + std::to_string(numFactors()) + " factors, problem has " + std::to_string(spec.numFactors());
		// Every two-level factorial run sets each factor to one of its bounds.
		if (!spec.extremeCornersAllowed)
			return "every run sets all factors to a bound, which is not allowed";
		return budgetMessage((std::size_t(1) << baseFactors_) + spec.centrePoints, spec);
	}

	/**
	 * @details The first baseFactors columns are the full factorial in the same order as factorialRows(). Each generated
	 *          column is the product of the base columns in its defining word. resolution is the length of the shortest
	 *          defining word. Centre points are appended last.
	 */
	DesignMatrix FractionalFactorial::build(const DesignSpec& spec) const
	{
		const std::size_t m = baseFactors_;
		const std::size_t k = numFactors();

		DesignMatrix d;
		d.resolution = resolution();
		d.coded.reserve((std::size_t(1) << m) + spec.centrePoints);

		for (std::size_t r = 0; r < (std::size_t(1) << m); ++r)
		{
			std::vector<double> row(k, 0.0);
			for (std::size_t j = 0; j < m; ++j)
				row[j] = ((r >> j) & 1u) ? 1.0 : -1.0;
			for (std::size_t i = 0; i < masks_.size(); ++i)
			{
				double v = 1.0;
				for (std::size_t j = 0; j < m; ++j)
					if ((masks_[i] >> j) & 1u)
						v *= row[j];
				row[m + i] = v;
			}
			d.coded.push_back(std::move(row));
		}
		appendCentre(d.coded, k, spec.centrePoints);
		return d;
	}

	/// The cube is a full 2^k factorial, so it includes the corners: rejected when extremeCornersAllowed is false.
	std::string CentralCompositeFaced::incompatibility(const DesignSpec& spec) const
	{
		if (auto msg = continuousOnly(spec); !msg.empty())
			return msg;
		const std::size_t k = spec.numFactors();
		if (k < 2)
			return "needs at least 2 factors";
		if (!spec.extremeCornersAllowed)
			return "its cube includes the corners, which are not allowed";
		return budgetMessage((std::size_t(1) << k) + 2 * k + spec.centrePoints, spec);
	}

	/// Rows: the 2^k cube corners, then the 2k axial points (factor i at -1 and at +1, the others 0), then the centre points.
	DesignMatrix CentralCompositeFaced::build(const DesignSpec& spec) const
	{
		const std::size_t k = spec.numFactors();
		DesignMatrix d;
		d.coded = factorialRows(k);
		// Face-centred: the axial points sit at +-1, on the faces of the cube.
		for (std::size_t i = 0; i < k; ++i)
			for (double s : { -1.0, 1.0 })
			{
				std::vector<double> row(k, 0.0);
				row[i] = s;
				d.coded.push_back(std::move(row));
			}
		appendCentre(d.coded, k, spec.centrePoints);
		return d;
	}

	CentralComposite::CentralComposite(double alpha) : alpha_(alpha)
	{
		if (!std::isfinite(alpha) || alpha < 1.0)
			throw std::invalid_argument("CentralComposite: alpha must be finite and at least 1");
	}

	double CentralComposite::rotatableAlpha(std::size_t cubeRuns)
	{
		if (cubeRuns == 0)
			throw std::invalid_argument("CentralComposite::rotatableAlpha: needs at least one cube run");
		return std::pow(static_cast<double>(cubeRuns), 0.25);
	}

	double CentralComposite::orthogonalAlpha(std::size_t cubeRuns, std::size_t totalRuns)
	{
		if (cubeRuns == 0 || totalRuns <= cubeRuns)
			throw std::invalid_argument("CentralComposite::orthogonalAlpha: needs 0 < cubeRuns < totalRuns");
		// (F + 2 alpha^2)^2 = F N  =>  alpha^2 = (sqrt(F N) - F) / 2, which is positive because N > F.
		const double f = static_cast<double>(cubeRuns);
		const double n = static_cast<double>(totalRuns);
		return std::sqrt((std::sqrt(f * n) - f) / 2.0);
	}

	std::string CentralComposite::incompatibility(const DesignSpec& spec) const
	{
		if (auto msg = continuousOnly(spec); !msg.empty())
			return msg;
		const std::size_t k = spec.numFactors();
		if (k < 2)
			return "needs at least 2 factors";
		// With alpha = 1 the cube is at the bounds, so its corners set every factor to a bound.
		if (alpha_ == 1.0 && !spec.extremeCornersAllowed)
			return "with alpha = 1 the cube includes the corners, which are not allowed";
		return budgetMessage((std::size_t(1) << k) + 2 * k + spec.centrePoints, spec);
	}

	/// Cube rows at +-1/alpha, then the axial rows at +-1 on each factor, then the centre points.
	DesignMatrix CentralComposite::build(const DesignSpec& spec) const
	{
		const std::size_t k = spec.numFactors();
		DesignMatrix d;
		d.coded = factorialRows(k);
		for (auto& row : d.coded)
			for (double& v : row)
				v /= alpha_;
		for (std::size_t i = 0; i < k; ++i)
			for (double s : { -1.0, 1.0 })
			{
				std::vector<double> row(k, 0.0);
				row[i] = s;
				d.coded.push_back(std::move(row));
			}
		appendCentre(d.coded, k, spec.centrePoints);
		return d;
	}

	ThreeLevelFractionalFactorial::ThreeLevelFractionalFactorial(std::size_t baseFactors,
	                                                             std::vector<std::string> generators)
		: baseFactors_(baseFactors), generators_(std::move(generators))
	{
		if (baseFactors_ == 0 || baseFactors_ > 10)
			throw std::invalid_argument("ThreeLevelFractionalFactorial: base factors must be between 1 and 10");
		if (baseFactors_ + generators_.size() > maxFactors)
			throw std::invalid_argument("ThreeLevelFractionalFactorial: at most " + std::to_string(maxFactors) +
			                            " factors");

		for (std::size_t i = 0; i < generators_.size(); ++i)
		{
			const std::string& g = generators_[i];
			const char target = static_cast<char>('A' + baseFactors_ + i);
			const std::string where = "ThreeLevelFractionalFactorial: generator '" + g + "': ";
			if (g.size() < 3 || g[0] != target || g[1] != '=')
				throw std::invalid_argument(where + "expected the next free letter '" + std::string(1, target) +
				                            "', then '=' and the base letters");

			std::vector<Term> terms;
			std::vector<bool> used(baseFactors_, false);
			int sign = 1;
			bool pendingSign = false;
			for (std::size_t c = 2; c < g.size(); ++c)
			{
				const char ch = g[c];
				if (ch == '+' || ch == '-')
				{
					if (pendingSign)
						throw std::invalid_argument(where + "two signs in a row");
					sign = ch == '+' ? 1 : -1;
					pendingSign = true;
					continue;
				}
				const bool isBase = ch >= 'A' && static_cast<std::size_t>(ch - 'A') < baseFactors_;
				if (!isBase)
					throw std::invalid_argument(where + "'" + std::string(1, ch) + "' is not a base factor");
				const auto f = static_cast<std::size_t>(ch - 'A');
				if (used[f])
					throw std::invalid_argument(where + "letter '" + std::string(1, ch) + "' used twice");
				used[f] = true;
				terms.push_back({ f, sign });
				sign = 1;
				pendingSign = false;
			}
			if (pendingSign)
				throw std::invalid_argument(where + "a sign without a letter");
			if (terms.empty())
				throw std::invalid_argument(where + "no base letters on the right-hand side");
			terms_.push_back(std::move(terms));
		}
	}

	std::vector<std::vector<double>> ThreeLevelFractionalFactorial::fraction() const
	{
		const std::size_t m = baseFactors_;
		std::size_t runs = 1;
		for (std::size_t j = 0; j < m; ++j)
			runs *= 3;

		std::vector<std::vector<double>> rows;
		rows.reserve(runs);
		for (std::size_t r = 0; r < runs; ++r)
		{
			// Mixed-radix digits of r: the first base factor varies fastest. Levels 0, 1, 2 are the coded -1, 0, +1.
			std::vector<int> level(m);
			std::size_t rest = r;
			for (std::size_t j = 0; j < m; ++j)
			{
				level[j] = static_cast<int>(rest % 3);
				rest /= 3;
			}
			std::vector<double> row(numFactors(), 0.0);
			for (std::size_t j = 0; j < m; ++j)
				row[j] = level[j] - 1.0;
			for (std::size_t i = 0; i < terms_.size(); ++i)
			{
				int s = 0;
				for (const Term& t : terms_[i])
					s += t.sign * level[t.factor];
				s = ((s % 3) + 3) % 3;  // arithmetic modulo 3
				row[m + i] = s - 1.0;
			}
			rows.push_back(std::move(row));
		}
		return rows;
	}

	std::string ThreeLevelFractionalFactorial::incompatibility(const DesignSpec& spec) const
	{
		if (auto msg = continuousOnly(spec); !msg.empty())
			return msg;
		if (spec.numFactors() != numFactors())
			return "designed for " + std::to_string(numFactors()) + " factors, problem has " +
			       std::to_string(spec.numFactors());
		if (!spec.extremeCornersAllowed)
			for (const auto& row : fraction())
				if (std::all_of(row.begin(), row.end(), [](double v) { return std::fabs(v) == 1.0; }))
					return "some runs set all factors to a bound, which is not allowed";
		std::size_t runs = 1;
		for (std::size_t j = 0; j < baseFactors_; ++j)
			runs *= 3;
		return budgetMessage(runs + spec.centrePoints, spec);
	}

	DesignMatrix ThreeLevelFractionalFactorial::build(const DesignSpec& spec) const
	{
		DesignMatrix d;
		d.coded = fraction();
		appendCentre(d.coded, numFactors(), spec.centrePoints);
		return d;
	}

	std::string BoxBehnken::incompatibility(const DesignSpec& spec) const
	{
		if (auto msg = continuousOnly(spec); !msg.empty())
			return msg;
		const std::size_t k = spec.numFactors();
		if (k < 3)
			return "needs at least 3 factors";
		return budgetMessage(2 * k * (k - 1) + spec.centrePoints, spec);
	}

	/// Rows: for every pair of factors (i < j), the four (+-1, +-1) combinations of those two, the others at 0; then the centre points.
	DesignMatrix BoxBehnken::build(const DesignSpec& spec) const
	{
		const std::size_t k = spec.numFactors();
		DesignMatrix d;
		// One 2^2 factorial for every pair of factors, the others at their centre value.
		for (std::size_t i = 0; i < k; ++i)
			for (std::size_t j = i + 1; j < k; ++j)
				for (double a : { -1.0, 1.0 })
					for (double b : { -1.0, 1.0 })
					{
						std::vector<double> row(k, 0.0);
						row[i] = a;
						row[j] = b;
						d.coded.push_back(std::move(row));
					}
		appendCentre(d.coded, k, spec.centrePoints);
		return d;
	}

	std::size_t PlackettBurman::runsFor(std::size_t k)
	{
		for (const auto& row : plackettBurmanTable)
			if (row.runs - 1 >= k)
				return row.runs;
		return 0;
	}

	std::string PlackettBurman::incompatibility(const DesignSpec& spec) const
	{
		if (auto msg = continuousOnly(spec); !msg.empty())
			return msg;
		const std::size_t k = spec.numFactors();
		if (k < 1)
			return "needs at least 1 factor";
		const std::size_t runs = runsFor(k);
		if (runs == 0)
			return "no tabulated Plackett-Burman design has " + std::to_string(k) + " columns (the table goes up to " +
			       std::to_string(plackettBurmanTable[std::size(plackettBurmanTable) - 1].runs - 1) + ")";
		// Every run of a Plackett-Burman design sets each factor to +1 or -1.
		if (!spec.extremeCornersAllowed)
			return "every run sets all factors to a bound, which is not allowed";
		return budgetMessage(runs + spec.centrePoints, spec);
	}

	/// Rows: for r = 0 to N-2, the first k entries of the r-th cyclic shift of the generator; then an all-minus run; then the centre points. The resolution is 3.
	DesignMatrix PlackettBurman::build(const DesignSpec& spec) const
	{
		const std::size_t k = spec.numFactors();
		const std::size_t runs = runsFor(k);
		const std::size_t cols = runs - 1;

		const char* generator = nullptr;
		for (const auto& row : plackettBurmanTable)
			if (row.runs == runs)
				generator = row.generator;

		DesignMatrix d;
		d.resolution = 3;
		d.coded.reserve(runs + spec.centrePoints);
		// The N-1 rows are the cyclic shifts of the generator; the last run sets every factor to -1.
		for (std::size_t r = 0; r < cols; ++r)
		{
			std::vector<double> row(k);
			for (std::size_t j = 0; j < k; ++j)
				row[j] = generator[(j + r) % cols] == '+' ? 1.0 : -1.0;
			d.coded.push_back(std::move(row));
		}
		d.coded.push_back(std::vector<double>(k, -1.0));
		appendCentre(d.coded, k, spec.centrePoints);
		return d;
	}

	bool DefinitiveScreening::supports(std::size_t k)
	{
		if (k < 2)
			return false;
		const std::size_t q = k - 1;
		return isPrime(q) && q % 4 == 1;
	}

	std::string DefinitiveScreening::incompatibility(const DesignSpec& spec) const
	{
		if (auto msg = continuousOnly(spec); !msg.empty())
			return msg;
		const std::size_t k = spec.numFactors();
		if (!supports(k))
			return "needs k = q+1 factors with q a prime, q = 1 (mod 4), for the Paley I conference matrix; k = " +
			       std::to_string(k) + " is not supported";
		// No run sets every factor to a bound: each row of C has one zero entry.
		return budgetMessage(2 * k + 1 + spec.centrePoints, spec);
	}

	DesignMatrix DefinitiveScreening::build(const DesignSpec& spec) const
	{
		const std::size_t k = spec.numFactors();
		const auto C = paleyConference(k - 1);

		DesignMatrix d;
		d.coded.reserve(2 * k + 1 + spec.centrePoints);
		// Rows: C, its foldover -C, then 1 + spec.centrePoints centre rows. Zeros are written as +0.0, not -0.0.
		for (const auto& row : C)
			d.coded.push_back(row);
		for (const auto& row : C)
		{
			std::vector<double> neg(k);
			for (std::size_t j = 0; j < k; ++j)
				neg[j] = row[j] == 0.0 ? 0.0 : -row[j];
			d.coded.push_back(std::move(neg));
		}
		appendCentre(d.coded, k, 1 + spec.centrePoints);
		return d;
	}

	MaximinLatinHypercube::MaximinLatinHypercube(std::size_t runs, std::uint32_t seed, std::size_t restarts,
	                                             Criterion criterion, double phiExponent)
		: runs_(runs), seed_(seed), restarts_(restarts), criterion_(criterion), phiExponent_(phiExponent)
	{
		if (runs_ < 2)
			throw std::invalid_argument("MaximinLatinHypercube: needs at least 2 runs");
		if (restarts_ == 0)
			throw std::invalid_argument("MaximinLatinHypercube: restarts must be at least 1");
		if (!(phiExponent_ > 0.0) || !std::isfinite(phiExponent_))
			throw std::invalid_argument("MaximinLatinHypercube: phi_p exponent must be positive and finite");
	}

	double MaximinLatinHypercube::phiP(const std::vector<std::vector<double>>& rows, double p)
	{
		if (rows.size() < 2)
			return 0.0;
		std::vector<double> dist;
		dist.reserve(rows.size() * (rows.size() - 1) / 2);
		for (std::size_t a = 0; a < rows.size(); ++a)
			for (std::size_t b = a + 1; b < rows.size(); ++b)
			{
				double d2 = 0.0;
				for (std::size_t j = 0; j < rows[a].size(); ++j)
				{
					const double diff = rows[a][j] - rows[b][j];
					d2 += diff * diff;
				}
				dist.push_back(std::sqrt(d2));
			}
		const double dmin = *std::min_element(dist.begin(), dist.end());
		if (dmin == 0.0)
			return std::numeric_limits<double>::infinity();
		// (sum d^-p)^(1/p) = dmin^-1 * (sum (dmin/d)^p)^(1/p): every term is at most 1, so nothing overflows.
		double s = 0.0;
		for (double d : dist)
			s += std::pow(dmin / d, p);
		return std::pow(s, 1.0 / p) / dmin;
	}

	double MaximinLatinHypercube::minimumDistance(const std::vector<std::vector<double>>& rows)
	{
		if (rows.size() < 2)
			return 0.0;
		double best = std::numeric_limits<double>::infinity();
		for (std::size_t a = 0; a < rows.size(); ++a)
			for (std::size_t b = a + 1; b < rows.size(); ++b)
			{
				double d2 = 0.0;
				for (std::size_t j = 0; j < rows[a].size(); ++j)
				{
					const double diff = rows[a][j] - rows[b][j];
					d2 += diff * diff;
				}
				best = std::min(best, d2);
			}
		return std::sqrt(best);
	}

	std::string MaximinLatinHypercube::incompatibility(const DesignSpec& spec) const
	{
		if (auto msg = continuousOnly(spec); !msg.empty())
			return msg;
		if (spec.numFactors() < 1)
			return "needs at least 1 factor";
		return budgetMessage(runs_ + spec.centrePoints, spec);
	}

	/**
	 * @details Runs restarts_ independent starts. Each start is a random Latin hypercube, improved by up to
	 *          swapsPerStart random swaps inside one column. A draw with equal rows is skipped. The start with the best
	 *          score is kept, and the centre points are appended. The score is the minimum distance (Criterion::MaxMin)
	 *          or minus phi_p (Criterion::PhiP).
	 */
	DesignMatrix MaximinLatinHypercube::build(const DesignSpec& spec) const
	{
		// Local search budget per start: swap attempts. Each swap is kept only if it does not reduce the score.
		constexpr std::size_t swapsPerStart = 200;

		const std::size_t k = spec.numFactors();
		const std::size_t n = runs_;
		std::mt19937 rng(seed_);
		std::uniform_real_distribution<double> jitter(0.0, 1.0);
		std::uniform_int_distribution<std::size_t> pickRow(0, n - 1);
		std::uniform_int_distribution<std::size_t> pickColumn(0, k - 1);

		// Score to maximise: the minimum distance, or minus phi_p, so that a larger score is always better.
		auto score = [this](const std::vector<std::vector<double>>& X) -> double {
			if (criterion_ == Criterion::MaxMin)
				return minimumDistance(X);
			return -phiP(X, phiExponent_);
		};

		std::vector<std::vector<double>> best;
		double bestDistance = -std::numeric_limits<double>::infinity();

		for (std::size_t r = 0; r < restarts_; ++r)
		{
			// Random Latin hypercube: each column visits every stratum once, with a uniform jitter inside it.
			std::vector<std::vector<double>> X(n, std::vector<double>(k, 0.0));
			std::vector<std::size_t> perm(n);
			for (std::size_t j = 0; j < k; ++j)
			{
				std::iota(perm.begin(), perm.end(), std::size_t(0));
				std::shuffle(perm.begin(), perm.end(), rng);
				for (std::size_t i = 0; i < n; ++i)
					X[i][j] = -1.0 + 2.0 * (static_cast<double>(perm[i]) + jitter(rng)) / static_cast<double>(n);
			}

			double current = score(X);
			for (std::size_t s = 0; s < swapsPerStart; ++s)
			{
				const std::size_t j = pickColumn(rng);
				const std::size_t a = pickRow(rng);
				std::size_t b = pickRow(rng);
				if (a == b)
					continue;
				std::swap(X[a][j], X[b][j]);  // Swapping two entries of a column keeps it a permutation of the strata.
				const double candidate = score(X);
				if (candidate >= current)
					current = candidate;
				else
					std::swap(X[a][j], X[b][j]);
			}

			if (current > bestDistance)
			{
				bestDistance = current;
				best = X;
			}
		}

		DesignMatrix d;
		d.coded = std::move(best);
		d.coded.reserve(n + spec.centrePoints);
		appendCentre(d.coded, k, spec.centrePoints);
		return d;
	}

	SobolSequence::SobolSequence(std::size_t runs) : runs_(runs)
	{
		if (runs_ == 0)
			throw std::invalid_argument("SobolSequence: needs at least 1 run");
	}

	std::string SobolSequence::incompatibility(const DesignSpec& spec) const
	{
		if (auto msg = continuousOnly(spec); !msg.empty())
			return msg;
		if (spec.numFactors() < 1)
			return "needs at least 1 factor";
		if (spec.numFactors() > TK4CPP::Sampling::Sobol::maxDimension)
			return "supports at most " + std::to_string(TK4CPP::Sampling::Sobol::maxDimension) + " factors";
		return budgetMessage(runs_ + spec.centrePoints, spec);
	}

	/// Rows: runs_ Sobol points of [0, 1)^k mapped to [-1, 1)^k, then the centre points. One point more is generated and its first point is discarded.
	DesignMatrix SobolSequence::build(const DesignSpec& spec) const
	{
		const std::size_t k = spec.numFactors();
		// One extra point: the origin, which is dropped below.
		auto points = TK4CPP::Sampling::Sobol::generate(k, runs_ + 1);
		if (!points)
			throw std::runtime_error("SobolSequence: " + points.error().message);

		DesignMatrix d;
		d.coded.reserve(runs_ + spec.centrePoints);
		for (std::size_t i = 1; i < points->size(); ++i)
		{
			std::vector<double> row((*points)[i].size());
			for (std::size_t j = 0; j < row.size(); ++j)
				row[j] = 2.0 * (*points)[i][j] - 1.0;  // [0, 1) -> [-1, 1)
			d.coded.push_back(std::move(row));
		}
		appendCentre(d.coded, k, spec.centrePoints);
		return d;
	}

	TaguchiArray::TaguchiArray(Table table) : table_(table) {}

	std::string TaguchiArray::name() const
	{
		if (table_ == Table::L8)
			return "taguchi-l8";
		if (table_ == Table::L9)
			return "taguchi-l9";
		return "taguchi-l12";
	}

	std::size_t TaguchiArray::runs() const
	{
		if (table_ == Table::L8)
			return 8;
		if (table_ == Table::L9)
			return 9;
		return 12;
	}

	std::size_t TaguchiArray::columns() const
	{
		if (table_ == Table::L8)
			return 7;
		if (table_ == Table::L9)
			return 4;
		return 11;
	}

	std::size_t TaguchiArray::levels() const
	{
		return table_ == Table::L9 ? 3 : 2;
	}

	std::size_t TaguchiArray::interactionColumn(std::size_t i, std::size_t j) const
	{
		if (table_ != Table::L8)
			throw std::logic_error("TaguchiArray::interactionColumn: only L8 has an interaction table");
		if (i >= columns() || j >= columns() || i == j)
			throw std::out_of_range("TaguchiArray::interactionColumn: columns must be distinct and below " +
			                        std::to_string(columns()));
		// Product of the +-1 columns c1 and c2 is the column whose 1-based index is c1 XOR c2 (Walsh functions).
		return ((i + 1) ^ (j + 1)) - 1;
	}

	std::string TaguchiArray::incompatibility(const DesignSpec& spec) const
	{
		if (auto msg = continuousOnly(spec); !msg.empty())
			return msg;
		const std::size_t k = spec.numFactors();
		if (k < 1)
			return "needs at least 1 factor";
		if (k > columns())
			return name() + " has " + std::to_string(columns()) + " columns, problem has " + std::to_string(k) + " factors";
		// Two-level arrays set every factor to +-1, that is to a bound, in every run.
		if (levels() == 2 && !spec.extremeCornersAllowed)
			return "every run sets all factors to a bound, which is not allowed";
		return budgetMessage(runs() + spec.centrePoints, spec);
	}

	/// Rows of the array selected at construction, coded as described in the class, then the centre points. L8 and L12 set resolution to 3; L9 leaves it at 0.
	DesignMatrix TaguchiArray::build(const DesignSpec& spec) const
	{
		const std::size_t k = spec.numFactors();
		DesignMatrix d;
		d.coded.reserve(runs() + spec.centrePoints);

		if (table_ == Table::L8)
		{
			// Run r (0..7) and column c (1..7): sign (-1)^popcount(c & r). Orthogonal, and products give XOR columns.
			d.resolution = 3;
			for (std::size_t r = 0; r < 8; ++r)
			{
				std::vector<double> row(k);
				for (std::size_t j = 0; j < k; ++j)
					row[j] = (std::popcount((j + 1) & r) & 1) ? -1.0 : 1.0;
				d.coded.push_back(std::move(row));
			}
		}
		else if (table_ == Table::L9)
		{
			// Runs are the pairs (a, b) of Z_3^2; columns are the four projective points (1,0), (0,1), (1,1), (1,2).
			constexpr std::size_t coef[4][2] = { { 1, 0 }, { 0, 1 }, { 1, 1 }, { 1, 2 } };
			for (std::size_t r = 0; r < 9; ++r)
			{
				const std::size_t a = r / 3;
				const std::size_t b = r % 3;
				std::vector<double> row(k);
				for (std::size_t j = 0; j < k; ++j)
					row[j] = static_cast<double>((coef[j][0] * a + coef[j][1] * b) % 3) - 1.0;  // 0,1,2 -> -1,0,+1
				d.coded.push_back(std::move(row));
			}
		}
		else
		{
			// Plackett-Burman N = 12 rows, as in PlackettBurman::build, plus the all-minus last run.
			d.resolution = 3;
			const char* generator = nullptr;
			for (const auto& row : plackettBurmanTable)
				if (row.runs == 12)
					generator = row.generator;
			const std::size_t cols = 11;
			for (std::size_t r = 0; r < cols; ++r)
			{
				std::vector<double> row(k);
				for (std::size_t j = 0; j < k; ++j)
					row[j] = generator[(j + r) % cols] == '+' ? 1.0 : -1.0;
				d.coded.push_back(std::move(row));
			}
			d.coded.push_back(std::vector<double>(k, -1.0));
		}

		appendCentre(d.coded, k, spec.centrePoints);
		return d;
	}

	BlockedFactorial::BlockedFactorial(std::size_t factors, std::vector<std::string> blockWords)
		: factors_(factors)
	{
		if (factors_ < 1 || factors_ > maxFactors)
			throw std::invalid_argument("BlockedFactorial: needs between 1 and " + std::to_string(maxFactors) + " factors");
		for (const auto& w : blockWords)
		{
			if (w.empty())
				throw std::invalid_argument("BlockedFactorial: empty block word");
			std::uint64_t mask = 0;
			for (char ch : w)
			{
				const int j = ch - 'A';
				if (j < 0 || static_cast<std::size_t>(j) >= factors_)
					throw std::invalid_argument("BlockedFactorial: block word '" + w + "' uses '" + std::string(1, ch) +
					                            "', which is not a factor");
				const std::uint64_t bit = std::uint64_t(1) << j;
				if (mask & bit)
					throw std::invalid_argument("BlockedFactorial: block word '" + w + "' repeats a letter");
				mask |= bit;
			}
			masks_.push_back(mask);
		}
	}

	std::string BlockedFactorial::incompatibility(const DesignSpec& spec) const
	{
		if (auto msg = continuousOnly(spec); !msg.empty())
			return msg;
		if (spec.numFactors() != factors_)
			return "designed for " + std::to_string(factors_) + " factors, problem has " + std::to_string(spec.numFactors());
		// Every two-level factorial run sets each factor to one of its bounds.
		if (!spec.extremeCornersAllowed)
			return "every run sets all factors to a bound, which is not allowed";
		if (!masks_.empty())
		{
			// Shortest nonempty product of block words: 0 means the words are dependent.
			const std::size_t shortest = minWordLength(masks_).first;
			if (shortest == 0)
				return "block words are dependent: a nonempty product of them is the identity";
			if (shortest < 3)
				return "a product of block words has " + std::to_string(shortest) +
				       " letter(s), which confounds a main effect or a two-factor interaction with blocks";
		}
		return budgetMessage((std::size_t(1) << factors_) + spec.centrePoints, spec);
	}

	/// Rows: the 2^k factorial, each with the block index given by its block words. The centre points follow, assigned to the blocks round-robin (group = c mod blocks()).
	DesignMatrix BlockedFactorial::build(const DesignSpec& spec) const
	{
		const std::size_t k = factors_;
		const std::size_t b = masks_.size();

		DesignMatrix d;
		d.coded = factorialRows(k);
		d.group.reserve(d.coded.size() + spec.centrePoints);
		for (const auto& row : d.coded)
		{
			// Block bit i is set when the product of the coded values of block word i is -1.
			std::size_t block = 0;
			for (std::size_t i = 0; i < b; ++i)
			{
				std::size_t negatives = 0;
				for (std::size_t j = 0; j < k; ++j)
					if (((masks_[i] >> j) & 1u) && row[j] < 0.0)
						++negatives;
				if (negatives % 2 == 1)
					block |= std::size_t(1) << i;
			}
			d.group.push_back(block);
		}
		// Centre runs, dealt to the blocks in turn.
		for (std::size_t c = 0; c < spec.centrePoints; ++c)
		{
			d.coded.push_back(std::vector<double>(k, 0.0));
			d.group.push_back(c % blocks());
		}
		return d;
	}

	SplitPlotFactorial::SplitPlotFactorial(std::size_t hardFactors, std::size_t easyFactors, std::uint32_t seed)
		: hardFactors_(hardFactors), easyFactors_(easyFactors), seed_(seed)
	{
		if (hardFactors_ < 1 || easyFactors_ < 1)
			throw std::invalid_argument("SplitPlotFactorial: needs at least one hard-to-change and one easy-to-change factor");
		if (hardFactors_ + easyFactors_ > maxFactors)
			throw std::invalid_argument("SplitPlotFactorial: needs at most " + std::to_string(maxFactors) + " factors in total");
	}

	std::string SplitPlotFactorial::incompatibility(const DesignSpec& spec) const
	{
		if (auto msg = continuousOnly(spec); !msg.empty())
			return msg;
		const std::size_t k = hardFactors_ + easyFactors_;
		if (spec.numFactors() != k)
			return "designed for " + std::to_string(k) + " factors, problem has " + std::to_string(spec.numFactors());
		// A centre run would belong to one whole plot only, which breaks the full subplot factorial in each.
		if (spec.centrePoints > 0)
			return "centre points are not supported by split-plot designs";
		// The full factorial sets every factor to a bound in some run.
		if (!spec.extremeCornersAllowed)
			return "every run sets all factors to a bound, which is not allowed";
		return budgetMessage(std::size_t(1) << k, spec);
	}

	/// Whole plots are the 2^h hard-factor rows in a random order drawn from seed_. Inside each whole plot the 2^e easy-factor rows follow in their own random order. group holds the whole-plot index of each run.
	DesignMatrix SplitPlotFactorial::build(const DesignSpec& /*spec*/) const
	{
		const std::size_t h = hardFactors_;
		const std::size_t e = easyFactors_;
		const auto hardRows = factorialRows(h);
		const auto easyRows = factorialRows(e);

		std::mt19937 rng(seed_);
		std::vector<std::size_t> wholePlotOrder(hardRows.size());
		std::iota(wholePlotOrder.begin(), wholePlotOrder.end(), std::size_t(0));
		std::shuffle(wholePlotOrder.begin(), wholePlotOrder.end(), rng);

		DesignMatrix d;
		d.coded.reserve(hardRows.size() * easyRows.size());
		d.group.reserve(hardRows.size() * easyRows.size());
		std::vector<std::size_t> subplotOrder(easyRows.size());
		for (std::size_t g = 0; g < wholePlotOrder.size(); ++g)
		{
			// Hard factors are set once for the whole plot; the easy factors are reset inside it, in random order.
			std::iota(subplotOrder.begin(), subplotOrder.end(), std::size_t(0));
			std::shuffle(subplotOrder.begin(), subplotOrder.end(), rng);
			const auto& hard = hardRows[wholePlotOrder[g]];
			for (std::size_t s : subplotOrder)
			{
				std::vector<double> row(h + e);
				for (std::size_t j = 0; j < h; ++j)
					row[j] = hard[j];
				for (std::size_t j = 0; j < e; ++j)
					row[h + j] = easyRows[s][j];
				d.coded.push_back(std::move(row));
				d.group.push_back(g);
			}
		}
		return d;
	}

	std::vector<std::vector<double>> toPhysical(const DesignMatrix& design,
	                                            const std::vector<std::pair<double, double>>& bounds)
	{
		const std::size_t k = bounds.size();
		std::vector<std::vector<double>> x;
		x.reserve(design.runs());

		for (const auto& row : design.coded)
		{
			if (row.size() != k)
				throw std::invalid_argument("toPhysical: design has " + std::to_string(row.size()) +
				                            " factors, bounds have " + std::to_string(k));
			std::vector<double> point(k);
			for (std::size_t j = 0; j < k; ++j)
			{
				const double c = row[j];
				// Coded values within the tolerance of [-1, 1] are accepted; the code below maps them onto the bounds.
				if (!(c >= -1.0 - tolerance && c <= 1.0 + tolerance))
					throw std::invalid_argument("toPhysical: coded value " + std::to_string(c) + " lies outside [-1, 1]");
				const double lb = bounds[j].first;
				const double ub = bounds[j].second;
				// Endpoints are returned exactly, so that they satisfy the bounds of Problem.
				if (c <= -1.0)
					point[j] = lb;
				else if (c >= 1.0)
					point[j] = ub;
				else
					point[j] = lb + (c + 1.0) * 0.5 * (ub - lb);
			}
			x.push_back(std::move(point));
		}
		return x;
	}

	std::vector<Recommendation> recommend(const DesignSpec& spec)
	{
		std::vector<Recommendation> out;
		const std::size_t k = spec.numFactors();
		if (k == 0)
			return out;

		auto add = [&](std::shared_ptr<const DesignStrategy> strategy, std::string reason) {
			if (!strategy->incompatibility(spec).empty())
				return;
			const std::size_t runs = strategy->generate(spec).runs();
			out.push_back({ std::move(strategy), runs, std::move(reason) });
		};

		if (spec.goal == Goal::Screening || spec.goal == Goal::Linear)
		{
			// Largest 2^m that fits the budget, so p = k - m is as small as the budget allows. The generator search then maximises the resolution.
			std::size_t m = k;
			if (spec.maxRuns != 0)
				while (m > 0 && (std::size_t(1) << m) + spec.centrePoints > spec.maxRuns)
					--m;
			const std::size_t p = k - m;
			if (m == 0 || (p > 0 && m < 2))
				// No fractional design: the budget is too small, or m < 2 with p > 0 (a generator needs two base letters).
				return out;

			auto gens = bestGenerators(m, p);
			auto strategy = std::make_shared<FractionalFactorial>(m, gens);
			const std::size_t res = strategy->resolution();
			add(strategy, (p == 0 ? std::string("full two-level factorial") : "2^(k-p) fractional factorial, " + resolutionReason(res)));
		}
		else
		{
			// Quadratic: both candidates are tried. Box-Behnken has no run with all factors at a bound. add() drops any strategy incompatible with spec.
			add(std::make_shared<CentralCompositeFaced>(),
			    "central composite (face-centred): estimates curvature, includes the corners");
			add(std::make_shared<BoxBehnken>(),
			    "Box-Behnken: estimates curvature without any run at all bounds at once");
		}
		return out;
	}

	std::shared_ptr<const DesignStrategy> byName(const std::string& name)
	{
		if (name == "central-composite-faced")
			return std::make_shared<CentralCompositeFaced>();
		if (name == "box-behnken")
			return std::make_shared<BoxBehnken>();
		if (name == "plackett-burman")
			return std::make_shared<PlackettBurman>();
		if (name == "definitive-screening")
			return std::make_shared<DefinitiveScreening>();
		if (name == "taguchi-l8")
			return std::make_shared<TaguchiArray>(TaguchiArray::Table::L8);
		if (name == "taguchi-l9")
			return std::make_shared<TaguchiArray>(TaguchiArray::Table::L9);
		if (name == "taguchi-l12")
			return std::make_shared<TaguchiArray>(TaguchiArray::Table::L12);
		if (name == "d-optimal")
			return std::make_shared<OptimalDesign>(OptimalityCriterion::D);
		if (name == "i-optimal")
			return std::make_shared<OptimalDesign>(OptimalityCriterion::I);
		throw std::invalid_argument("unknown design strategy '" + name +
		                            "'; fractional designs need explicit generators, maximin Latin hypercubes and Sobol sequences need a run count");
	}
}
