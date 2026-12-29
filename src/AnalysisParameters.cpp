/** @file AnalysisParameters.cpp  @brief Parameter bounds, fixed value lists and the ordered parameter set. */
#include "AnalysisParameters.h"


using namespace std;
using namespace AnalysisGenerator;

AnalysisParameter::AnalysisParameter(std::string name, double lb, double ub)
{
	name_ = name;
	lb_ = lb;
	ub_ = ub;
	refreshBound();
}

/**
 * @brief Creates a parameter with fixed values.
 * @details lb_ and ub_ are left at 0. The bound is a ValuesList built by refreshBound().
 */
AnalysisParameter::AnalysisParameter(string name, const vector<double>& values)
{
	name_ = name;
	values_ = values;
	refreshBound();
}

AnalysisParameter::AnalysisParameter(string name, double lb, double ub, int dim)
{
	name_ = name;
	lb_ = lb;
	ub_ = ub;
	dim_ = dim;
	refreshBound();
}

/**
 * @brief Creates a parameter with fixed values; @p dim is not stored.
 * @details dim_ keeps its default of 0, so the parameter is scalar.
 */
AnalysisParameter::AnalysisParameter(string name, const vector<double>& values, int dim)
{
	name_ = name;
	values_ = values;
	refreshBound();
}

/**
 * @brief Appends a non-null parameter. No check is made for a duplicate name.
 * @details A null pointer is ignored. The two name maps (params_ and pos_) keep the first parameter registered under a name,
 * while the ordered vector keeps every call, so a duplicate name stays in getParameters(). The name overloads below reject duplicates.
 * @return @p param, unchanged.
 */
std::shared_ptr<AnalysisParameter> AnalysisParameters::addParameter(shared_ptr<AnalysisParameter>& param)
{
	if (param.get())
	{
		paramsVect_.push_back(param);
		params_.insert(make_pair(param->name(), param));
		pos_.insert(make_pair(param->name(), (int)paramsVect_.size() - 1));
	}
		
	return param;
}

/**
 * @brief Creates and appends a scalar parameter with bounds lb <= value <= ub.
 * @details Returns null, and adds nothing, if a parameter named @p name exists or if the creator rejects the arguments (empty name, lb >= ub).
 */
shared_ptr<AnalysisParameter> AnalysisParameters::addParameter(string name, double lb, double ub)
{
	if (params_.find(name) == params_.end())
	{
		auto temp = AnalysisParameterCreator::createParameter(name, lb, ub);
		return addParameter(temp);
	}
	else
		return {};
}

/**
 * @brief Creates and appends a scalar parameter with fixed values.
 * @details Returns null, and adds nothing, if a parameter named @p name exists or if the creator rejects the arguments (empty name or empty values).
 */
shared_ptr<AnalysisParameter> AnalysisParameters::addParameter(string name, const vector<double>& values)
{
	if (params_.find(name) == params_.end())
	{
		auto temp = AnalysisParameterCreator::createParameter(name, values);
		return addParameter(temp);
	}
	else
		return {};
}

/**
 * @brief Creates and appends a parameter with bounds; @p dim is checked but not stored.
 * @details Returns null, and adds nothing, if a parameter named @p name exists or if the creator rejects the arguments (empty name, lb >= ub, dim <= 0).
 * The resulting parameter is scalar, because the creator uses the 3-argument constructor.
 */
shared_ptr<AnalysisParameter> AnalysisParameters::addParameter(string name, double lb, double ub, int dim)
{
	if (params_.find(name) == params_.end())
	{
		auto temp = AnalysisParameterCreator::createParameter(name, lb, ub, dim);
		return addParameter(temp);
	}

	else
		return {};
}

/**
 * @brief Creates and appends a parameter with fixed values; @p dim is checked but not stored.
 * @details Returns null, and adds nothing, if a parameter named @p name exists or if the creator rejects the arguments (empty name, empty values, dim <= 0).
 * The resulting parameter is scalar.
 */
shared_ptr<AnalysisParameter> AnalysisParameters::addParameter(string name, const vector<double>& values, int dim)
{
	if (params_.find(name) == params_.end())
	{
		auto temp = AnalysisParameterCreator::createParameter(name, values, dim);
		return addParameter(temp);
	}
	else
		return {};
}

/**
 * @brief Returns the parameter at position @p index, or null if index is past the end.
 * @details A negative index is not checked.
 */
shared_ptr<AnalysisParameter> AnalysisParameters::getParameter(int index)
{
	shared_ptr<AnalysisParameter> temp;
	return index < (int)paramsVect_.size() ? paramsVect_[index] : temp;
}

shared_ptr<AnalysisParameter> AnalysisParameters::getParameter(string name)
{
	auto param = params_.find(name);
	return param != params_.end() ? param->second : shared_ptr<AnalysisParameter>{};
}

/**
 * @brief Values lb + i * step for i below a count, where count is (ub - lb) / step truncated to int.
 * @details An empty vector is returned when the count is zero. @p step is not checked.
 */
const vector<double> AnalysisParameter::createValues(double lb, double ub, double step )
{
	vector<double> output;
	int dim=(int)((ub-lb)/step);
	output.reserve(dim);
	
	for (int i=0;i<dim;++i)
		output.push_back(lb+i*step);
	
	return output;
	
}

/**
 * @brief numElems values lb + i * step for i < numElems, with step (ub - lb) / numElems.
 * @details numElems is not checked. Zero gives an empty vector. A negative value is converted to a very large unsigned count before reserve().
 */
const vector<double> AnalysisParameter::createValues(double lb, double ub, int numElems)
{
	vector<double> output;
	double step=(ub-lb)/numElems;
	output.reserve(numElems);
	
	for (int i=0;i<numElems;++i)
		output.push_back(lb+i*step);
	
	return output;	
}

/**
 * @brief Sets the bounds lb <= value <= ub and clears the fixed values.
 * @details Returns false, and changes nothing, unless lb < ub.
 */
bool  AnalysisParameter::setBounds(double lb, double ub)
{
	if (lb<ub)
	{
		lb_=lb;
		ub_=ub;
		values_.clear();
		refreshBound();
		return true;
	}
	
	else
		return false;
}

/**
 * @brief Replaces the fixed values by createValues(lb, ub, step).
 * @details Returns false, and changes nothing, if the generated list is empty. lb_ and ub_ are kept but are not used while values_ is not empty.
 */
bool  AnalysisParameter::setValues(double lb, double ub, double step )
{
	auto temp=createValues(lb,ub,step);
	
	if (temp.empty())
		return false;
	
	else
	{
		values_=temp;
		refreshBound();
		return true;
	}
	
}

/**
 * @brief Replaces the fixed values by createValues(lb, ub, numElems).
 * @details Same rules as the step overload.
 */
bool  AnalysisParameter::setValues(double lb, double ub, int numElems)
{
	auto temp=createValues(lb,ub, numElems);
	
	if (temp.empty())
		return false;
	
	else
	{
		values_=temp;
		refreshBound();
		return true;
	}
}

/**
 * @brief Replaces the fixed values.
 * @details Returns false, and changes nothing, if @p values is empty. A NaN value makes refreshBound() throw after values_ has
 * been replaced, so bound_ keeps the previous bound.
 */
bool  AnalysisParameter::setValues(const vector<double>& values)
{
	if (values.empty())
		return false;
	
	else
	{
		values_=values;
		refreshBound();
		return true;
	}
}

/**
 * @brief Appends createValues(lb, ub, step) to values_.
 * @details Returns false, and changes nothing, if the generated list is empty. Duplicates are kept. If values_ was empty, the bound
 * becomes a ValuesList of the appended values and the lb_ to ub_ range is no longer used.
 */
bool  AnalysisParameter::appendValues(double lb, double ub, double step )
{
	auto temp=createValues(lb,ub,step);
	
	if (temp.empty())
		return false;
	
	else
	{
		values_.reserve(values_.size()+temp.size());
		values_.insert(values_.end(), temp.begin(), temp.end());
		refreshBound();
		return true;
	}
}

/**
 * @brief Appends createValues(lb, ub, numElems) to values_.
 * @details Same rules as the step overload.
 */
bool  AnalysisParameter::appendValues(double lb, double ub, int numElems)
{
	auto temp=createValues(lb,ub,numElems);
	
	if (temp.empty())
		return false;
	
	else
	{
		values_.reserve(values_.size()+temp.size());
		values_.insert(values_.end(), temp.begin(), temp.end());
		refreshBound();
		return true;
	}
}

/**
 * @brief Appends @p values to values_.
 * @details Returns false, and changes nothing, if @p values is empty. Duplicates are kept. As in setValues(), a NaN value makes
 * refreshBound() throw after values_ has changed.
 */
bool  AnalysisParameter::appendValues(const vector<double>& values)
{
	if (values.empty())
		return false;
	
	else
	{
		values_.reserve(values_.size()+values.size());
		values_.insert(values_.end(), values.begin(), values.end());
		refreshBound();
		return true;
	}
}

/**
 * @brief Rebuilds bound_ from values_ and the limits.
 * @details A non-empty values_ gives a ValuesList with exact comparison. Otherwise bound_ is a DoubleBounded on lb_ and ub_.
 */
void AnalysisParameter::refreshBound()
{
	if (!values_.empty())
		bound_ = std::make_shared<ValuesList>(values_);
	else
		bound_ = std::make_shared<DoubleBounded>(lb_, ub_);
}
