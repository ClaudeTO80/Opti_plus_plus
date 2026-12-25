#pragma once
#include "STLHeaders.h"
#include "AnalysisParametersBlock.h"
#include "AnalysisOptions.h"

namespace AnalysisGenerator
{
	/// @brief Base class of the generators: they produce a matrix of samples from an AnalysisParametersBlock.
	class Generator
	{
	public:

		/// Writes the matrix to @p os, one sample per line, values separated by @p separator.
		/// If @p headers is true, the first line holds the parameter names. Returns false if the matrix is empty.
		bool dumpMatrix(std::ostream& os,
			bool headers = true,
			std::string separator = " ");

		/// Writes the matrix to the file @p fileName, opened with @p mode. Same format as the stream overload.
		bool dumpMatrix(const std::string& fileName,
			bool headers = true,
			std::ios_base::openmode mode = std::ios_base::out,
			std::string separator = " ");

		/// Sets the option @p name to @p value. Returns false if the option does not exist.
		bool setOption(std::string name, std::string value)
		{
			return genopts_.setOption(name, value);
		}

		/// Matrix of the last generation, one row per sample.
		const std::vector<std::vector<double>>& getMatrix() { return matrix_; }
		/// Generates the matrix. Implemented by each generator. Returns false on failure.
		virtual bool generate() = 0;
		/// Sets the default generator options. Implemented by each generator.
		virtual void setOptions() = 0;
		/// Parameter block the generator works on.
		std::shared_ptr<AnalysisParametersBlock> getBlock() { return block_; }
	protected:
		/// Generated matrix, one row per sample.
		std::vector<std::vector<double>> matrix_;
		/// Options of the generator.
		GeneratorOptions genopts_;
		/// Parameter block the generator works on.
		std::shared_ptr<AnalysisParametersBlock> block_;
	};
}
