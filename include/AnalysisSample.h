#pragma once
#include <vector>
#include <string>
#include <memory>

namespace AnalysisGenerator
{
	class SamplesSet;
	/// @brief A single sample of an analysis: one value per parameter.
	class Sample
	{
	public:
		friend class AnalysisParametersBlock;
		friend class SamplesSet;
		/// Values of the sample, one per parameter.
		const std::vector<double>& getValues() { return values_; }
	private:
		
		Sample(const std::vector<double>& values);
		bool setValue(double value,int index);
		std::vector<double> values_;
	};

	/// @brief Set of samples of an analysis.
	class SamplesSet
	{
		friend class AnalysisParametersBlock;
	public:
		SamplesSet();
		/// Number of samples in the set.
		size_t dim();
		/// Reserves storage for @p dim samples. It does not change the number of samples.
		void capacity(size_t dim);
		
	private:

		bool add(std::shared_ptr<Sample> sample, int pos);
		bool add(std::shared_ptr<Sample> sample);
		bool add(std::vector<double> sample);
		/*bool setValue(double value, int index, int pos)
		{
			if (index < 0 || index >= samples_.size())
				return false;

			samples_[index]-> = value;
		}*/

		std::shared_ptr<Sample> get(int i);
		std::vector<std::shared_ptr<Sample>> samples_;
		//int numElems_{ 0 };

	};
}