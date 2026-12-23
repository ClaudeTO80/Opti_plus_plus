#include "Explorer.h"
#include "AnalysisGenerator.h"
#include <memory>
#include <stdexcept>
#include <string>

namespace AnalysisGenerator
{
	Explorer::Explorer(Method method, std::size_t size) : method_(method), size_(size)
	{
		if (size_ == 0)
			throw std::invalid_argument("Explorer: size must be at least 1");
	}

	Result Explorer::run(const Problem& problem)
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
		const std::string sizeStr = std::to_string(size_);
		if (method_ == Method::FullFactorial)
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
		const auto& design = generator->getMatrix();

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
