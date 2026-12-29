/** @file FullFactorial.cpp
 *  @brief Full factorial design: level indices in mixed-radix order, and the mapping of levels to values.
 */
#include "STLHeaders.h"
#include "FullFactorial.h"


using namespace std;
using namespace AnalysisGenerator;

bool FullFactorial::generateIndicesMatrix()
{
	int numVars = (int)levels_.size();
	int currLevel = 0;

	// The product of an empty list of levels is 1: with no variables the matrix has one empty row.
	auto numSamples = accumulate(begin(levels_), end(levels_), 1, std::multiplies<int>());

	matrixIndices_.clear();
	matrixIndices_.reserve(numSamples);
	for (int i = 0; i < numSamples; ++i)
	{
		vector<int> currSample;
		currSample.reserve(numVars);
		currSample.assign(numVars, 0);
		matrixIndices_.push_back(currSample);
	}

	// Variable k changes once every (product of the levels of variables 0 to k-1) rows and cycles
	// through its levels, so variable 0 varies fastest.
	currLevel = numVars - 1;
	int locNumSamples = numSamples;
	auto myvector = levels_;
	std::reverse(myvector.begin(), myvector.end());

	for_each(myvector.begin(), myvector.end(), [&](int curr)
	{
		// Requires every level count to be at least 1: a zero count divides by zero here, and nothing checks it.
		locNumSamples /= curr;
		int pos = 0;
		for (int i = 0; i < numSamples; ++i)
		{
			matrixIndices_[i][currLevel] = pos++ / locNumSamples;
			if ((pos / locNumSamples) == curr)
				pos = 0;
		}
		--currLevel;
	});

	return true;
}

bool FullFactorial::generate()
{
	auto params=block_->getParameters();

	// levels_ is rebuilt on every call: without this, a second generate() appends levels.
	levels_.clear();
	for (auto& curr : params)
	{
		if (genopts_.hasOption(curr->name()))
		{
			/*auto temp = genopts_.getOption(curr->name());*/
			/*	genopts_.getOption(curr->name());
				auto temp = genopts_.getOption(curr->name());
				if (temp.get())*/
			levels_.push_back(genopts_.getOption(curr->name())->value<int>());
		}
		else
			levels_.push_back((int)curr->values().size());
	}

	int numVars = (int)levels_.size();
	generateIndicesMatrix();

	int numSamples = (int)matrixIndices_.size();
	vector<vector<double>> values;
	values.reserve(numVars);
	for (int i = 0; i < numVars; ++i)
	{
		auto currParam = params[i];
		vector<double> currVar;
		currVar.reserve(levels_[i]);

		if (currParam->values().empty())
		{
			auto min = currParam->lb();// bounds_[i].first;
			auto max = currParam->ub();//bounds_[i].second;
			int numDiscr = levels_[i];
			// One level on a continuous parameter takes its lower bound (avoids 0/0 = NaN).
			double step = numDiscr > 1 ? (max - min) / (numDiscr - 1) : 0.0;

			for (int j = 0; j < numDiscr; ++j)
				currVar.push_back(min + step * j);
		}
		else
			currVar = currParam->values();

		values.push_back(currVar);
	}

	// Row i takes, for each variable, the value at the level index stored in matrixIndices_[i].
	matrix_.clear();
	matrix_.reserve(numSamples);

	for (int i = 0; i < numSamples; ++i)
	{
		vector<double> currSample;
		currSample.reserve(numVars);
		auto currIndices = matrixIndices_[i];
		for (int j = 0; j < numVars; ++j)
			currSample.push_back(values[j][currIndices[j]]);

		matrix_.push_back(currSample);
	}

	return true;
}

void FullFactorial::setLevels(const std::vector<int>& levels)
{ 
	levels_ = levels; 
	return;
}

void FullFactorial::dumpIndicesMatrix(ostream& os, string separator)
{
	// Each row is written as its indices, each followed by the separator, then a newline. An empty matrix writes nothing.
	if (matrixIndices_.size() == 0)
		return;

	int numSamples = (int)matrixIndices_.size();
	int numVars = (int)matrixIndices_[0].size();

	for (int i = 0; i < numSamples; ++i)
	{
		for (int j = 0; j < numVars; ++j)
			os << matrixIndices_[i][j] << separator.c_str();

		os << endl;
	}

	return;
}

void FullFactorial::dumpIndicesMatrix(	const string& fileName,
												ios_base::openmode mode, 
												string separator)
{
	// The file is opened, and truncated or appended as mode says, even when there is nothing to write.
	ofstream ofs(fileName, mode);
	dumpIndicesMatrix(ofs, separator);
	ofs.close();
	return;
}