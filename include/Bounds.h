#pragma once

#include <cstddef>
#include <vector>

namespace AnalysisGenerator
{
	/**
	 * @brief Abstract base class for a bound on a scalar value.
	 * @details The same hierarchy applies to a design parameter, to a constraint value and to an
	 *          objective value: the class does not know what it is applied to, the caller passes the
	 *          value to check. Each derived class defines an admissible set through isSatisfied().
	 *          NaN never satisfies a bound.
	 */
	class Bound
	{
	public:
		virtual ~Bound() = default;

		/**
		 * @brief Tells whether a value belongs to the admissible set of the bound.
		 * @param value Value of a design parameter, of a constraint or of an objective.
		 * @return true if @p value satisfies the bound, false otherwise (including NaN).
		 */
		virtual bool isSatisfied(double value) const = 0;

		/**
		 * @brief Distance of a value from the admissible set.
		 * @details Returns 0 when the value is satisfied. Returns +infinity for NaN, so that NaN is
		 *          never reported as a small violation. Otherwise returns the distance to the nearest
		 *          admissible value.
		 * @param value Value to check.
		 * @return Non-negative violation.
		 */
		double violation(double value) const;

	private:
		/**
		 * @brief Distance of a value that is known not to satisfy the bound, and is not NaN.
		 * @param value Value to check, not NaN and not satisfied.
		 * @return Strictly positive distance from the admissible set.
		 */
		virtual double distanceOutside(double value) const = 0;
	};

	/**
	 * @brief Bound with no restriction: every value is admissible except NaN.
	 */
	class FreeBound final : public Bound
	{
	public:
		bool isSatisfied(double value) const override;

	private:
		double distanceOutside(double value) const override;
	};

	/**
	 * @brief Bound with an upper limit only: admissible values satisfy value <= ub.
	 */
	class UpperBounded final : public Bound
	{
	public:
		/**
		 * @param ub Upper limit (inclusive). It may be +infinity. It must not be NaN.
		 * @throws std::invalid_argument if @p ub is NaN.
		 */
		explicit UpperBounded(double ub);

		bool isSatisfied(double value) const override;
		/// Upper limit (inclusive).
		double ub() const { return ub_; }

	private:
		double distanceOutside(double value) const override;
		double ub_;
	};

	/**
	 * @brief Bound with a lower limit only: admissible values satisfy value >= lb.
	 */
	class LowerBounded final : public Bound
	{
	public:
		/**
		 * @param lb Lower limit (inclusive). It may be -infinity. It must not be NaN.
		 * @throws std::invalid_argument if @p lb is NaN.
		 */
		explicit LowerBounded(double lb);

		bool isSatisfied(double value) const override;
		/// Lower limit (inclusive).
		double lb() const { return lb_; }

	private:
		double distanceOutside(double value) const override;
		double lb_;
	};

	/**
	 * @brief Bound with both limits: admissible values satisfy lb <= value <= ub.
	 */
	class DoubleBounded final : public Bound
	{
	public:
		/**
		 * @param lb Lower limit (inclusive).
		 * @param ub Upper limit (inclusive).
		 * @throws std::invalid_argument if a limit is NaN or if @p lb is greater than @p ub.
		 */
		DoubleBounded(double lb, double ub);

		bool isSatisfied(double value) const override;
		/// Lower limit (inclusive).
		double lb() const { return lb_; }
		/// Upper limit (inclusive).
		double ub() const { return ub_; }

	private:
		double distanceOutside(double value) const override;
		double lb_;
		double ub_;
	};

	/**
	 * @brief Bound with a finite set of admissible values.
	 * @details A value satisfies the bound when it is within @ref tolerance of one of the admissible
	 *          values. The default tolerance of zero means exact comparison.
	 */
	class ValuesList final : public Bound
	{
	public:
		/**
		 * @param values    Admissible values. Must not be empty and must not contain NaN.
		 * @param tolerance Absolute tolerance (>= 0) for the comparison.
		 * @throws std::invalid_argument if @p values is empty, contains NaN, or @p tolerance is negative or NaN.
		 */
		explicit ValuesList(std::vector<double> values, double tolerance = 0.0);

		bool isSatisfied(double value) const override;
		/// Admissible values.
		const std::vector<double>& values() const { return values_; }
		/// Absolute tolerance of the comparison.
		double tolerance() const { return tolerance_; }

	private:
		double distanceOutside(double value) const override;
		std::vector<double> values_;
		double tolerance_;
	};
}
