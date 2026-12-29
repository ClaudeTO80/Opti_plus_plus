/**
 * @file RobustDesignAlgorithm.cpp
 * @brief Robust design technique: perturbs the nominal solutions of a base algorithm and reports their statistics.
 */
#include "RobustDesignAlgorithm.h"
#include "Pareto.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <random>
#include <stdexcept>

namespace AnalysisGenerator
{
	namespace
	{
		/// True when an evaluation produced usable objectives: not failed, and every objective finite.
		bool isSuccessful(const Evaluation& e)
		{
			if (e.failed)
				return false;
			for (double v : e.objectives)
				if (!std::isfinite(v))
					return false;
			return true;
		}
	}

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

		// Points to make robust: the Pareto front of the nominal result, or every point when that front is empty.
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
						// A zero sigma leaves that variable at its nominal value.
					if (sigma[i] == 0.0)
						continue;
					x[i] = std::clamp(x[i] + sigma[i] * noise(gen), bounds[i].first, bounds[i].second);
				}

			auto evals = evaluateBatch(problem, perturbed);

			// A perturbation succeeds when it is not failed and all its objectives are finite.
			// Mean and spread use the successful perturbations only: a failed one carries an infinite
			// objective, and mixing it in would turn the variance into NaN.
			std::vector<const Evaluation*> ok;
			ok.reserve(evals.size());
			for (const auto& e : evals)
				if (isSuccessful(e))
					ok.push_back(&e);

			const std::size_t m = problem.numObjectives();
			const std::size_t n = ok.size();
			std::vector<double> mean(m, 0.0);
			std::vector<double> stdev(m, 0.0);
			if (n >= 2)
			{
				// Mean and sample standard deviation (divisor n - 1) of the successful perturbations.
				for (const Evaluation* e : ok)
					for (std::size_t k = 0; k < m; ++k)
						mean[k] += e->objectives[k];
				for (auto& v : mean)
					v /= static_cast<double>(n);
				for (const Evaluation* e : ok)
					for (std::size_t k = 0; k < m; ++k)
					{
						const double d = e->objectives[k] - mean[k];
						stdev[k] += d * d;
					}
				for (auto& s : stdev)
					s = std::sqrt(s / static_cast<double>(n - 1));
			}
			else
			{
				// Too few successful perturbations to estimate a mean and a spread: report the worst value.
				mean = failedEvaluation(problem).objectives;
				stdev.assign(m, std::numeric_limits<double>::infinity());
			}

			// A point is robust when every perturbation succeeded. Otherwise its violation is +infinity, so it is
			// infeasible and fillPareto() never selects it. For a robust point the violation of the nominal point is kept.
			const bool robust = (n == samples);

			result.x.push_back(nominal.x[idx]);
			result.f.push_back(mean);
			result.fStd.push_back(stdev);
			result.violation.push_back(robust ? nominal.violation[idx] : std::numeric_limits<double>::infinity());
			// The Pareto front is computed on the minimisation form of the means.
			fMinMean.push_back(toMinimisation(problem, mean));
		}

		fillPareto(result, fMinMean);
		return result;
	}
}
