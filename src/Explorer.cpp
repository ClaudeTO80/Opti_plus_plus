/** @file Explorer.cpp
 *  @brief Execution of the Explorer technique: builds a sampling plan, evaluates it and reports its Pareto front.
 */
#include "Explorer.h"
#include "AnalysisGenerator.h"
#include <memory>
#include <random>
#include <stdexcept>
#include <string>

namespace AnalysisGenerator
{
	Explorer::Explorer(Method method, std::size_t size) : Explorer(ExplorerParameters(method, size))
	{
	}

	Explorer::Explorer(const ExplorerParameters& params) : options(params)
	{
		options.validate();
	}

	Result Explorer::execute(const Problem& problem)
	{
		std::vector<std::vector<double>> design;
		if (options.strategy)
		{
			// Coded design of the strategy, mapped onto the bounds of the problem.
			DesignSpec spec;
			spec.bounds = problem.bounds();
			spec.centrePoints = options.centrePoints;
			spec.maxRuns = options.maxRuns;
			// generate() throws before any evaluation if the design does not fit the budget.
			design = toPhysical(options.strategy->generate(spec), spec.bounds);
		}
		else if (options.method == Method::RandomSampling)
		{
			// Uniform draws from each variable's interval [lb, ub). Same seed, same design.
			// Finite bounds are checked by ExplorerParameters::validateFor() before this point.
			std::mt19937 gen(seed());
			design.assign(options.size, std::vector<double>(problem.numVariables(), 0.0));
			for (auto& x : design)
				for (std::size_t i = 0; i < x.size(); ++i)
				{
					const auto& b = problem.bounds()[i];
					std::uniform_real_distribution<double> draw(b.first, b.second);
					x[i] = draw(gen);
				}
		}
		else
		{
			// Describe the problem with the parameter block that the generators work on.
			auto block = AnalysisParametersBlock::create();
			std::vector<std::string> names;
			for (std::size_t i = 0; i < problem.numVariables(); ++i)
			{
				names.push_back("x" + std::to_string(i));
				block->addParameter(names.back(), problem.bounds()[i].first, problem.bounds()[i].second);
			}

			std::shared_ptr<Generator> generator;
			const std::string sizeStr = std::to_string(options.size);
			if (options.method == Method::FullFactorial)
			{
				generator = std::make_shared<FullFactorial>(block);
				// Same level count for every variable.
				for (const auto& name : names)
					generator->setOption(name, sizeStr);
			}
			else
			{
				auto lh = std::make_shared<LatinHypercube>(block);
				// The strata permutation is seeded from the explorer seed: same seed, same design.
				lh->setSeed(seed());
				lh->setOption("numSamples", sizeStr);
				generator = lh;
			}

			generator->generate();
			design = generator->getMatrix();
		}

		// violationOf() is infinity for a failed point, so fillPareto() leaves it out of the Pareto set.
		Result result;
		result.x = design;
		auto evals = evaluateBatch(problem, design);

		std::vector<std::vector<double>> fMin;
		fMin.reserve(evals.size());
		for (const auto& e : evals)
		{
			result.f.push_back(e.objectives);
			result.violation.push_back(violationOf(e));
			fMin.push_back(toMinimisation(problem, e.objectives));
		}
		fillPareto(result, fMin);
		return result;
	}
}
