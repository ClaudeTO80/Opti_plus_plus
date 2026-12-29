#pragma once
#include <cstddef>
#include <string>
#include <vector>
#include "Problem.h"

namespace AnalysisGenerator
{
	/**
	 * @brief Exchange format between the coordinator and the worker programs.
	 * @details Job and result files are JSON documents with a fixed schema (see the encode functions).
	 *          Every finite double is written with 17 significant digits, which reads back to the same value, so a
	 *          point evaluated in a worker gives exactly the bits it would give in-process. The non-finite
	 *          values, which JSON cannot express as numbers, are written as the strings "nan", "inf" and "-inf".
	 */
	namespace Wire
	{
		/// Command-line flag that makes a program act as a worker: `<program> --optipp-worker <job> <results>`.
		inline constexpr const char* kWorkerFlag = "--optipp-worker";

		/**
		 * @brief Encodes a job: the problem description (bounds, senses, constraints) and the samples to evaluate.
		 * @throws std::invalid_argument if a sample does not have problem.numVariables() entries.
		 */
		std::string encodeJob(const Problem& problem, const std::vector<std::vector<double>>& samples);

		/**
		 * @brief Decodes a job and checks that it describes @p problem exactly (dimensions, bounds, senses).
		 * @throws std::runtime_error if the text is malformed or describes a different problem.
		 */
		std::vector<std::vector<double>> decodeJob(const std::string& text, const Problem& problem);

		/// Encodes the evaluations of one job, in the order of the samples.
		std::string encodeResults(const std::vector<Evaluation>& evaluations);

		/**
		 * @brief Decodes the results of one job and checks their count and shape against @p problem.
		 * @throws std::runtime_error if the text is malformed or does not match the job.
		 */
		std::vector<Evaluation> decodeResults(const std::string& text, const Problem& problem, std::size_t expectedCount);
	}

	/**
	 * @brief Worker side of the distributed evaluation.
	 * @details Call it first in main() of a worker program, passing the same Problem the coordinator uses:
	 *          @code
	 *          int main(int argc, char* argv[]) {
	 *              Problem problem = makeProblem();
	 *              if (int rc = AnalysisGenerator::runWorkerIfRequested(argc, argv, problem); rc >= 0)
	 *                  return rc;
	 *              // ordinary program
	 *          }
	 *          @endcode
	 *          A point whose evaluation throws, or returns NaN, is written as failed; it is not an error of the worker.
	 * @return -1 when argv is not a worker invocation (the program continues normally); otherwise 0 on success,
	 *         or a non-zero code when the job could not be read or written. The coordinator treats a non-zero
	 *         exit as a failed job.
	 */
	int runWorkerIfRequested(int argc, char* argv[], const Problem& problem);
}
