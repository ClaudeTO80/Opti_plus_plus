#include "Algorithm.h"
#include "Pareto.h"
#include <cmath>
#include <exception>
#include <future>
#include <limits>
#include <stdexcept>

#ifdef OPTIPP_WITH_THREADPOOL
#include "TK4CPP/ThreadPool/ThreadPool.h"
#endif

namespace AnalysisGenerator
{
	namespace
	{
		/// Worst possible evaluation for a failed point, in the user's sense of each objective.
		Evaluation failedEvaluation(const Problem& problem)
		{
			Evaluation e;
			e.objectives.reserve(problem.numObjectives());
			for (Sense s : problem.senses())
				e.objectives.push_back(s == Sense::Minimize ? std::numeric_limits<double>::infinity()
				                                            : -std::numeric_limits<double>::infinity());
			e.constraints.assign(problem.numConstraints(), 1.0);
			e.failed = true;
			return e;
		}
	}

	std::vector<Evaluation> Algorithm::evaluateBatch(const Problem& problem,
	                                                 const std::vector<std::vector<double>>& xs) const
	{
		auto evalOne = [&problem, &xs](std::size_t i) -> Evaluation
		{
			try
			{
				Evaluation e = problem.evaluate(xs[i]);
				for (double& v : e.objectives)
					if (std::isnan(v))
						return failedEvaluation(problem);
				return e;
			}
			catch (const std::exception&)
			{
				return failedEvaluation(problem);
			}
		};

		std::vector<Evaluation> out(xs.size());

#ifdef OPTIPP_WITH_THREADPOOL
		if (threads_ > 1 && xs.size() > 1)
		{
			// The pool outlives this call, while the tasks refer to evalOne and xs, which do not.
			// So every submitted task is waited for before returning, also on the error path.
			if (!pool_ || poolThreads_ != threads_)
			{
				TK4CPP::TP::ThreadPoolConfig cfg;
				cfg.minThreads = threads_;
				cfg.maxThreads = threads_;
				pool_ = std::make_shared<TK4CPP::TP::ThreadPool>(cfg);
				pool_->start();
				poolThreads_ = threads_;
			}

			std::vector<std::future<Evaluation>> futures;
			futures.reserve(xs.size());
			bool refused = false;
			for (std::size_t i = 0; i < xs.size() && !refused; ++i)
			{
				auto fut = pool_->submitWithFuture([&evalOne, i]() { return evalOne(i); });
				if (fut)
					futures.push_back(std::move(*fut));
				else
					refused = true;
			}
			for (auto& fut : futures)
				fut.wait();
			if (refused)
				throw std::runtime_error("Algorithm::evaluateBatch: thread pool refused a task");
			for (std::size_t i = 0; i < futures.size(); ++i)
				out[i] = futures[i].get();
			return out;
		}
#endif
		for (std::size_t i = 0; i < xs.size(); ++i)
			out[i] = evalOne(i);
		return out;
	}

	std::vector<double> Algorithm::toMinimisation(const Problem& problem, const std::vector<double>& f)
	{
		std::vector<double> out(f.size());
		for (std::size_t k = 0; k < f.size(); ++k)
			out[k] = problem.senses()[k] == Sense::Minimize ? f[k] : -f[k];
		return out;
	}

	void Algorithm::fillPareto(Result& result, const std::vector<std::vector<double>>& fMin)
	{
		result.pareto.clear();
		if (fMin.empty())
			return;

		auto fronts = Pareto::nonDominatedSort(fMin, result.violation);
		if (fronts.empty())
			return;

		for (std::size_t idx : fronts.front())
			if (result.violation[idx] == 0.0)
				result.pareto.push_back(idx);
	}
}
