#pragma once
#include "AnalysisParametersBlock.h"
#include "GenericGenerator.h"
#include "Algorithm.h"
#include "Problem.h"
#include <functional>
#include <iostream>

namespace AnalysisGenerator
{
	class Model
	{

	public:
		Model();
		Model(std::shared_ptr<Generator>& generator);
		void setGenerator(std::shared_ptr<Generator>& generator);
		void setBlock(std::shared_ptr<AnalysisParametersBlock>& block);
		void run();

		/**
		 * @brief Runs an algorithm of the Algorithm hierarchy on the problem described by this model.
		 * @details Adapts the parameter block to a Problem:
		 *          - decision variables: the scalar, continuous parameters of the block, with their bounds;
		 *          - objectives: the objectives of the block, Minimize for MIN_ and Maximize for MAX_;
		 *          - constraints: the constraints of the block, in the convention g(x) <= 0 when satisfied.
		 *          Each point is evaluated with the function set by setObjf on a private copy of the block,
		 *          so the evaluation is safe when the algorithm runs in parallel. The block and the
		 *          generator are not modified: the solutions are returned in the Result.
		 *          The number of threads is set on the algorithm (Algorithm::setThreads), not on the model.
		 * @param algorithm Explorer, Optimizer (e.g. Nsga2) or RobustDesignAlgorithm.
		 * @return Result of the algorithm.
		 * @throws std::logic_error if no block or no objective function is set.
		 * @throws std::invalid_argument if a parameter has fixed values or is an array, or an objective
		 *         has direction TARGET_: these are not supported by the Algorithm hierarchy yet.
		 */
		Result run(Algorithm& algorithm);

		void dumpSamples(const std::string& filename, int opts);
		void setObjf(std::function<bool(std::shared_ptr<AnalysisParametersBlock>&, int)> objf);
		void evalCorrCoeff()
		{
			block_->evalCorrCoeff();
		}

		/// Number of worker threads for objective evaluation (1 = serial). Effective only when built with OPTIPP_WITH_THREADPOOL.
		void setThreads(std::size_t threads) { threads_ = threads ? threads : 1; }

		void setRobustDesign(bool value, int numSamples)
		{
			robustDesign_ = value;
			numSamples_ = numSamples;
		}

	private:
		std::vector<bool> evalObjectives(std::size_t dim);

		/// Builds the Problem adapter described in run(Algorithm&). Captures copies, not this.
		Problem toProblem();

		std::size_t threads_{ 1 };
		std::shared_ptr<AnalysisParametersBlock> block_;
		std::shared_ptr<Generator> generator_;
		std::function<bool(std::shared_ptr<AnalysisParametersBlock>&, int)> objf_;
		/*std::function<bool(std::shared_ptr<AnalysisParametersBlock>&, int)> preFeas_{ nullptr };*/
		std::function<bool(std::shared_ptr<AnalysisParametersBlock>&, int)> postFeas_{ nullptr };
		bool robustDesign_{ false };
		int numSamples_{ 0 };
		/// Names of the objectives of the block before robust design added mean_/stdvar_ (recorded on the first robust run).
		std::vector<std::string> robustBaseObjNames_;
	};
}