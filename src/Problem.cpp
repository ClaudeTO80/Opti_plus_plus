#include "Problem.h"
#include <cmath>
#include <limits>
#include <stdexcept>
#include <string>

namespace AnalysisGenerator
{
	Problem::Problem(std::vector<std::pair<double, double>> bounds,
	                 std::vector<Sense> senses,
	                 std::size_t numConstraints,
	                 Function f)
		: bounds_(std::move(bounds)),
		  senses_(std::move(senses)),
		  numConstraints_(numConstraints),
		  f_(std::move(f))
	{
		if (bounds_.empty())
			throw std::invalid_argument("Problem: at least one decision variable is required");
		if (senses_.empty())
			throw std::invalid_argument("Problem: at least one objective is required");
		if (!f_)
			throw std::invalid_argument("Problem: evaluation function is empty");

		for (std::size_t i = 0; i < bounds_.size(); ++i)
			if (!(bounds_[i].first <= bounds_[i].second))
				throw std::invalid_argument("Problem: lower bound greater than upper bound for variable " + std::to_string(i));
		variableBounds_.reserve(bounds_.size());
		for (const auto& b : bounds_)
			variableBounds_.emplace_back(b.first, b.second);
	}

	bool Problem::withinBounds(const std::vector<double>& x) const
	{
		if (x.size() != variableBounds_.size())
			return false;
		for (std::size_t i = 0; i < x.size(); ++i)
			if (!variableBounds_[i].isSatisfied(x[i]))
				return false;
		return true;
	}

	Evaluation Problem::evaluate(const std::vector<double>& x) const
	{
		if (x.size() != bounds_.size())
			throw std::invalid_argument("Problem::evaluate: expected " + std::to_string(bounds_.size()) +
			                            " variables, got " + std::to_string(x.size()));

		Evaluation e = f_(x);
		if (e.objectives.size() != senses_.size())
			throw std::logic_error("Problem::evaluate: evaluation function returned the wrong number of objectives");
		if (e.constraints.size() != numConstraints_)
			throw std::logic_error("Problem::evaluate: evaluation function returned the wrong number of constraints");
		return e;
	}

	Evaluation failedEvaluation(const Problem& problem)
	{
		Evaluation e;
		e.objectives.reserve(problem.numObjectives());
		for (Sense s : problem.senses())
			e.objectives.push_back(s == Sense::Minimize ? std::numeric_limits<double>::infinity()
			                                            : -std::numeric_limits<double>::infinity());
		e.constraints.assign(problem.numConstraints(), 1.0);
		e.failed = true;
		return e;
	}

	Evaluation evaluateOrFail(const Problem& problem, const std::vector<double>& x)
	{
		try
		{
			Evaluation e = problem.evaluate(x);
			for (double v : e.objectives)
				if (std::isnan(v))
					return failedEvaluation(problem);
			return e;
		}
		catch (const std::exception&)
		{
			return failedEvaluation(problem);
		}
	}

	double violationOf(const Evaluation& e)
	{
		if (e.failed)
			return std::numeric_limits<double>::infinity();
		return totalViolation(e.constraints);
	}

	double totalViolation(const std::vector<double>& constraints)
	{
		static const UpperBounded kConstraintBound(0.0);  // g(x) <= 0 is satisfied
		double v = 0.0;
		for (double g : constraints)
			v += kConstraintBound.violation(g);
		return v;
	}
}
