#include "RobustDesignAlgorithm.h"
#include "Pareto.h"
#include <algorithm>
#include <cmath>
#include <random>
#include <stdexcept>

namespace AnalysisGenerator
{
	RobustDesignAlgorithm::RobustDesignAlgorithm(std::shared_ptr<Algorithm> base, RobustDesignParameters params)
		: options(std::move(params)), base_(std::move(base))
	{
		if (!base_)
			throw std::invalid_argument("RobustDesign: base algorithm is null");
		options.validate();
	}

	RobustDesignAlgorithm::RobustDesignAlgorithm(std::shared_ptr<Algorithm> base, std::vector<double> sigma, std::size_t samples)
		: RobustDesignAlgorithm(std::move(base), RobustDesignParameters(std::move(sigma), samples))
	{
	}

	Result RobustDesignAlgorithm::execute(const Problem& problem)
	{
		// The parameters have already been validated against the problem by Algorithm::run().
		const auto& sigma = options.sigma;
		const std::size_t samples = options.samples;

		base_->setThreads(threads());
		Result nominal = base_->run(problem);

		// Points to make robust: the Pareto front when there is one, every point otherwise.
		std::vector<std::size_t> selected = nominal.pareto;
		if (selected.empty())
		{
			selected.resize(nominal.x.size());
			for (std::size_t i = 0; i < selected.size(); ++i)
				selected[i] = i;
		}

		const auto& bounds = problem.bounds();
		std::mt19937 gen(seed());
		std::normal_distribution<double> noise(0.0, 1.0);

		Result result;
		std::vector<std::vector<double>> fMinMean;
		for (std::size_t idx : selected)
		{
			// Draw the perturbations around the nominal point.
			std::vector<std::vector<double>> perturbed(samples, nominal.x[idx]);
			for (auto& x : perturbed)
				for (std::size_t i = 0; i < x.size(); ++i)
				{
					if (sigma[i] == 0.0)
						continue;
					x[i] = std::clamp(x[i] + sigma[i] * noise(gen), bounds[i].first, bounds[i].second);
				}

			auto evals = evaluateBatch(problem, perturbed);

			const std::size_t m = problem.numObjectives();
			std::vector<double> mean(m, 0.0);
			std::vector<double> var(m, 0.0);
			for (const auto& e : evals)
				for (std::size_t k = 0; k < m; ++k)
					mean[k] += e.objectives[k];
			for (auto& v : mean)
				v /= static_cast<double>(samples);
			for (const auto& e : evals)
				for (std::size_t k = 0; k < m; ++k)
				{
					const double d = e.objectives[k] - mean[k];
					var[k] += d * d;
				}

			std::vector<double> stdev(m);
			for (std::size_t k = 0; k < m; ++k)
				stdev[k] = std::sqrt(var[k] / static_cast<double>(samples - 1));

			result.x.push_back(nominal.x[idx]);
			result.f.push_back(mean);
			result.fStd.push_back(stdev);
			result.violation.push_back(nominal.violation[idx]);
			fMinMean.push_back(toMinimisation(problem, mean));
		}

		fillPareto(result, fMinMean);
		return result;
	}
}
