/** @file Algorithm.cpp
 *  @brief Batch evaluation, objective conversion and Pareto filling of the Algorithm base class.
 */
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
	std::vector<Evaluation> Algorithm::evaluateBatch(const Problem& problem,
	                                                 const std::vector<std::vector<double>>& xs) const
	{
		if (executor_)
		{
			// Points are evaluated by the executor (e.g. worker processes). Its results are normalised
			// with the same rule as the in-process path: a failed or NaN point is the worst evaluation.
			std::vector<Evaluation> out = executor_->evaluate(problem, xs);
			if (out.size() != xs.size())
				throw std::runtime_error("Algorithm::evaluateBatch: executor returned a wrong number of evaluations");
			for (Evaluation& e : out)
			{
				bool bad = e.failed;
				for (double v : e.objectives)
					bad = bad || std::isnan(v);
				if (bad)
					e = failedEvaluation(problem);
			}
			return out;
		}

		auto evalOne = [&problem, &xs](std::size_t i) -> Evaluation
		{
			// evaluateOrFail() turns a std::exception or a NaN objective into a failed evaluation.
			return evaluateOrFail(problem, xs[i]);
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
			// Tasks were submitted in input order, so futures[i] holds the evaluation of xs[i].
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

		// Constrained dominance places feasible points in front 0 whenever one exists. The filter
		// therefore changes the result only when no point is feasible, and then the set is empty.
		for (std::size_t idx : fronts.front())
			if (result.violation[idx] == 0.0)
				result.pareto.push_back(idx);
	}
}
