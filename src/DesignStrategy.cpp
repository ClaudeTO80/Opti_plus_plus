#include "DesignStrategy.h"

#include <algorithm>
#include <bit>
#include <cstdint>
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
		throw std::invalid_argument("unknown design strategy '" + name +
		                            "'; fractional designs need explicit generators");
	}
}
