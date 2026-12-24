#include "Amga.h"
#include "ArchiveSupport.h"
#include "Pareto.h"
#include <algorithm>
#include <cmath>
#include <numeric>
#include <random>
#include <utility>

namespace AnalysisGenerator
{
	namespace
	{
		using Bounds = std::vector<std::pair<double, double>>;
		using Point = Detail::EvaluatedPoint;

		/// AMGA draws the distribution index at random: 0.1 eta, eta or 10 eta with probability 0.3, 0.4, 0.3.
		double randomizedEta(double eta, std::mt19937_64& rng)
		{
			const double u = std::generate_canonical<double, 53>(rng);
			return u < 0.3 ? 0.1 * eta : (u <= 0.7 ? eta : 10.0 * eta);
		}

		/// Bounded SBX (Deb and Agrawal 1995) on physical variables, with the AMGA randomised index.
		std::pair<std::vector<double>, std::vector<double>> simulatedBinaryCrossover(
			const std::vector<double>& p1, const std::vector<double>& p2, const Bounds& bounds,
			double eta, std::mt19937_64& rng, double probability)
		{
			std::vector<double> c1 = p1;
			std::vector<double> c2 = p2;
			std::uniform_real_distribution<double> unit(0.0, 1.0);
			if (unit(rng) > probability)
				return { std::move(c1), std::move(c2) };

			const double e = randomizedEta(eta, rng);
			for (std::size_t i = 0; i < p1.size(); ++i)
			{
				const double a = p1[i];
				const double b = p2[i];
				if (unit(rng) > 0.5 || std::abs(a - b) < 1e-14)
					continue;

				const double lb = bounds[i].first;
				const double ub = bounds[i].second;
				const double y1 = std::min(a, b);
				const double y2 = std::max(a, b);
				const double diff = y2 - y1;
				const double u = unit(rng);

				const double beta1 = 1.0 + 2.0 * (y1 - lb) / diff;
				const double alpha1 = 2.0 - std::pow(beta1, -(e + 1.0));
				const double betaq1 = u <= 1.0 / alpha1
				                          ? std::pow(u * alpha1, 1.0 / (e + 1.0))
				                          : std::pow(1.0 / (2.0 - u * alpha1), 1.0 / (e + 1.0));
				double child1 = 0.5 * ((y1 + y2) - betaq1 * diff);

				const double beta2 = 1.0 + 2.0 * (ub - y2) / diff;
				const double alpha2 = 2.0 - std::pow(beta2, -(e + 1.0));
				const double betaq2 = u <= 1.0 / alpha2
				                          ? std::pow(u * alpha2, 1.0 / (e + 1.0))
				                          : std::pow(1.0 / (2.0 - u * alpha2), 1.0 / (e + 1.0));
				double child2 = 0.5 * ((y1 + y2) + betaq2 * diff);

				child1 = std::clamp(child1, lb, ub);
				child2 = std::clamp(child2, lb, ub);
				if (unit(rng) <= 0.5)
				{
					c1[i] = child2;
					c2[i] = child1;
				}
				else
				{
					c1[i] = child1;
					c2[i] = child2;
				}
			}
			return { std::move(c1), std::move(c2) };
		}

		/// Bounded polynomial mutation (Deb and Goyal 1996) on physical variables, with the AMGA randomised index.
		void polynomialMutation(std::vector<double>& x, const Bounds& bounds,
		                        double probability, double eta, std::mt19937_64& rng)
		{
			const double e = randomizedEta(eta, rng);
			std::uniform_real_distribution<double> unit(0.0, 1.0);
			for (std::size_t i = 0; i < x.size(); ++i)
			{
				if (!(unit(rng) < probability))
					continue;

				const double lb = bounds[i].first;
				const double ub = bounds[i].second;
				const double range = ub - lb;
				const double y = std::clamp(x[i], lb, ub);
				const double u = unit(rng);
				if (!(range > 0.0))
				{
					x[i] = y;
					continue;
				}

				const double delta1 = (y - lb) / range;
				const double delta2 = (ub - y) / range;
				const double power = 1.0 / (e + 1.0);
				double deltaq;
				if (u <= 0.5)
				{
					const double xy = 1.0 - delta1;
					const double val = 2.0 * u + (1.0 - 2.0 * u) * std::pow(xy, e + 1.0);
					deltaq = std::pow(val, power) - 1.0;
				}
				else
				{
					const double xy = 1.0 - delta2;
					const double val = 2.0 * (1.0 - u) + 2.0 * (u - 0.5) * std::pow(xy, e + 1.0);
					deltaq = 1.0 - std::pow(val, power);
				}
				x[i] = std::clamp(y + deltaq * range, lb, ub);
			}
		}

		/// Latin hypercube sample in physical units: one permutation of strata per variable.
		std::vector<std::vector<double>> latinHypercube(std::size_t count, const Bounds& bounds, std::mt19937_64& rng)
		{
			std::vector<std::vector<double>> xs(count, std::vector<double>(bounds.size(), 0.0));
			std::uniform_real_distribution<double> unit(0.0, 1.0);
			for (std::size_t j = 0; j < bounds.size(); ++j)
			{
				std::vector<std::size_t> perm(count);
				std::iota(perm.begin(), perm.end(), 0);
				std::shuffle(perm.begin(), perm.end(), rng);
				for (std::size_t i = 0; i < count; ++i)
				{
					const double u = (static_cast<double>(perm[i]) + unit(rng)) / static_cast<double>(count);
					xs[i][j] = bounds[j].first + u * (bounds[j].second - bounds[j].first);
				}
			}
			return xs;
		}

		/// Binary tournament without replacement on (rank, crowding), as in AMGA.
		std::vector<std::size_t> tournamentWithoutReplacement(const std::vector<std::size_t>& rank,
		                                                      const std::vector<double>& diversity,
		                                                      std::mt19937_64& rng)
		{
			const std::size_t n = rank.size();
			std::vector<std::size_t> order(n);
			std::iota(order.begin(), order.end(), 0);
			std::shuffle(order.begin(), order.end(), rng);

			std::vector<std::size_t> winners;
			winners.reserve(n / 2);
			for (std::size_t i = 0; i + 1 < n; i += 2)
			{
				const std::size_t a = order[i];
				const std::size_t b = order[i + 1];
				if (rank[a] < rank[b] || (rank[a] == rank[b] && diversity[a] > diversity[b]))
					winners.push_back(a);
				else if (rank[b] < rank[a] || diversity[b] > diversity[a])
					winners.push_back(b);
				else
					winners.push_back((rng() & 1U) ? a : b);
			}
			return winners;
		}
	}

	Result Amga::execute(const Problem& problem)
	{
		// Parameters were validated by Algorithm::run().
		const AmgaParameters& p = options;
		const Bounds& bounds = problem.bounds();
		const std::size_t n = problem.numVariables();
		const double pm = p.mutationProbability < 0.0 ? 1.0 / static_cast<double>(n) : p.mutationProbability;
		const bool budgeted = p.maxEvaluations != 0;

		std::mt19937_64 rng(seed());
		std::size_t evaluations = 0;

		auto evaluateAll = [&](const std::vector<std::vector<double>>& xs)
		{
			const auto evals = evaluateBatch(problem, xs);
			std::vector<Point> out;
			out.reserve(xs.size());
			for (std::size_t i = 0; i < xs.size(); ++i)
				out.push_back(Detail::makeEvaluatedPoint(problem, xs[i], evals[i]));
			evaluations += xs.size();
			return out;
		};
		auto exhausted = [&]() { return budgeted && evaluations >= p.maxEvaluations; };

		// Initial sample. With a budget, the sample is cut to the budget.
		std::size_t initialCount = p.initialPopulationSize;
		if (budgeted)
			initialCount = std::min(initialCount, p.maxEvaluations);
		std::vector<Point> archive = Detail::updateArchive({}, evaluateAll(latinHypercube(initialCount, bounds, rng)),
		                                                   p.archiveCapacity);

		std::size_t generations = 0;
		while (!exhausted() && (p.generations == 0 || generations < p.generations))
		{
			if (archive.size() < 4)
				break;

			// Parents: prune the archive to a multiple of four, in decision space.
			const std::size_t target = std::min(p.parentPopulationSize, archive.size());
			const std::size_t usable = (target / 4) * 4;
			if (usable < 4)
				break;

			std::vector<std::vector<double>> archiveX;
			archiveX.reserve(archive.size());
			for (const auto& m : archive)
				archiveX.push_back(m.x);
			std::vector<Point> parents;
			for (std::size_t idx : Detail::nearestNeighbourPrune(archiveX, usable, false))
				parents.push_back(archive[idx]);

			// Rank and AMGA crowding of the parents.
			std::vector<std::vector<double>> parentF;
			parentF.reserve(parents.size());
			for (const auto& m : parents)
				parentF.push_back(m.fMin);
			const std::vector<double> parentViolation(parents.size(), 0.0);
			const auto fronts = Pareto::nonDominatedSort(parentF, parentViolation);
			std::vector<std::size_t> rank(parents.size(), 0);
			std::vector<double> diversity(parents.size(), 0.0);
			for (std::size_t r = 0; r < fronts.size(); ++r)
			{
				const auto cd = Pareto::amgaCrowdingDistance(parentF, fronts[r]);
				for (std::size_t k = 0; k < fronts[r].size(); ++k)
				{
					rank[fronts[r][k]] = r;
					diversity[fronts[r][k]] = cd[k];
				}
			}

			// Offspring: tournament, SBX, polynomial mutation of both children.
			const auto mating = tournamentWithoutReplacement(rank, diversity, rng);
			std::vector<std::vector<double>> children;
			children.reserve(mating.size());
			for (std::size_t i = 0; i + 1 < mating.size(); i += 2)
			{
				auto pair = simulatedBinaryCrossover(parents[mating[i]].x, parents[mating[i + 1]].x, bounds,
				                                     p.etaCrossover, rng, p.crossoverProbability);
				polynomialMutation(pair.first, bounds, pm, p.etaMutation, rng);
				polynomialMutation(pair.second, bounds, pm, p.etaMutation, rng);
				children.push_back(std::move(pair.first));
				children.push_back(std::move(pair.second));
			}

			if (budgeted && evaluations + children.size() > p.maxEvaluations)
				children.resize(p.maxEvaluations - evaluations);
			if (children.empty())
				break;

			archive = Detail::updateArchive(archive, evaluateAll(children), p.archiveCapacity);
			++generations;
		}

		Result result;
		std::vector<std::vector<double>> fMin;
		fMin.reserve(archive.size());
		for (const auto& m : archive)
		{
			result.x.push_back(m.x);
			result.f.push_back(m.f);
			result.violation.push_back(m.violation);
			fMin.push_back(m.fMin);
		}
		fillPareto(result, fMin);
		return result;
	}
}
