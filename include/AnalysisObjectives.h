#pragma once

#include <string>
#include <vector>
#include <map>
#include <algorithm>
#include <memory>

namespace AnalysisGenerator
{
	class AnalysisParametersBlock;
	class AnalysisObjectiveCreator;

	/**
	@brief 
	@details
	@since 0.1.0
	*/
	class AnalysisObjective
	{
	public:
		/// Optimisation direction of an objective: MIN_ (minimise), MAX_ (maximise) or TARGET_ (reach a target value).
		enum ObjDir {MIN_=-1,MAX_=1,TARGET_=2};
		/**
		@brief Returns name of objective
		@details Returns name of objective. It must be a string with at least 1 character
		@return name: name of objective
		@since 0.1.0
		*/
		const std::string& name() { return name_; }
		
		/// Optimisation direction of the objective (one of ObjDir).
		ObjDir dir() { return dir_; }
		

	private:

		friend class AnalysisObjectiveCreator;
		AnalysisObjective(std::string name, ObjDir dir);// : name_(name), dir_(dir) {}
		std::string name_{ "" };		/**< Name of objective. It must be a non empty string @since 0.1.0*/
		ObjDir dir_{ MIN_ };			/**< Direction of objective. @since 0.1.0*/
	};

	/// @brief Factory of AnalysisObjective objects.
	/// @details The constructor of AnalysisObjective is private: objectives are created only through this class.
	class AnalysisObjectiveCreator
	{
	public:
		/// Creates an objective named @p name with direction @p dir.
		static std::shared_ptr<AnalysisObjective> createObjective(const std::string& name, AnalysisObjective::ObjDir dir);
		/// Creates a copy of @p obj, with its name and direction.
		static std::shared_ptr<AnalysisObjective> createObjective(const std::shared_ptr<AnalysisObjective>& obj)
		{
			return createObjective(obj->name(), obj->dir());
		}
	};

	/// @brief Ordered set of objectives, addressable by position and by name.
	class AnalysisObjectives
	{
	public:
				
		AnalysisObjectives() {}
		/// Number of objectives in the set.
		size_t dim() 
		{	
			return objsVect_.size();
		}

		/// Name of the objective at position @p index, or an empty string if @p index is out of range.
		std::string getName(int index)
		{
			
			if (index >= (int)objsVect_.size() || index<0)
				return "";

			return get(index)->name();
		}

		/// Objective at position @p index, or null if @p index is out of range.
		std::shared_ptr<AnalysisObjective> get(int index)
		{

			if (index >= (int)objsVect_.size() || index < 0)
				return {};

			return objsVect_[index];
		}

		/// Position of the objective named @p name, or -1 if there is no such objective.
		int getIndex(std::string name)
		{
			auto temp = pos_.find(name);

			if (temp == pos_.end())
				return -1;

			return temp->second;
		}

		/// All objectives, in insertion order.
		const std::vector<std::shared_ptr<AnalysisObjective>>& getObjectives() { return objsVect_; }
		
		/// Deep copy of the set: every objective is copied.
		AnalysisObjectives clone()
		{
			AnalysisObjectives output;
			std::for_each(objsVect_.begin(), objsVect_.end(), [&](const std::shared_ptr<AnalysisObjective>& curr)
			{
				auto temp=AnalysisObjectiveCreator::createObjective(curr);
				output.addObjective(temp);
			});

			return output;
		}

	private:
		
		friend class AnalysisParametersBlock;

		std::shared_ptr<AnalysisObjective> addObjective(std::shared_ptr<AnalysisObjective>& obj);

		std::shared_ptr<AnalysisObjective> addObjective(std::string name, AnalysisObjective::ObjDir dir);

		const int findElement(std::string name)
		{
			auto temp = pos_.find(name);

			if (temp == pos_.end())
				return -1;

			else
				return temp->second;
		}

		std::vector<std::shared_ptr<AnalysisObjective>> objsVect_;
		std::map<std::string, std::shared_ptr<AnalysisObjective>> objs_;
		std::map<std::string, int> pos_;

	};
}

