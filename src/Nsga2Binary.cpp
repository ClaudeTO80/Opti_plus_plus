/** @file Nsga2Binary.cpp  @brief Binary-coded NSGA-II: Nsga2Binary::execute and parameter validation for bit strings. */
#include "Nsga2Binary.h"
#include "NsgaCommon.h"
#include <random>
#include <stdexcept>

namespace AnalysisGenerator
{
	/**
	 * @brief Calls validate(), then rejects a problem without decision variables.
	 * @throws std::invalid_argument from validate(), or if @p problem has no decision variables.
	 */
	void BinaryNsga2Parameters::validateFor(const Problem& problem) const
	{
		validate();
		if (problem.numVariables() == 0)
			throw std::invalid_argument("Nsga2Binary: the problem has no decision variables");
		for (const auto& b : problem.bounds())
			if (b.first != 0.0 || b.second != 1.0)
				throw std::invalid_argument("Nsga2Binary: every variable must have bounds exactly [0, 1]");
	}

	Result Nsga2Binary::execute(const Problem& problem)
	{
		// The parameters have already been validated by Algorithm::run().
		using nsga::Member;
		using nsga::makeMember;
		using nsga::rankAndCrowd;
		using nsga::selectNext;

		const std::size_t N = options.populationSize;
		const std::size_t L = problem.numVariables();
		const double pm = options.mutationProbability < 0.0
		                      ? 1.0 / static_cast<double>(L)
		                      : options.mutationProbability;

		std::mt19937 gen(seed());
		std::bernoulli_distribution fairBit(0.5);
		std::uniform_real_distribution<double> unit(0.0, 1.0);

		// Initial population: independent fair bits, evaluated once.
		std::vector<std::vector<double>> xs(N, std::vector<double>(L));
		for (auto& x : xs)
			for (double& bit : x)
				bit = fairBit(gen) ? 1.0 : 0.0;

		auto evals = evaluateBatch(problem, xs);
		std::vector<Member> population;
		population.reserve(N);
		for (std::size_t i = 0; i < N; ++i)
			population.push_back(makeMember(problem, std::move(xs[i]), evals[i]));
		rankAndCrowd(population);

		for (std::size_t g = 0; g < options.generations; ++g)
		{
			// One child per parent: copy and flip each bit with probability pm.
			std::vector<std::vector<double>> children;
			children.reserve(N);
			for (std::size_t i = 0; i < N; ++i)
			{
				std::vector<double> child = population[i].x;
				for (double& bit : child)
					if (unit(gen) < pm)
						bit = 1.0 - bit;
				children.push_back(std::move(child));
			}

			auto childEvals = evaluateBatch(problem, children);
			std::vector<Member> pool;
			pool.reserve(2 * N);
			for (auto& m : population)
				pool.push_back(std::move(m));
			for (std::size_t i = 0; i < N; ++i)
				pool.push_back(makeMember(problem, std::move(children[i]), childEvals[i]));

			// distinctSurvivors: see BinaryNsga2Parameters; false gives the plain NSGA-II selection.
			population = selectNext(pool, N, options.distinctSurvivors);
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
