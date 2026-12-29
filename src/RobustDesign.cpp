/**
 * @file RobustDesign.cpp
 * @brief Generator of perturbed samples around a nominal point for robust design.
 */
#include "RobustDesign.h"
#include "STLHeaders.h"


using namespace std;
using namespace AnalysisGenerator;

/**
 * @brief Appends the nominal point and numSamples_ perturbed copies of it to matrix_.
 * @details The first row is basicSample_ unchanged. Each further row perturbs every variable with a non-zero
 *          standard deviation by a normal draw around its nominal value; a variable with zero standard deviation
 *          is copied unchanged. The engine is default-constructed, so its seed is fixed and not taken from the
 *          options. matrix_ is not cleared first. The function always returns true.
 */
bool RobustDesignGenerator::generate()
{
	// Nominal point plus numSamples_ perturbations.
	int totSamples =numSamples_+1;
	matrix_.reserve(totSamples);
	default_random_engine generator;
	{
		auto curr = basicSample_;
		matrix_.push_back(curr);
		int dim= (int)curr.size();
		vector<normal_distribution<double>> distr;
		distr.reserve(curr.size());

		// The distribution of a zero-deviation variable is never sampled (see the loop below).
		for (int i = 0; i < dim; ++i)
		{
			if (stdDev_[i])
				distr.push_back(normal_distribution<double>(curr[i], stdDev_[i]));
			else
				distr.push_back(normal_distribution<double>(curr[i], 1));
		}
		for (int i = 0; i < numSamples_; ++i)
		{
			vector<double> currSample;
			currSample.reserve(dim);
			for (int j = 0; j < dim; ++j)
			{
				// Variables with zero standard deviation keep their nominal value.
				if (stdDev_[j])
					currSample.push_back(distr[j](generator));
				else
					currSample.push_back(curr[j]);

			}

			matrix_.push_back(currSample);
		}

	}

	return true;
}