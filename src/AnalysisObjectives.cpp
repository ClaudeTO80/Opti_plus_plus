/** @file AnalysisObjectives.cpp  @brief Implementation of AnalysisObjective, its factory and the ordered objective set. */
#include "AnalysisObjectives.h"

using namespace std;
using namespace AnalysisGenerator;

AnalysisObjective::AnalysisObjective(std::string name, ObjDir dir) : name_(name), dir_(dir) {}

/**
 * @brief Creates an objective named @p name with direction @p dir.
 * @details Returns null if @p name is empty.
 */
shared_ptr<AnalysisObjective> AnalysisObjectiveCreator::createObjective(const std::string& name, AnalysisObjective::ObjDir dir)
{
	if (name.empty())
		return {};

	else
		return std::shared_ptr<AnalysisObjective>(new AnalysisObjective(name, dir));
}

/**
 * @brief Appends a non-null objective to the vector and to the name and position maps.
 * @details A null pointer is not added. No check is made for a duplicate name: the vector keeps both entries, while the maps keep the first one.
 * Returns @p obj in every case.
 */
std::shared_ptr<AnalysisObjective> AnalysisObjectives::addObjective(shared_ptr<AnalysisObjective>& obj)
{
	if (obj.get())
	{
		objsVect_.push_back(obj);
		objs_.insert(make_pair(obj->name(), obj));
		pos_.insert(make_pair(obj->name(), (int)objsVect_.size() - 1));
	}
		
	return obj;
}

/**
 * @brief Creates an objective and appends it to the set.
 * @details Returns null, and adds nothing, if @p name is empty. A duplicate name is appended as described for the pointer overload.
 */
std::shared_ptr<AnalysisObjective> AnalysisObjectives::addObjective(std::string name, AnalysisObjective::ObjDir dir)
{
	auto temp = AnalysisObjectiveCreator::createObjective(name, dir);
	return addObjective(temp);
}
