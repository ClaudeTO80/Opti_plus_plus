#pragma once
#include "STLHeaders.h"
#include "GenericGenerator.h"
#include "AnalysisParametersBlock.h"

namespace AnalysisGenerator
{
	/// @brief Base class of the design-of-experiments generators (Full Factorial, Latin Hypercube).
	class DoeGenerator : public Generator
	{
	public:

		//DoeGenerator(const std::vector<std::pair<double, double>>& bounds) : bounds_(bounds) {};
		/// Creates a generator working on @p block.
		DoeGenerator(std::shared_ptr<AnalysisParametersBlock>& block)
		{
			block_ = block;
			return;
		}
		/// Sets the bounds of the design variables: one pair (lower, upper) per variable.
		void setBounds(const std::vector<std::pair<double, double>>& bounds) { bounds_ = bounds; }
		/// Appends the bounds of one more design variable.
		void addBound(const std::pair<double, double>& bounds)
		{
			bounds_.push_back(bounds);
		}

		/// Returns a copy of matrix_. Does not call generate().
		std::vector<std::vector<double>> getMatrix();
		

		/// Generates the design. Implemented by the derived generators.
		virtual bool generate() = 0;
		/// True when the rows of the design are randomly permuted.
		bool randomSorting() { return randomSorting_; }
		/// Enables or disables the random permutation of the rows.
		void randomSorting(bool value) { randomSorting_=value; }

	protected:
		/// Whether the rows of the design are randomly permuted.
		bool randomSorting_{ false };
		/// Lower and upper bound of each design variable.
		std::vector<std::pair<double, double>> bounds_;
		/*std::shared_ptr<AnalysisParametersBlock> block_;*/
		
	};

	/*class ActiveDoeGenerator : public DoeGenerator
	{
	public:
		ActiveDoeGenerator(const std::vector<std::pair<double, double>>& bounds) : bounds_(bounds) {};
		ActiveDoeGenerator() {}
		void setBounds(const std::vector<std::pair<double, double>>& bounds) { bounds_ = bounds; }
		void addBound(const std::pair<double, double>& bounds)
		{
			bounds_.push_back(bounds);
		}
	protected:
		std::vector<std::pair<double, double>> bounds_;
	};*/
}