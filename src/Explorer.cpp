#include "Explorer.h"
#include "AnalysisGenerator.h"
#include <memory>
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
				for (const auto& name : names)
					generator->setOption(name, sizeStr);
			}
			else
			{
				auto lh = std::make_shared<LatinHypercube>(block);
				lh->setSeed(seed());
				lh->setOption("numSamples", sizeStr);
				generator = lh;
			}

			generator->generate();
			design = generator->getMatrix();
		}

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
