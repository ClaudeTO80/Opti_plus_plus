/**
 * @file ProcessPoolExecutor.cpp
 * @brief Scheduling of job ranges over worker processes, with splitting, retries and timeouts.
 */
#ifdef OPTIPP_WITH_PROCESSPOOL
#include "ProcessPoolExecutor.h"

#include <algorithm>
#include <deque>
#include <fstream>
#include <memory>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>

#include "DistributedExecution.h"
#include "TK4CPP/Process.hpp"

namespace AnalysisGenerator
{
	namespace
	{
		namespace fs = std::filesystem;
		using Clock = std::chrono::steady_clock;

		/// Half-open range [begin, end) of samples, with the attempts already made on a single point.
		struct Range
		{
			std::size_t begin;
			std::size_t end;
			int attempts;
		};

		/// One running worker process and what it was asked to evaluate.
		struct Active
		{
			std::unique_ptr<TK4CPP::Process::Process> process;
			Range range;
			/// File that the worker writes its results to.
			fs::path resultPath;
			/// Time after which the worker is terminated, if it has not finished by then.
			Clock::time_point deadline;
		};

		/// Removes the scratch directory when the batch is finished, also on error.
		struct ScratchGuard
		{
			fs::path path;
			// Errors from remove_all are ignored: the scratch directory is only a temporary.
			~ScratchGuard()
			{
				std::error_code ec;
				fs::remove_all(path, ec);
			}
		};

		/**
		 * @brief Creates a new, empty subdirectory of base, or of the system temporary directory when base is empty.
		 * @details Tries up to 100 random names of the form optipp-pool-N-N. Throws if base cannot be created or
		 *          no name can be created.
		 */
		fs::path createScratch(const fs::path& base)
		{
			fs::path root = base.empty() ? fs::temp_directory_path() : base;
			std::error_code ec;
			fs::create_directories(root, ec);
			if (ec)
				throw std::runtime_error("ProcessPoolExecutor: cannot use scratch directory " + root.string());

			std::random_device rd;
			for (int tries = 0; tries < 100; ++tries)
			{
				fs::path candidate = root / ("optipp-pool-" + std::to_string(rd()) + "-" + std::to_string(rd()));
				if (fs::create_directory(candidate, ec))
					return candidate;
			}
			throw std::runtime_error("ProcessPoolExecutor: cannot create a scratch directory under " + root.string());
		}

		/** @brief Reads a whole file as text. @details Returns an empty string if the file cannot be opened; the caller treats that as an invalid result. */
		std::string readText(const fs::path& path)
		{
			std::ifstream in(path, std::ios::binary);
			if (!in)
				return {};
			std::ostringstream buf;
			buf << in.rdbuf();
			return buf.str();
		}

		/** @brief Writes a whole file, replacing it. @details Throws if the write fails; the exception propagates out of evaluate(). */
		void writeText(const fs::path& path, const std::string& text)
		{
			std::ofstream out(path, std::ios::binary | std::ios::trunc);
			out << text;
			out.flush();
			if (!out)
				throw std::runtime_error("ProcessPoolExecutor: cannot write " + path.string());
		}
	}

	ProcessPoolExecutor::ProcessPoolExecutor(Options options)
		: options_(std::move(options))
	{
		if (options_.workerExecutable.empty())
			throw std::invalid_argument("ProcessPoolExecutor: the worker executable is required");
		if (options_.workers == 0)
			throw std::invalid_argument("ProcessPoolExecutor: workers must be at least 1");
		if (options_.chunkSize == 0)
			throw std::invalid_argument("ProcessPoolExecutor: chunkSize must be at least 1");
		if (options_.timeout.count() <= 0)
			throw std::invalid_argument("ProcessPoolExecutor: timeout must be positive");
		if (options_.maxRetries < 0)
			throw std::invalid_argument("ProcessPoolExecutor: maxRetries must not be negative");

		std::error_code ec;
		if (!fs::is_regular_file(options_.workerExecutable, ec))
			throw std::runtime_error("ProcessPoolExecutor: worker executable not found: " + options_.workerExecutable.string());
		// Resolved to an absolute path now, when the executor is created.
		options_.workerExecutable = fs::absolute(options_.workerExecutable);
	}

	/**
	 * @brief Evaluates the points in worker processes. The failure rules are described in the class comment.
	 * @details The points are cut into ranges of Options::chunkSize and queued in order. Up to Options::workers
	 *          jobs run at once. A job writes its samples to job-N.json in a scratch directory and runs the worker
	 *          with result-N.json as its result file. N counts the launches made by this call, so retries and
	 *          splits get new names. The loop polls the running jobs: a finished job is read by accept(), and a job
	 *          still running after its deadline is terminated and waited for. A job that fails goes to onFailure().
	 *          When a pass finds no finished job, the loop sleeps for 1 ms. The scratch directory is removed when the
	 *          call returns or throws. Each point is set once: by an accepted job, or to failedEvaluation() when its
	 *          single-point range has used up its retries.
	 */
	std::vector<Evaluation> ProcessPoolExecutor::evaluate(const Problem& problem,
	                                                      const std::vector<std::vector<double>>& xs)
	{
		std::vector<Evaluation> out(xs.size());
		if (xs.empty())
			return out;

		ScratchGuard scratch{ createScratch(options_.scratchDirectory) };
		std::size_t nextId = 0;

		std::deque<Range> queue;
		for (std::size_t b = 0; b < xs.size(); b += options_.chunkSize)
			queue.push_back({ b, std::min(b + options_.chunkSize, xs.size()), 0 });

		// Handles a range whose job failed: split it, retry a single point, or give up on it.
		auto onFailure = [&](Range r)
		{
			++stats_.jobsFailed;
			if (r.end - r.begin > 1)
			{
				std::size_t mid = r.begin + (r.end - r.begin) / 2;
				queue.push_front({ mid, r.end, 0 });
				queue.push_front({ r.begin, mid, 0 });
			}
			else if (r.attempts < options_.maxRetries)
			{
				queue.push_back({ r.begin, r.end, r.attempts + 1 });
			}
			else
			{
				out[r.begin] = failedEvaluation(problem);
				++stats_.pointsFailed;
			}
		};

		auto launch = [&](Range r) -> std::unique_ptr<Active>
		{
			std::size_t id = nextId++;
			fs::path jobPath = scratch.path / ("job-" + std::to_string(id) + ".json");
			fs::path resultPath = scratch.path / ("result-" + std::to_string(id) + ".json");

			std::vector<std::vector<double>> samples(xs.begin() + static_cast<std::ptrdiff_t>(r.begin),
			                                         xs.begin() + static_cast<std::ptrdiff_t>(r.end));
			writeText(jobPath, Wire::encodeJob(problem, samples));

			// The worker is started with its standard input set to StdinMode::Null.
			TK4CPP::Process::Options popts;
			popts.stdin_mode = TK4CPP::Process::StdinMode::Null;
			auto process = std::make_unique<TK4CPP::Process::Process>(
				options_.workerExecutable.string(),
				std::vector<std::string>{ Wire::kWorkerFlag, jobPath.string(), resultPath.string() },
				popts);
			// Counted even when the start below fails.
			++stats_.jobsRun;
			// A failed start returns nullptr; the caller then passes the range to onFailure().
			if (!process->start())
				return nullptr;
			return std::make_unique<Active>(Active{ std::move(process), r, resultPath,
			                                        Clock::now() + options_.timeout });
		};

		// Reads the results of a finished job into out. Returns false when they are missing or invalid.
		// A job is accepted only if its exit status reports success and its result text decodes for this problem and range.
		auto accept = [&](Active& a) -> bool
		{
			auto status = a.process->wait();
			if (!status || !status->success())
				return false;
			try
			{
				std::vector<Evaluation> evals = Wire::decodeResults(readText(a.resultPath), problem,
				                                                    a.range.end - a.range.begin);
				for (std::size_t k = 0; k < evals.size(); ++k)
					out[a.range.begin + k] = std::move(evals[k]);
				return true;
			}
			catch (const std::exception&)
			{
				return false;
			}
		};

		std::vector<std::unique_ptr<Active>> active;
		while (!queue.empty() || !active.empty())
		{
			while (active.size() < options_.workers && !queue.empty())
			{
				Range r = queue.front();
				queue.pop_front();
				if (auto a = launch(r))
					active.push_back(std::move(a));
				else
					onFailure(r);
			}

			bool progressed = false;
			for (std::size_t i = 0; i < active.size();)
			{
				Active& a = *active[i];
				bool finished = !a.process->is_running();
				bool ok = false;

				if (finished)
				{
					ok = accept(a);
				}
				else if (Clock::now() >= a.deadline)
				{
					a.process->terminate();  // blocks until the worker is gone
					a.process->wait();
					finished = true;
				}

				if (!finished)
				{
					++i;
					continue;
				}

				Range r = a.range;
				active.erase(active.begin() + static_cast<std::ptrdiff_t>(i));
				if (!ok)
					onFailure(r);
				progressed = true;
			}

			if (!progressed && !active.empty())
				// No job finished in this pass: wait 1 ms before polling again.
				std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}
		return out;
	}
}
#endif
