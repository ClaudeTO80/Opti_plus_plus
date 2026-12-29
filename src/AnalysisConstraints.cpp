/** @file AnalysisConstraints.cpp  @brief Implementation of AnalysisConstraint, its factory and the ordered constraint set. */
#include "STLHeaders.h"
#include "AnalysisConstraints.h"


using namespace std;
using namespace AnalysisGenerator;

string AnalysisConstraint::name() 
{ 
	return name_; 
}
		
AnalysisConstraint::ConstrType AnalysisConstraint::type() 
{ 
	return type_; 
}
		
double AnalysisConstraint::lb() 
{ 
	return lb_; 
}

double AnalysisConstraint::ub() 
{ 
	return ub_;
}

vector<double> AnalysisConstraint::values() 
{ 
	return av_; 
}
		
/**
 * @brief Double bounded constraint lb <= value <= ub.
 * @details An empty name returns early and leaves the object unset: empty name and bound [0, 0]. If lb > ub the limits are not stored
 * and the constraint is built as [0, 0] with type DB_. A NaN limit fails the same test and gives [0, 0] too.
 */
AnalysisConstraint::AnalysisConstraint(std::string name, double lb, double ub)
{
	if (name.empty())
		return;

	name_ = name;

	if (lb <= ub)
	{
		type_ = AnalysisConstraint::DB_;
		lb_ = lb;
		ub_ = ub;
		av_.clear();
	}
	buildBound();
}

/**
 * @brief Single-limit constraint: LB_ (value >= @p value) or UB_ (value <= @p value).
 * @details The other limit stays at 0. For any other type the constraint is built as [0, 0] with type DB_.
 * An empty name leaves the object unset, as in the double bounded constructor. A NaN value makes buildBound() throw.
 */
AnalysisConstraint::AnalysisConstraint(std::string name, ConstrType type, double value)
{
	if (name.empty())
		return;

	name_ = name;

	if (type == AnalysisConstraint::LB_ || type == AnalysisConstraint::UB_)
	{
		type_ = type;

		if (type == AnalysisConstraint::LB_)
			lb_ = value;

		if (type == AnalysisConstraint::UB_)
			ub_ = value;

		av_.clear();
	}
	buildBound();
}

/**
 * @brief Constraint satisfied only by the listed values (type AV_), compared exactly.
 * @details An empty list or a NaN value makes the ValuesList bound throw std::invalid_argument from buildBound().
 * An empty name leaves the object unset.
 */
AnalysisConstraint::AnalysisConstraint(std::string name, std::vector<double> values)
{
	if (name.empty())
		return;

	name_ = name;
	type_ = AnalysisConstraint::AV_;
	av_.clear();
	av_.assign(values.begin(), values.end());
	buildBound();
}

std::shared_ptr<AnalysisConstraint> AnalysisConstraintCreator::createConstraint(std::string name, double lb, double ub)
{
	return shared_ptr<AnalysisConstraint>(new AnalysisConstraint(name, lb, ub));
}

std::shared_ptr<AnalysisConstraint> AnalysisConstraintCreator::createConstraint(std::string name, AnalysisConstraint::ConstrType type, double value)
{
	return shared_ptr<AnalysisConstraint>(new AnalysisConstraint(name, type, value));
}

std::shared_ptr<AnalysisConstraint> AnalysisConstraintCreator::createConstraint(std::string name, std::vector<double> values)
{
	return shared_ptr<AnalysisConstraint>(new AnalysisConstraint(name, values));
}


/**
 * @brief Creates a double bounded constraint and appends it to the set.
 * @details The constraint is appended even if its name is empty or already used. For a duplicate name the vector keeps both entries,
 * while getIndex() and the name map keep the first one. The two overloads below behave the same way.
 * @return The new constraint.
 */
std::shared_ptr<AnalysisConstraint> AnalysisConstraints::addConstraint(std::string name, double lb, double ub)
{
	auto temp = AnalysisConstraintCreator::createConstraint(name, lb,ub);
	addConstraint(temp);
	return temp;
}

std::shared_ptr<AnalysisConstraint> AnalysisConstraints::addConstraint(std::string name, AnalysisConstraint::ConstrType type, double value)
{
	auto temp = AnalysisConstraintCreator::createConstraint(name, type,value);
	addConstraint(temp);
	return temp;
}

std::shared_ptr<AnalysisConstraint> AnalysisConstraints::addConstraint(std::string name, std::vector<double> values)
{
	
	auto temp= AnalysisConstraintCreator::createConstraint(name, values);
	addConstraint(temp);
	return temp;
}

AnalysisConstraints::AnalysisConstraints() {}
size_t AnalysisConstraints::dim()
{
	return constrVect_.size();
}

string AnalysisConstraints::getName(int index)
{

	if (index >= (int)constrVect_.size() || index < 0)
		return "";

	return get(index)->name();
}

shared_ptr<AnalysisConstraint> AnalysisConstraints::get(int index)
{

	if (index >= (int)constrVect_.size() || index < 0)
		return {};

	return constrVect_[index];
}

int AnalysisConstraints::getIndex(string name)
{
	auto temp = pos_.find(name);

	if (temp == pos_.end())
		return -1;

	return temp->second;
}

const vector<shared_ptr<AnalysisConstraint>>& AnalysisConstraints::getConstraints() { return constrVect_; }
	

/**
 * @brief Appends @p constr to the vector and to the name and position maps.
 * @details No null check is made. The maps use insert(), so for a duplicate name they keep the first entry.
 */
void AnalysisConstraints::addConstraint(shared_ptr<AnalysisConstraint>& constr)
{
	constrVect_.push_back(constr);
	constr_.insert(make_pair(constr->name(), constr));
	pos_.insert(make_pair(constr->name(), (int)constrVect_.size() - 1));
	return;
}
												
//std::shared_ptr<AnalysisConstraint> AnalysisConstraints::addConstraint(std::string name, double lb, double ub)
//{
//	shared_ptr<AnalysisConstraint> temp
//}
//
//std::shared_ptr<AnalysisConstraint> AnalysisConstraints::addConstraint(std::string name, AnalysisConstraint::ConstrType type, double value)
//{
//
//}
//
//std::shared_ptr<AnalysisConstraint> AnalysisConstraints::addConstraint(std::string name, std::vector<double> values)
//{
//
//}


/**
 * @brief Position of the constraint named @p name, or -1.
 * @details Same lookup as getIndex().
 */
const int AnalysisConstraints::findElement(string name)
{
	auto temp = pos_.find(name);

	if (temp == pos_.end())
		return -1;

	else
		return temp->second;
}



/**
 * @brief Creates bound_ from type_ and the limits.
 * @details LB_ gives LowerBounded(lb_), UB_ gives UpperBounded(ub_) and AV_ gives ValuesList(av_). Any other type gives DoubleBounded(lb_, ub_).
 * The bound constructors throw std::invalid_argument on a NaN limit or on an empty or NaN value list.
 */
void AnalysisConstraint::buildBound()
{
	switch (type_)
	{
	case LB_: bound_ = std::make_shared<LowerBounded>(lb_); break;
	case UB_: bound_ = std::make_shared<UpperBounded>(ub_); break;
	case AV_: bound_ = std::make_shared<ValuesList>(av_); break;
	default:  bound_ = std::make_shared<DoubleBounded>(lb_, ub_); break;
	}
}
