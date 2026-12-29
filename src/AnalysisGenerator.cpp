/** @file AnalysisGenerator.cpp  @brief Generator::dumpMatrix: writes the design matrix as delimited text. */
#include "AnalysisGenerator.h"
#include "STLHeaders.h"

using namespace std;
using namespace AnalysisGenerator;

/**
 * @brief Writes the design matrix to @p os, one sample per line.
 * @details Returns false, and writes nothing, if the matrix is empty. With @p headers, the first line holds the option names of genopts_
 * in insertion order, and var_<j> for columns without a name. The column count is taken from the first row and the other rows are not checked.
 * Every value is followed by @p separator.
 */
bool Generator::dumpMatrix(	ostream& os, 
							bool headers, 
							string separator)
{  
	if (matrix_.empty())
		return false;

	int numSamples = (int)matrix_.size();
	int numVars = (int)matrix_[0].size();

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
			os << matrix_[i][j] << separator.c_str();

		os << endl;
	}

	return true;
}

/**
 * @brief Writes the design matrix to a file.
 * @details The file is opened with @p mode before the matrix is checked, so an empty matrix still creates or truncates it.
 * Returns false if the file cannot be opened or the matrix is empty.
 */
bool Generator::dumpMatrix(	const string& fileName,
							bool headers,
							ios_base::openmode mode,
							string separator)
{
	ofstream ofs(fileName, mode);

	if (!ofs.is_open())
		return false;

	return dumpMatrix(ofs, headers, separator);
}

