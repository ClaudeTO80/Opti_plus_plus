#pragma once
#include "STLHeaders.h"
#include "DoeGenerator.h"
#include "AnalysisOptions.h"

namespace AnalysisGenerator
{
	/// @brief Options of the full factorial generator. It has no options of its own.
	class FullFactorialOptions : public GeneratorOptions
	{
	public:
		FullFactorialOptions() {}
		
	};

	/// @brief Full factorial design: all combinations of the levels of the variables.
	class FullFactorial : public DoeGenerator
	{
	public:
		/// Creates a full factorial generator working on @p block.
		FullFactorial(std::shared_ptr<AnalysisParametersBlock>& block): DoeGenerator(block) 
		{
			setOptions();
		}

		/// Generates the design: every combination of the levels.
		bool generate() override;
		/// Generates the matrix of level indices, one row per combination.
		bool generateIndicesMatrix();
		
		/// Writes the matrix of level indices to @p os.
		void dumpIndicesMatrix(std::ostream& os, std::string separator = " ");
		/// Writes the matrix of level indices to the file @p fileName.
		void dumpIndicesMatrix(const std::string& fileName, std::ios_base::openmode mode = std::ios_base::out, std::string separator = " ");
		/// Adds one level option per variable without fixed values (default 10 levels).
		void setOptions() override 
		{
			auto params = block_->getParameters();

			for (auto& curr : params)
				if (curr->values().empty())
				{
					genopts_.addOption(curr->name(), 10);
				}
		}
		
	private:
		std::vector<std::vector<int>> matrixIndices_;
		std::vector<int> levels_;
		//std::shared_ptr<FullFactorialOptions> ffopts_;

		void setLevels(const std::vector<int>& levels);
		

	}; 
}