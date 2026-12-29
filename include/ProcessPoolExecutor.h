#pragma once
#ifdef OPTIPP_WITH_PROCESSPOOL
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <vector>
#include "BatchExecutor.h"

namespace AnalysisGenerator
{
	/**
	 * @brief Evaluates batches in worker processes started with TK4CPP::Process.
	 * @details For each batch the executor splits the points into jobs of Options::chunkSize samples, writes
	 *          each job to a JSON file in a scratch directory and runs `<workerExecutable> --optipp-worker
	 *          <job> <results>` with at most Options::workers processes at a time (see runWorkerIfRequested).
	 *
	 *          Failure handling:
	 *          - a job that exits non-zero, times out, or leaves an unreadable result is split in two halves,
	 *            so that a single bad point is isolated from the others;
	 *          - a single point that keeps failing is retried Options::maxRetries times, then it is returned
	 *            as a failed evaluation (the same rule as the in-process path).
	 *          With no failures the results are bit-identical to the serial evaluation.
	 *
	 *          The executor is not thread-safe: do not call evaluate() concurrently on the same object.
	 */
	class ProcessPoolExecutor : public BatchExecutor
	{
	public:
		/// Settings of the pool. Every field has a default except workerExecutable.
		struct Options
		{
			std::filesystem::path workerExecutable;           ///< Program that calls runWorkerIfRequested(). Required.
			std::size_t workers = 2;                           ///< Maximum number of worker processes running at once (>= 1).
			std::size_t chunkSize = 64;                        ///< Samples per job (>= 1).
			std::chrono::milliseconds timeout{ 60000 };        ///< Wall-clock limit of one job; the process is killed after it.
			int maxRetries = 1;                                ///< Extra attempts for a single point before it is marked failed (>= 0).
			std::filesystem::path scratchDirectory;            ///< Where job files are written. Empty: the system temporary directory.
		};

		/// Counters accumulated over all calls of evaluate().
		struct Stats
		{
			std::size_t jobsRun = 0;       ///< Worker processes launched, including launches whose start failed.
			std::size_t jobsFailed = 0;    ///< Jobs that failed: non-zero exit, timeout, unreadable result, or a failed start.
			std::size_t pointsFailed = 0;  ///< Points the workers could not evaluate (crash or timeout) after the retries.
			                               ///< A point whose evaluation throws is reported by the worker as failed, and is not counted here.
		};

		/// @throws std::invalid_argument on an invalid option. @throws std::runtime_error if the worker program does not exist.
		explicit ProcessPoolExecutor(Options options);

		std::vector<Evaluation> evaluate(const Problem& problem, const std::vector<std::vector<double>>& xs) override;

		/// Settings the pool was created with.
		const Options& options() const { return options_; }
		/// Counters of the calls made so far.
		const Stats& stats() const { return stats_; }

	private:
		Options options_;
		Stats stats_;
	};
}
#endif
