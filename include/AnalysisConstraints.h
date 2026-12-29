#pragma once

#include <string>
#include <vector>
#include <map>
#include <algorithm>
#include <memory>
#include "Bounds.h"

namespace AnalysisGenerator
{
	class AnalysisParametersBlock;
	class AnalysisObjectiveCreator;

	/**
	@brief 
	@details
	@since 0.1.0
	*/
	class AnalysisConstraint
	{
	public:
		/// Direction of a constraint: LB_ (value >= lb), UB_ (value <= ub), DB_ (lb <= value <= ub) or
		/// AV_ (value in a list of admissible values).
		enum ConstrType {LB_=0,UB_,DB_,AV_};
		/**
		@brief Returns name of constraint
		@details Returns name of constraint. It must be a string with at least 1 character
		@return name: name of objective
		@since 0.1.0
		*/
		std::string name();
		
		/// Direction of the constraint (one of ConstrType).
		ConstrType type();
		/// Lower limit of the constraint (meaningful for LB_ and DB_).
		double lb();
		/// Upper limit of the constraint (meaningful for UB_ and DB_).
		double ub();
		/// Admissible values of the constraint (meaningful for AV_).
		std::vector<double> values();
		/// True when @p value satisfies the constraint.
		bool isSatisfied(double value) const { return bound_->isSatisfied(value); }

	private:

		friend class AnalysisConstraintCreator;
		AnalysisConstraint(std::string name, double lb, double ub);
		AnalysisConstraint(std::string name, ConstrType type,double value);
		AnalysisConstraint(std::string name, std::vector<double> values);
		void buildBound();
		std::shared_ptr<const Bound> bound_ = std::make_shared<DoubleBounded>(0.0, 0.0);
		std::string name_{ "" };		/**< Name of constraint. It must be a non empty string @since 0.1.0*/
		double lb_{ 0 };
		double ub_{ 0 };
		std::vector<double> av_;
		ConstrType type_{DB_ };			/**< Direction of constraint. @since 0.1.0*/
	};

	/// @brief Factory of AnalysisConstraint objects.
	/// @details The constructors of AnalysisConstraint are private: constraints are created only through this class.
	class AnalysisConstraintCreator
	{
	public:
		/// Creates a double bounded constraint: lb <= value <= ub.
		static std::shared_ptr<AnalysisConstraint> createConstraint(std::string name, double lb, double ub);
		/// Creates a single-limit constraint: type LB_ (value >= @p value) or UB_ (value <= @p value).
		static std::shared_ptr<AnalysisConstraint> createConstraint(std::string name, AnalysisConstraint::ConstrType type, double value);
		/// Creates a constraint satisfied only by the values in @p values (type AV_).
		static std::shared_ptr<AnalysisConstraint> createConstraint(std::string name, std::vector<double> values);
		/// Creates a copy of @p constr, with its name, type and limits.
		static std::shared_ptr<AnalysisConstraint> createConstraint(const std::shared_ptr<AnalysisConstraint>& constr)
		{
			AnalysisConstraint* output;

			if (constr->type()==AnalysisConstraint::ConstrType::AV_)
				output = new AnalysisConstraint(constr->name(), constr->values());

			if (constr->type() == AnalysisConstraint::ConstrType::DB_)
				output = new AnalysisConstraint(constr->name(), constr->lb(), constr->ub());
			
			if (constr->type() == AnalysisConstraint::ConstrType::LB_)
				output = new AnalysisConstraint(constr->name(), constr->type(), constr->lb());
			
			if (constr->type() == AnalysisConstraint::ConstrType::UB_)
				output = new AnalysisConstraint(constr->name(), constr->type(), constr->ub());

			return std::shared_ptr< AnalysisConstraint>(output);

		}
	
	};

	/// @brief Ordered set of constraints, addressable by position and by name.
	class AnalysisConstraints
	{
	public:
				
		AnalysisConstraints();
		/// Number of constraints in the set.
		size_t dim();

		/// Name of the constraint at position @p index, or an empty string if @p index is out of range.
		std::string getName(int index);

		/// Constraint at position @p index, or null if @p index is out of range.
		std::shared_ptr<AnalysisConstraint> get(int index);
		/// Position of the constraint named @p name, or -1 if there is no such constraint.
		int getIndex(std::string name);

		/// All constraints, in insertion order.
		const std::vector<std::shared_ptr<AnalysisConstraint>>& getConstraints();

		/// Deep copy of the set: every constraint is copied.
		AnalysisConstraints clone()
		{
			AnalysisConstraints output;
			std::for_each(constrVect_.begin(), constrVect_.end(), [&](const std::shared_ptr<AnalysisConstraint>& curr)
			{
				auto temp = AnalysisConstraintCreator::createConstraint(curr);
				output.addConstraint(temp);
			});

			return output;
		}

	private:
		
		friend class AnalysisParametersBlock;

		void addConstraint(std::shared_ptr<AnalysisConstraint>& constr);

		std::shared_ptr<AnalysisConstraint> addConstraint(std::string name, double lb, double ub);
		std::shared_ptr<AnalysisConstraint> addConstraint(std::string name, AnalysisConstraint::ConstrType type, double value);
		std::shared_ptr<AnalysisConstraint> addConstraint(std::string name, std::vector<double> values);

		const int findElement(std::string name);

		std::vector<std::shared_ptr<AnalysisConstraint>> constrVect_;
		std::map<std::string, std::shared_ptr<AnalysisConstraint>> constr_;
		std::map<std::string, int> pos_;

	};
}

