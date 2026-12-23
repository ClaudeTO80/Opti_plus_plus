#include "STLHeaders.h"
#include "LatinHypercube.h"


using namespace std;
using namespace AnalysisGenerator;

bool LatinHypercube::generateIndicesMatrix()
{

	int numVars = (int)bounds_.size();
	int locSamples = numSamples_;
	vector<vector<int>> subsets;
	subsets.reserve(numVars);
	matrixIndices_.clear();
	matrixIndices_.reserve(numSamples_);
	// One permutation of the strata per variable: each variable needs numSamples_ strata,
	// so there are numVars subsets (not numSamples_ of them).
	for (int j = 0; j < numVars; ++j)
	{
		vector<int> currSubset;
		currSubset.resize(numSamples_);
		iota(begin(currSubset), end(currSubset), 0);
		subsets.push_back(currSubset);
	}

	for (int i = 0; i < numSamples_; ++i)
	{
		vector<int> currSample;
		currSample.resize(numVars);

		for (int j = 0; j < numVars; ++j)
		{
			vector<int>& currSubset = subsets[j];
			std::uniform_int_distribution<int> pick(0, locSamples - 1);
			auto v1 = pick(gen_);
			currSample[j] = currSubset[v1];
			currSubset.erase(begin(currSubset) + v1);
		}
		--locSamples;
		matrixIndices_.push_back(currSample);
	}

	return true;
}

bool LatinHypercube::generate()
{
	numSamples_ = genopts_.getOption("numSamples")->value<int>();

	auto params = block_->getParameters();
	bounds_.clear();
	bounds_.reserve(params.size());

	for (auto& curr : params)
		bounds_.push_back(make_pair(curr->lb(), curr->ub()));

	generateIndicesMatrix();
	int numVars = (int)bounds_.size();
	//int locSamples = numSamples_;
	vector<vector<double>> tempSamples;
	tempSamples.reserve(numVars);

	for_each(begin(bounds_), end(bounds_), [&](pair<double, double> &curr)
	{
		vector<double> currSample;
		currSample.reserve(numSamples_+1);
		double min = curr.first;
		double max = curr.second;
		double step = (max - min) / numSamples_;

		for (int i = 0; i < numSamples_ + 1; ++i)
			currSample.push_back(min + step * i);

		tempSamples.push_back(currSample);
	});

	int i = 0;
	int j = 0;
	matrix_.resize(numSamples_);
	for_each(begin(matrixIndices_), end(matrixIndices_), [&](vector<int> &curr)
	{
		matrix_[i].resize(numVars);
		j = 0;
		for_each(begin(curr), end(curr), [&](int &currIndex)
		{
			matrix_[i][j] = (tempSamples[j][currIndex + 1]+tempSamples[j][currIndex])/2;
			++j;
		});

		++i;
	});

	

	return true;
}

void LatinHypercube::setNumSamples(int numSamples)
{
	numSamples_ = numSamples;
	return;
}

void LatinHypercube::dumpIndicesMatrix(ostream& os,bool headers, string separator)
{
	if (matrixIndices_.empty())
		return;

	int numSamples = (int)matrixIndices_.size();
	int numVars = (int)matrixIndices_[0].size();

	if (headers)
	{
		for (int j = 0; j < numVars; ++j)
		{
			if (j < (int)genopts_.names_.size())
				os << genopts_.names_[j].c_str() << separator.c_str();

			else
				os << "var_" + to_string(j) << separator.c_str();

		}
		os << endl;
	}

	for (int i = 0; i < numSamples; ++i)
	{
		for (int j = 0; j < numVars; ++j)
			os << matrixIndices_[i][j] << separator.c_str();

		os << endl;
	}

	return;
}

void LatinHypercube::dumpIndicesMatrix(	const string& fileName, 
										bool headers,
										ios_base::openmode mode,
										string separator)
{
	ofstream ofs(fileName, mode);
	dumpIndicesMatrix(ofs,headers, separator);
	ofs.close();
	return;
}