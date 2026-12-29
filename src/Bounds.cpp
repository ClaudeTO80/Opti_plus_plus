/** @file Bounds.cpp  @brief Implementation of the Bound classes: satisfaction, distance and violation. */
#include "Bounds.h"

#include <cmath>
#include <limits>
#include <stdexcept>

namespace AnalysisGenerator
{
	double Bound::violation(double value) const
	{
		if (std::isnan(value))
			return std::numeric_limits<double>::infinity();
		if (isSatisfied(value))
			return 0.0;
		return distanceOutside(value);
	}

	// FreeBound

	bool FreeBound::isSatisfied(double value) const
	{
		return !std::isnan(value);
	}

	double FreeBound::distanceOutside(double /*value*/) const
	{
		// Unreachable through Bound::violation(): every non-NaN value is satisfied.
		return 0.0;
	}

	// UpperBounded

	UpperBounded::UpperBounded(double ub) : ub_(ub)
	{
		if (std::isnan(ub))
			throw std::invalid_argument("UpperBounded: upper limit is NaN");
	}

	bool UpperBounded::isSatisfied(double value) const
	{
		return value <= ub_;  // false for NaN
	}

	double UpperBounded::distanceOutside(double value) const
	{
		return value - ub_;
	}

	// LowerBounded

	LowerBounded::LowerBounded(double lb) : lb_(lb)
	{
		if (std::isnan(lb))
			throw std::invalid_argument("LowerBounded: lower limit is NaN");
	}

	bool LowerBounded::isSatisfied(double value) const
	{
		return value >= lb_;  // false for NaN
	}

	double LowerBounded::distanceOutside(double value) const
	{
		return lb_ - value;
	}

	// DoubleBounded

	/**
	 * @brief Checks the limits.
	 * @details Checks for NaN limits first, then for lb > ub. Throws std::invalid_argument on either failure.
	 */
	DoubleBounded::DoubleBounded(double lb, double ub) : lb_(lb), ub_(ub)
	{
		if (std::isnan(lb) || std::isnan(ub))
			throw std::invalid_argument("DoubleBounded: a limit is NaN");
		if (!(lb <= ub))
			throw std::invalid_argument("DoubleBounded: lower limit greater than upper limit");
	}

	bool DoubleBounded::isSatisfied(double value) const
	{
		return value >= lb_ && value <= ub_;  // false for NaN
	}

	double DoubleBounded::distanceOutside(double value) const
	{
		return value < lb_ ? lb_ - value : value - ub_;
	}

	// ValuesList

	/**
	 * @brief Validates and stores the admissible values.
	 * @details Checks, in order: values not empty, no NaN value, tolerance neither NaN nor negative. The first failure throws std::invalid_argument.
	 */
	ValuesList::ValuesList(std::vector<double> values, double tolerance)
		: values_(std::move(values)), tolerance_(tolerance)
	{
		if (values_.empty())
			throw std::invalid_argument("ValuesList: no admissible value given");
		for (double v : values_)
			if (std::isnan(v))
				throw std::invalid_argument("ValuesList: an admissible value is NaN");
		if (std::isnan(tolerance) || tolerance < 0.0)
			throw std::invalid_argument("ValuesList: tolerance must be a non-negative number");
	}

	bool ValuesList::isSatisfied(double value) const
	{
		for (double allowed : values_)
		{
			// The equality test also accepts matching infinities, for which the difference is NaN.
			if (value == allowed || std::fabs(value - allowed) <= tolerance_)
				return true;
		}
		return false;
	}

	double ValuesList::distanceOutside(double value) const
	{
		double best = std::numeric_limits<double>::infinity();
		for (double allowed : values_)
		{
			const double d = std::fabs(value - allowed);
			if (d < best)
				best = d;
		}
		return best;
	}
}
