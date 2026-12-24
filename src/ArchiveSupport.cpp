#include "ArchiveSupport.h"
#include "Pareto.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>

namespace AnalysisGenerator::Detail
{
	namespace
	{
		const double kInf = std::numeric_limits<double>::infinity();
	}

	EvaluatedPoint makeEvaluatedPoint(const Problem& problem, std::vector<double> x, const Evaluation& e)
	{
		EvaluatedPoint p;
		p.x = std::move(x);
		p.f = e.objectives;
		p.fMin = Algorithm::toMinimisation(problem, e.objectives);
		p.violation = violationOf(e);
		for (double v : p.fMin)
			if (!std::isfinite(v))
				p.violation = kInf;
		return p;
	}

	std::vector<std::vector<double>> minMaxNormalised(const std::vector<std::vector<double>>& rows)
	{
		std::vector<std::vector<double>> out = rows;
		if (rows.empty())
			return out;
		const std::size_t dim = rows[0].size();
		for (std::size_t k = 0; k < dim; ++k)
		{
			double lo = kInf;
			double hi = -kInf;
			for (const auto& row : rows)
			{
				lo = std::min(lo, row[k]);
				hi = std::max(hi, row[k]);
			}
			for (std::size_t i = 0; i < rows.size(); ++i)
				out[i][k] = (hi == lo) ? 0.0 : (rows[i][k] - lo) / (hi - lo);
		}
		return out;
	}

	std::vector<std::size_t> nearestNeighbourPrune(const std::vector<std::vector<double>>& raw,
	                                               std::size_t target, bool protectExtremes)
	{
		const std::size_t n = raw.size();
		if (n <= target)
		{
			std::vector<std::size_t> all(n);
			std::iota(all.begin(), all.end(), 0);
			return all;
		}

		const auto coords = minMaxNormalised(raw);
		const std::size_t dim = coords[0].size();

		std::vector<std::vector<double>> dist(n, std::vector<double>(n, 0.0));
		for (std::size_t i = 0; i < n; ++i)
			for (std::size_t j = i + 1; j < n; ++j)
			{
				double s = 0.0;
				for (std::size_t k = 0; k < dim; ++k)
				{
					const double d = coords[i][k] - coords[j][k];
					s += d * d;
				}
				dist[i][j] = dist[j][i] = std::sqrt(s);
			}

		std::vector<bool> alive(n, true);
		std::vector<bool> protectedExtreme(n, false);
		if (protectExtremes)
			for (std::size_t k = 0; k < dim; ++k)
			{
				double worst = -kInf;
				for (const auto& row : coords)
					worst = std::max(worst, row[k]);
				for (std::size_t i = 0; i < n; ++i)
					if (coords[i][k] == worst)
						protectedExtreme[i] = true;
			}

		// Second-nearest alive neighbour distance of q (infinity when there is none).
		auto secondNearest = [&](std::size_t q)
		{
			double d1 = kInf;
			double d2 = kInf;
			for (std::size_t j = 0; j < n; ++j)
				if (alive[j] && j != q)
				{
					const double d = dist[q][j];
					if (d < d1)
					{
						d2 = d1;
						d1 = d;
					}
					else if (d < d2)
						d2 = d;
				}
			return d2;
		};

		std::size_t count = n;
		while (count > target)
		{
			double nearest = kInf;
			std::size_t a = n;
			std::size_t b = n;
			for (std::size_t i = 0; i < n; ++i)
				if (alive[i])
					for (std::size_t j = i + 1; j < n; ++j)
						if (alive[j] && dist[i][j] < nearest)
						{
							nearest = dist[i][j];
							a = i;
							b = j;
						}
			if (a == n)
				break;

			std::size_t remove = n;
			if (protectedExtreme[a] && !protectedExtreme[b])
				remove = b;
			else if (protectedExtreme[b] && !protectedExtreme[a])
				remove = a;
			else
			{
				const double sa = secondNearest(a);
				const double sb = secondNearest(b);
				remove = (sa < sb) ? a : ((sb < sa) ? b : std::max(a, b));
			}
			alive[remove] = false;
			--count;
		}

		std::vector<std::size_t> kept;
		kept.reserve(target);
		for (std::size_t i = 0; i < n; ++i)
			if (alive[i])
				kept.push_back(i);
		return kept;
	}

	std::vector<EvaluatedPoint> updateArchive(const std::vector<EvaluatedPoint>& archive,
	                                          const std::vector<EvaluatedPoint>& candidates,
	                                          std::size_t capacity)
	{
		std::vector<EvaluatedPoint> merged = archive;
		for (const auto& c : candidates)
			if (c.violation == 0.0)
				merged.push_back(c);
		if (merged.empty())
			return {};

		std::vector<std::vector<double>> f;
		std::vector<double> violation;
		f.reserve(merged.size());
		violation.reserve(merged.size());
		for (const auto& m : merged)
		{
			f.push_back(m.fMin);
			violation.push_back(m.violation);
		}
		const auto fronts = Pareto::nonDominatedSort(f, violation);

		std::vector<EvaluatedPoint> next;
		next.reserve(std::min(capacity, merged.size()));
		for (const auto& front : fronts)
		{
			std::vector<EvaluatedPoint> layer;
			layer.reserve(front.size());
			for (std::size_t idx : front)
				layer.push_back(merged[idx]);

			const std::size_t remaining = capacity - next.size();
			if (layer.size() <= remaining)
			{
				next.insert(next.end(), layer.begin(), layer.end());
			}
			else
			{
				std::vector<std::vector<double>> fl;
				fl.reserve(layer.size());
				for (const auto& m : layer)
					fl.push_back(m.fMin);
				for (std::size_t idx : nearestNeighbourPrune(fl, remaining, true))
					next.push_back(layer[idx]);
				break;
			}
			if (next.size() == capacity)
				break;
		}
		return next;
	}
}
