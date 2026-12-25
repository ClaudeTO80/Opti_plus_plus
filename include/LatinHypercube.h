#pragma once
#include <vector>
#include <memory>
#include <random>
#include <cstdint>
#include "DoeGenerator.h"
#include "AnalysisOptions.h"

namespace AnalysisGenerator
{
	/// @brief Latin hypercube design over the bounds of the design variables.
	class LatinHypercube : public DoeGenerator
	{
	public:
		//LatinHypercube(const std::vector<std::pair<double, double>>& bounds) :DoeGenerator(bounds) {}
		/// Creates a Latin hypercube generator working on @p block.
		LatinHypercube(std::shared_ptr<AnalysisParametersBlock>& block) :DoeGenerator(block)
		{
			setOptions();
		}

		/// Generates the design: one sample per stratum of each variable.
		bool generate() override;
		/// Generates the matrix of stratum indices, one row per sample.
		bool generateIndicesMatrix();

		/// Seeds the generator used to permute the strata (reproducible designs).
		void setSeed(std::uint32_t seed) { gen_.seed(seed); }
		/// Sets the number of samples of the design.
		void setNumSamples(int numSamples);
		/// Writes the matrix of stratum indices to @p os. Same format as the other dump functions.
		void dumpIndicesMatrix(	std::ostream& os, 
								bool headers = true, 
								std::string separator = " ");
		/// Writes the matrix of stratum indices to the file @p fileName.
		void dumpIndicesMatrix(	const std::string& fileName, 
								bool headers = true, 
								std::ios_base::openmode mode = std::ios_base::out, 
								std::string separator = " ");
		/// Adds the default option numSamples (1000).
		void setOptions() override
		{
			genopts_.addOption("numSamples", 1000);
			return;
		}
	private:
		std::vector<std::vector<int>> matrixIndices_;
		int numSamples_{ 0 };
		std::mt19937 gen_{ 1 };

	};
}