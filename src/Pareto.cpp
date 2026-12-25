#include "Pareto.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>

namespace AnalysisGenerator::Pareto
{
	bool dominates(const std::vector<double>& a, const std::vector<double>& b)
	{
		bool strictlyBetter = false;
		for (std::size_t k = 0; k < a.size(); ++k)
		{
			if (a[k] > b[k])
				return false;
			if (a[k] < b[k])
				strictlyBetter = true;
		}
		return strictlyBetter;
	}

	bool constrainedDominates(const std::vector<double>& fa, double violA,
	                          const std::vector<double>& fb, double violB)
	{
		if (violA == 0.0 && violB > 0.0)
			return true;
		if (violA > 0.0 && violB == 0.0)
			return false;
		if (violA > 0.0 && violB > 0.0)
			return violA < violB;
		return dominates(fa, fb);
	}

	std::vector<std::vector<std::size_t>> nonDominatedSort(
		const std::vector<std::vector<double>>& f,
		const std::vector<double>& violation)
	{
		const std::size_t n = f.size();
		std::vector<std::vector<std::size_t>> dominated(n);  // points dominated by p
		std::vector<std::size_t> dominatedBy(n, 0);          // how many points dominate p

		// Each pair is compared once.
		for (std::size_t p = 0; p < n; ++p)
			for (std::size_t q = p + 1; q < n; ++q)
			{
				if (constrainedDominates(f[p], violation[p], f[q], violation[q]))
				{
					dominated[p].push_back(q);
					++dominatedBy[q];
				}
				else if (constrainedDominates(f[q], violation[q], f[p], violation[p]))
				{
					dominated[q].push_back(p);
					++dominatedBy[p];
				}
			}

		std::vector<std::vector<std::size_t>> fronts;
		std::vector<std::size_t> current;
		for (std::size_t p = 0; p < n; ++p)
			if (dominatedBy[p] == 0)
				current.push_back(p);

		while (!current.empty())
		{
			std::vector<std::size_t> next;
			for (std::size_t p : current)
				for (std::size_t q : dominated[p])
					if (--dominatedBy[q] == 0)
						next.push_back(q);
			fronts.push_back(std::move(current));
			current = std::move(next);
		}
		return fronts;
	}

	std::vector<double> crowdingDistance(
		const std::vector<std::vector<double>>& f,
		const std::vector<std::size_t>& front)
	{
		const double inf = std::numeric_limits<double>::infinity();
		const std::size_t n = front.size();
		std::vector<double> dist(n, 0.0);
		if (n == 0)
			return dist;
		if (n <= 2)
		{
			std::fill(dist.begin(), dist.end(), inf);
			return dist;
		}

		const std::size_t m = f[front[0]].size();
		std::vector<std::size_t> order(n);
		for (std::size_t k = 0; k < m; ++k)
		{
			std::iota(order.begin(), order.end(), 0);
			std::sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b)
			{
				return f[front[a]][k] < f[front[b]][k];
			});

			dist[order.front()] = inf;
			dist[order.back()] = inf;

			const double range = f[front[order.back()]][k] - f[front[order.front()]][k];
			if (!(range > 0.0) || !std::isfinite(range))
				continue;  // degenerate objective: no interior contribution

			for (std::size_t j = 1; j + 1 < n; ++j)
			{
				if (std::isinf(dist[order[j]]))
					continue;
				const double diff = f[front[order[j + 1]]][k] - f[front[order[j - 1]]][k];
				if (std::isfinite(diff))
					dist[order[j]] += diff / range;
			}
		}
		return dist;
	}
}

namespace AnalysisGenerator::Pareto
{
	namespace
	{
		/// AMGA crowding of points that are pairwise distinct; see amgaCrowdingDistance().
		std::vector<double> amgaCrowdingDistinct(const std::vector<std::vector<double>>& f,
		                                         const std::vector<std::size_t>& front)
		{
			const double inf = std::numeric_limits<double>::infinity();
			const std::size_t n = front.size();
			std::vector<double> dist(n, 0.0);
			if (n == 0)
				return dist;
			if (n <= 2)
			{
				std::fill(dist.begin(), dist.end(), inf);
				return dist;
			}

			const std::size_t m = f[front[0]].size();
			std::vector<std::size_t> order(n);
			std::vector<double> value(n);
			for (std::size_t k = 0; k < m; ++k)
			{
				double lo = inf;
				double hi = -inf;
				for (std::size_t p = 0; p < n; ++p)
				{
					lo = std::min(lo, f[front[p]][k]);
					hi = std::max(hi, f[front[p]][k]);
				}
				for (std::size_t p = 0; p < n; ++p)
					value[p] = (hi == lo) ? 0.0 : (f[front[p]][k] - lo) / (hi - lo);

				std::iota(order.begin(), order.end(), 0);
				std::sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b)
				{
					return value[a] < value[b];
				});

				dist[order.front()] = inf;
				dist[order.back()] = inf;
				for (std::size_t j = 1; j + 1 < n; ++j)
				{
					if (!std::isfinite(dist[order[j]]))
						continue;
					const double l = value[order[j]] - value[order[j - 1]];
					const double r = value[order[j + 1]] - value[order[j]];
					dist[order[j]] += l * r;
				}
			}
			return dist;
		}
	}

	std::vector<double> amgaCrowdingDistance(
		const std::vector<std::vector<double>>& f,
		const std::vector<std::size_t>& front)
	{
		const std::size_t n = front.size();
		std::vector<double> dist(n, 0.0);

		// Identical objective vectors are removed before the computation (paper, sec. 2.2.2): the first
		// copy is the representative, the other copies keep zero and do not shrink the gaps of the neighbours.
		std::vector<std::size_t> reps;
		for (std::size_t p = 0; p < n; ++p)
		{
			bool seen = false;
			for (std::size_t q : reps)
				if (f[front[q]] == f[front[p]])
				{
					seen = true;
					break;
				}
			if (!seen)
				reps.push_back(p);
		}

		std::vector<std::size_t> repFront;
		repFront.reserve(reps.size());
		for (std::size_t q : reps)
			repFront.push_back(front[q]);
		const auto cd = amgaCrowdingDistinct(f, repFront);
		for (std::size_t k = 0; k < reps.size(); ++k)
			dist[reps[k]] = cd[k];
		return dist;
	}
}
