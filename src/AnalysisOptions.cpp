/** @file AnalysisOptions.cpp  @brief Implementation of GeneratorOption and GeneratorOptions. */
#include "AnalysisOptions.h"
#include "Optipp_Exceptions.h"

using namespace std;
using namespace AnalysisGenerator;
		
void GeneratorOption::value(string value) { value_ = value; }
string GeneratorOption::asString() { return value_; };
				
GeneratorOption::GeneratorOption(string name, const string& def)
{
	name_ = name;
	value_ = def;
}

GeneratorOption::GeneratorOption(string name)
{
	name_ = name;
	value_ = "";
}


GeneratorOptions::GeneratorOptions(){}

/**
 * @brief Stores a new option, or returns the existing one with the same name.
 * @details The map insert does not overwrite, so for a name already present the old option is returned and the new value is discarded.
 * The name is appended to names_ in every case, so a repeated name appears twice there.
 */
const shared_ptr <GeneratorOption>& GeneratorOptions::addOption(string name, string value)
{
	GeneratorOption* opt = new GeneratorOption(name,value);
	shared_ptr<GeneratorOption> ptr(opt);
	//ptr.reset(opt);
	opts_.insert(make_pair(name, ptr));
	names_.push_back(name);
	return opts_.find(name)->second;
}

const shared_ptr <GeneratorOption>& GeneratorOptions::addOption(string name, int value)
{
	return addOption(name, to_string(value));
}

/**
 * @brief Stores @p value as the text produced by std::to_string.
 * @details std::to_string prints floating point values with six decimals, so 1e-7 is stored as 0.000000.
 */
const shared_ptr <GeneratorOption>& GeneratorOptions::addOption(string name, double value)
{
	return addOption(name, to_string(value));
}

/**
 * @brief Stores @p value like the double overload.
 */
const shared_ptr <GeneratorOption>& GeneratorOptions::addOption(string name, float value)
{
	return addOption(name, to_string(value));
}

bool GeneratorOptions::hasOption(string name) 
{ 
	return opts_.find(name) != opts_.end(); 
}

/**
 * @brief Returns the option named @p name.
 * @throws Optipp_MissingOptionException if there is no option with that name.
 */
const shared_ptr <GeneratorOption>& GeneratorOptions::getOption(string name) 
{ 
	if (hasOption(name))
		return opts_.find(name)->second;

	throw Optipp_MissingOptionException("Missing option " +  name);
}
	
