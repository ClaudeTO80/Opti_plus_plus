/** @file AnalysisSample.cpp  @brief Implementation of Sample and SamplesSet. */
#include "AnalysisSample.h"

using namespace std;
using namespace AnalysisGenerator;

Sample::Sample(const vector<double>& values)
{
	values_.assign(values.begin(), values.end());
	return;
}

/**
 * @brief Sets one value.
 * @details Returns false, and changes nothing, if @p index is negative or past the end of values_.
 */
bool Sample::setValue(double value,int index)
{
	if (index < 0 || index >= (int)values_.size())
		return false;

	values_[index] = value;
	return true;
}

SamplesSet::SamplesSet()
{
	samples_ = vector<shared_ptr<Sample>>();
}

size_t SamplesSet::dim() {return samples_.size();}
void SamplesSet::capacity(size_t dim) { samples_.reserve(dim); }
	
/**
 * @brief Inserts @p sample at position @p pos.
 * @details If pos is at or past the end, the set is first resized to pos + 1 entries filled with null pointers, and the sample is then
 * inserted at pos. This leaves a null entry at pos + 1. A negative pos is not checked. No caller in the library uses this overload.
 */
bool SamplesSet::add(shared_ptr<Sample> sample, int pos)
{
	if (pos >= (int)samples_.size())
		samples_.resize(pos+1);

	samples_.insert(begin(samples_) + pos, sample);

	return true;
}

/**
 * @brief Appends @p sample.
 * @details Always returns true.
 */
bool SamplesSet::add(shared_ptr<Sample> sample)
{
	samples_.push_back(sample);
	return true;
}

/**
 * @brief Appends a new Sample holding a copy of @p sample.
 * @details Always returns true.
 */
bool SamplesSet::add(vector<double> sample)
{
	auto temp = new Sample(sample);
	shared_ptr<Sample> tt;
	tt.reset(temp);
	samples_.push_back(tt);
	return true;
}

/*bool setValue(double value, int index, int pos)
{
	if (index < 0 || index >= samples_.size())
		return false;

	samples_[index]-> = value;
}*/

/**
 * @brief Returns the sample at position @p i, or null if i is past the end.
 * @details A negative i is not checked.
 */
shared_ptr<Sample> SamplesSet::get(int i)
{
	if (i >= (int)samples_.size())
		return {};
	else
		return samples_[i];
}
		
	
