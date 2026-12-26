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
		constexpr double tolerance = 1e-12;

		// Explicit limit: the defining words are 64-bit masks, and the subset enumeration is 2^p.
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
		 * @brief Shortest nonempty defining word and how many words have that length.
		 * @details Every nonempty subset of the generators gives a defining word (XOR of the full words). Each
		 *          generator word contains its own target bit, so no combination is empty.
		 * @return (0, 0) when there are no generators.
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
				if (best == 0 || len < best)
				{
					best = len;
					count = 1;
				}
				else if (len == best)
					++count;
			}
			return { best, count };
		}

		/// Enumerates the coded rows of the full two-level factorial on @p k factors, in standard order.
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

	std::string BoxBehnken::incompatibility(const DesignSpec& spec) const
	{
		if (auto msg = continuousOnly(spec); !msg.empty())
			return msg;
		const std::size_t k = spec.numFactors();
		if (k < 3)
			return "needs at least 3 factors";
		return budgetMessage(2 * k * (k - 1) + spec.centrePoints, spec);
	}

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
		// Rows: C, its foldover -C, and the centre run. Zeros are written as +0.0, not -0.0.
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

	MaximinLatinHypercube::MaximinLatinHypercube(std::size_t runs, std::uint32_t seed, std::size_t restarts)
		: runs_(runs), seed_(seed), restarts_(restarts)
	{
		if (runs_ < 2)
			throw std::invalid_argument("MaximinLatinHypercube: needs at least 2 runs");
		if (restarts_ == 0)
			throw std::invalid_argument("MaximinLatinHypercube: restarts must be at least 1");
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

	DesignMatrix MaximinLatinHypercube::build(const DesignSpec& spec) const
	{
		// Local search budget per start: swap attempts. Each swap is kept only if it does not reduce the minimum distance.
		constexpr std::size_t swapsPerStart = 200;

		const std::size_t k = spec.numFactors();
		const std::size_t n = runs_;
		std::mt19937 rng(seed_);
		std::uniform_real_distribution<double> jitter(0.0, 1.0);
		std::uniform_int_distribution<std::size_t> pickRow(0, n - 1);
		std::uniform_int_distribution<std::size_t> pickColumn(0, k - 1);

		std::vector<std::vector<double>> best;
		double bestDistance = -1.0;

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

			double current = minimumDistance(X);
			for (std::size_t s = 0; s < swapsPerStart; ++s)
			{
				const std::size_t j = pickColumn(rng);
				const std::size_t a = pickRow(rng);
				std::size_t b = pickRow(rng);
				if (a == b)
					continue;
				std::swap(X[a][j], X[b][j]);  // Swapping two entries of a column keeps it a permutation of the strata.
				const double candidate = minimumDistance(X);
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
			// Largest 2^m that fits the budget: the fewest generators, hence the best resolution.
			std::size_t m = k;
			if (spec.maxRuns != 0)
				while (m > 0 && (std::size_t(1) << m) + spec.centrePoints > spec.maxRuns)
					--m;
			const std::size_t p = k - m;
			if (m == 0 || (p > 0 && m < 2))
				return out;  // No fractional design fits the budget.

			auto gens = bestGenerators(m, p);
			auto strategy = std::make_shared<FractionalFactorial>(m, gens);
			const std::size_t res = strategy->resolution();
			add(strategy, (p == 0 ? std::string("full two-level factorial") : "2^(k-p) fractional factorial, " + resolutionReason(res)));
		}
		else
		{
			// Quadratic: CCF is the usual choice; Box-Behnken avoids the corners.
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
		if (name == "d-optimal")
			return std::make_shared<OptimalDesign>(OptimalityCriterion::D);
		if (name == "i-optimal")
			return std::make_shared<OptimalDesign>(OptimalityCriterion::I);
		throw std::invalid_argument("unknown design strategy '" + name +
		                            "'; fractional designs need explicit generators, maximin Latin hypercubes and Sobol sequences need a run count");
	}
}
