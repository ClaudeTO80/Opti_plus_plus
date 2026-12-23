#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>
#include "Problem.h"

#ifdef OPTIPP_WITH_THREADPOOL
namespace TK4CPP::TP
{
	class ThreadPool;
}
#endif

namespace AnalysisGenerator
{
	/**
	 * @brief Output of any algorithm.
	 * @details Objectives are stored in the user's sense (a Maximize objective is not negated).
	 *          All vectors have one entry per point, in the same order.
	 */
	struct Result
	{
		std::vector<std::vector<double>> x;        ///< Decision vectors.
		std::vector<std::vector<double>> f;        ///< Objective values (mean values for robust design).
		std::vector<double> violation;             ///< Total constraint violation; 0 means feasible.
		std::vector<std::size_t> pareto;           ///< Indices of non-dominated feasible points.
		std::vector<std::vector<double>> fStd;     ///< Robust design only: standard deviation of f. Empty otherwise.
	};

	/**
	 * @brief Base class of every algorithm: explorers (sampling plans), optimisers and robust design.
	 * @details A derived class implements run(). Evaluation of a batch of points goes through
	 *          evaluateBatch(), so serial and parallel execution share the same code path.
	 */
	class Algorithm
	{
	public:
		virtual ~Algorithm() = default;

		/// Runs the algorithm on @p problem.
		virtual Result run(const Problem& problem) = 0;

		/// Seed of the random number generator. Same seed and same problem give the same result.
		void setSeed(std::uint32_t seed) { seed_ = seed; }
		std::uint32_t seed() const { return seed_; }

		/// Converts objectives to minimisation form (Maximize objectives are negated).
		static std::vector<double> toMinimisation(const Problem& problem, const std::vector<double>& f);

		/// Number of worker threads used to evaluate batches (1 = serial).
		/// Effective only when the library is built with OPTIPP_WITH_THREADPOOL.
		void setThreads(std::size_t threads) { threads_ = threads ? threads : 1; }
		std::size_t threads() const { return threads_; }

	protected:
		/**
		 * @brief Evaluates a batch of decision vectors.
		 * @details An exception thrown by the evaluation function marks that point as failed:
		 *          its objectives become +infinity (in the minimisation sense) and its constraint
		 *          becomes 1, so it is never selected as feasible.
		 *          With threads() > 1 the points are evaluated by a thread pool that is created on the
		 *          first parallel call and reused by the following ones (recreated if setThreads() changes
		 *          the count). The call returns only when every point has been evaluated.
		 * @note Not safe to call concurrently on the same algorithm object.
		 */
		std::vector<Evaluation> evaluateBatch(const Problem& problem,
		                                      const std::vector<std::vector<double>>& xs) const;

		/// Fills Result::pareto with the non-dominated feasible points, using @p fMin (minimisation form).
		static void fillPareto(Result& result, const std::vector<std::vector<double>>& fMin);

	private:
		std::uint32_t seed_{ 1 };
		std::size_t threads_{ 1 };
#ifdef OPTIPP_WITH_THREADPOOL
		/// Pool reused across evaluateBatch() calls; shared so that copies of the algorithm stay valid.
		mutable std::shared_ptr<TK4CPP::TP::ThreadPool> pool_;
		mutable std::size_t poolThreads_{ 0 };  ///< Worker count of pool_.
#endif
	};
}
