/** @file DoeGenerator.cpp  @brief Implementation of DoeGenerator::getMatrix. */
#include "DoeGenerator.h"
#include "STLHeaders.h"

using namespace std;
using namespace AnalysisGenerator;

/**
 * @brief Returns a copy of matrix_.
 * @details Does not call generate(): the result is whatever matrix_ holds at the time of the call.
 */
vector<vector<double>> DoeGenerator::getMatrix() 
{ 
	return matrix_; 
};

