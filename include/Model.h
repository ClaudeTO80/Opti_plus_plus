#pragma once
#include "AnalysisParametersBlock.h"
#include "GenericGenerator.h"
#include "Algorithm.h"
#include "Problem.h"
#include <functional>
#include <iostream>

namespace AnalysisGenerator
{
	/// @brief Legacy model: couples a generator of samples with an objective function set by the user.
	class Model
	{

	public:
		Model();
		/// Creates a model with @p generator, working on the block of the generator.
		Model(std::shared_ptr<Generator>& generator);
		/// Sets the generator, and the block it works on.
		void setGenerator(std::shared_ptr<Generator>& generator);
		/// Sets the parameter block.
		void setBlock(std::shared_ptr<AnalysisParametersBlock>& block);
		/// Generates the samples with the generator and evaluates the objective function on each of them.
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

		/// Writes the samples to @p filename. @p opts is a combination of OPTIPP_DUMP_FEAS and OPTIPP_DUMP_PARETO.
		void dumpSamples(const std::string& filename, int opts);
		/// Sets the objective function. It receives the block and the index of a sample, and returns true when the sample was evaluated.
		void setObjf(std::function<bool(std::shared_ptr<AnalysisParametersBlock>&, int)> objf);
		/// Computes the correlation coefficients (delegates to AnalysisParametersBlock::evalCorrCoeff()).
		void evalCorrCoeff()
		{
			block_->evalCorrCoeff();
		}

		/// Number of worker threads for objective evaluation (1 = serial). Effective only when built with OPTIPP_WITH_THREADPOOL.
		void setThreads(std::size_t threads) { threads_ = threads ? threads : 1; }

		/// Enables or disables robust design. When enabled, run() evaluates @p numSamples perturbations per point
		/// and adds the mean and the standard deviation of each objective.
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