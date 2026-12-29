/** @file AnGenUtils.cpp  @brief Definition of the non-template Stringify overload for std::string. */
#include <string>
#include "AnGenUtils.h"

using namespace AnalysisGenerator::Utils;
using namespace std;

/**
 * @brief Returns @p value unchanged.
 * @details This definition is in the global namespace. The declaration in AnGenUtils.h is in AnalysisGenerator::Utils and has no
 * definition in this file, so a call to that overload does not link.
 */
string Stringify(const string& value)
{
	return value;
}