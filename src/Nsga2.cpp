#include "Optimizer.h"
#include "NsgaCommon.h"
#include "Pareto.h"
#include <algorithm>
#include <cmath>
#include <numeric>
#include <random>
#include <stdexcept>

namespace AnalysisGenerator
{
	namespace
	{
		using nsga::Member;
		using nsga::makeMember;
		using nsga::rankAndCrowd;
		using nsga::selectNext;

		/// Binary tournament on (rank, crowding distance).
		std::size_t tournament(const std::vector<Member>& pop, std::mt19937& gen)
		{
			std::uniform_int_distribution<std::size_t> pick(0, pop.size() - 1);
			const std::size_t a = pick(gen);
			const std::size_t b = pick(gen);
			if (pop[a].rank != pop[b].rank)
				return pop[a].rank < pop[b].rank ? a : b;
			return pop[a].crowding >= pop[b].crowding ? a : b;
		}

		/// Simulated binary crossover (Deb and Agrawal, 1995), applied per variable with probability 0.5.
		void simulatedBinaryCrossover(std::vector<double>& c1, std::vector<double>& c2,
		                              const std::vector<std::pair<double, double>>& bounds,
		                              double eta, std::mt19937& gen)
		{
			std::uniform_real_distribution<double> unit(0.0, 1.0);
			for (std::size_t i = 0; i < c1.size(); ++i)
			{
				if (unit(gen) > 0.5)
					continue;
				const double lb = bounds[i].first;
				const double ub = bounds[i].second;
				double y1 = std::min(c1[i], c2[i]);
				double y2 = std::max(c1[i], c2[i]);
				if (y2 - y1 < 1e-14)
					continue;

				const double u = unit(gen);
				auto spread = [&](double beta)
				{
					const double alpha = 2.0 - std::pow(beta, -(eta + 1.0));
					return u <= 1.0 / alpha
					         ? std::pow(u * alpha, 1.0 / (eta + 1.0))
					         : std::pow(1.0 / (2.0 - u * alpha), 1.0 / (eta + 1.0));
				};

				const double betaq1 = spread(1.0 + 2.0 * (y1 - lb) / (y2 - y1));
				const double betaq2 = spread(1.0 + 2.0 * (ub - y2) / (y2 - y1));
				double v1 = 0.5 * ((y1 + y2) - betaq1 * (y2 - y1));
				double v2 = 0.5 * ((y1 + y2) + betaq2 * (y2 - y1));
				c1[i] = std::clamp(v1, lb, ub);
				c2[i] = std::clamp(v2, lb, ub);
			}
		}

		/// Polynomial mutation (Deb and Goyal, 1996).
		void polynomialMutation(std::vector<double>& x,
		                        const std::vector<std::pair<double, double>>& bounds,
		                        double probability, double eta, std::mt19937& gen)
		{
			std::uniform_real_distribution<double> unit(0.0, 1.0);
			for (std::size_t i = 0; i < x.size(); ++i)
			{
				if (unit(gen) >= probability)
					continue;
				const double lb = bounds[i].first;
				const double ub = bounds[i].second;
				const double range = ub - lb;
				if (!(range > 0.0))
					continue;

				const double d1 = (x[i] - lb) / range;
				const double d2 = (ub - x[i]) / range;
				const double u = unit(gen);
				const double mutPow = 1.0 / (eta + 1.0);
				double deltaq;
				if (u < 0.5)
				{
					const double val = 2.0 * u + (1.0 - 2.0 * u) * std::pow(1.0 - d1, eta + 1.0);
					deltaq = std::pow(val, mutPow) - 1.0;
				}
				else
				{
					const double val = 2.0 * (1.0 - u) + 2.0 * (u - 0.5) * std::pow(1.0 - d2, eta + 1.0);
					deltaq = 1.0 - std::pow(val, mutPow);
				}
				x[i] = std::clamp(x[i] + deltaq * range, lb, ub);
			}
		}
	}

	Result Nsga2::execute(const Problem& problem)
	{
		// The parameters have already been validated by Algorithm::run().
		const std::size_t N = options.populationSize;
		const auto& bounds = problem.bounds();
		const double pm = options.mutationProbability < 0.0
		                      ? 1.0 / static_cast<double>(problem.numVariables())
		                      : options.mutationProbability;

		std::mt19937 gen(seed());
		std::uniform_real_distribution<double> unit(0.0, 1.0);

		// Initial population: uniform in the bounds, evaluated once.
		std::vector<std::vector<double>> xs(N, std::vector<double>(bounds.size()));
		for (auto& x : xs)
			for (std::size_t i = 0; i < bounds.size(); ++i)
				x[i] = bounds[i].first + unit(gen) * (bounds[i].second - bounds[i].first);

		auto evals = evaluateBatch(problem, xs);
		std::vector<Member> population;
		population.reserve(N);
		for (std::size_t i = 0; i < N; ++i)
			population.push_back(makeMember(problem, std::move(xs[i]), evals[i]));
		rankAndCrowd(population);

		for (std::size_t g = 0; g < options.generations; ++g)
		{
			// Offspring by tournament selection, crossover and mutation.
			std::vector<std::vector<double>> children;
			children.reserve(N);
			while (children.size() < N)
			{
				auto c1 = population[tournament(population, gen)].x;
				auto c2 = population[tournament(population, gen)].x;
				if (unit(gen) < options.crossoverProbability)
					simulatedBinaryCrossover(c1, c2, bounds, options.etaCrossover, gen);
				polynomialMutation(c1, bounds, pm, options.etaMutation, gen);
				polynomialMutation(c2, bounds, pm, options.etaMutation, gen);
				children.push_back(std::move(c1));
				if (children.size() < N)
					children.push_back(std::move(c2));
			}

			auto childEvals = evaluateBatch(problem, children);
			std::vector<Member> pool;
			pool.reserve(2 * N);
			for (auto& m : population)
				pool.push_back(std::move(m));
			for (std::size_t i = 0; i < N; ++i)
				pool.push_back(makeMember(problem, std::move(children[i]), childEvals[i]));

			population = selectNext(pool, N);
		}

		Result result;
		std::vector<std::vector<double>> fMin;
		fMin.reserve(population.size());
		for (const auto& m : population)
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
