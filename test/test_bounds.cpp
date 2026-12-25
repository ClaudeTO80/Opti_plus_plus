// Unit test for the bound hierarchy (Bounds.h).
// Every check goes through a Bound pointer, so the virtual dispatch is exercised.
#include <cmath>
#include <cstdio>
#include <limits>
#include <memory>
#include <stdexcept>
#include <vector>
#include "Bounds.h"
#include "AnalysisConstraints.h"
#include "AnalysisParameters.h"
#include "Problem.h"

using namespace std;
using namespace AnalysisGenerator;

namespace
{
	const double inf = std::numeric_limits<double>::infinity();
	const double kNaN = std::numeric_limits<double>::quiet_NaN();

	int failures = 0;

	void check(bool cond, const char* what)
	{
		if (!cond)
		{
			++failures;
			std::printf("FAIL: %s\n", what);
		}
	}

	bool closeTo(double a, double b)
	{
		return std::fabs(a - b) < 1e-12;
	}

	// True when fn throws std::invalid_argument.
	bool throwsInvalid(void (*fn)())
	{
		try
		{
			fn();
		}
		catch (const std::invalid_argument&)
		{
			return true;
		}
		catch (...)
		{
		}
		return false;
	}
}

namespace AnalysisGenerator
{
	// Test-only friend of AnalysisParameter: exposes its private setters to the checks below.
	struct AnalysisParameterTestAccess
	{
		static bool setBounds(AnalysisParameter& p, double lb, double ub) { return p.setBounds(lb, ub); }
		static bool setValues(AnalysisParameter& p, double lb, double ub, double step) { return p.setValues(lb, ub, step); }
		static bool setValues(AnalysisParameter& p, double lb, double ub, int numElems) { return p.setValues(lb, ub, numElems); }
		static bool setValues(AnalysisParameter& p, const std::vector<double>& v) { return p.setValues(v); }
		static bool appendValues(AnalysisParameter& p, double lb, double ub, double step) { return p.appendValues(lb, ub, step); }
		static bool appendValues(AnalysisParameter& p, const std::vector<double>& v) { return p.appendValues(v); }
	};
}

int main()
{

	// FreeBound: everything but NaN is admissible.
	{
		unique_ptr<Bound> b(new FreeBound());
		check(b->isSatisfied(0.0), "free: 0 satisfied");
		check(b->isSatisfied(-1e300), "free: large negative satisfied");
		check(b->isSatisfied(inf), "free: +inf satisfied");
		check(!b->isSatisfied(kNaN), "free: NaN not satisfied");
		check(b->violation(5.0) == 0.0, "free: violation of satisfied value is 0");
		check(b->violation(kNaN) == inf, "free: violation of NaN is +inf");
	}

	// UpperBounded: value <= ub, inclusive.
	{
		unique_ptr<Bound> b(new UpperBounded(2.0));
		check(b->isSatisfied(2.0), "upper: boundary included");
		check(b->isSatisfied(-100.0), "upper: far below satisfied");
		check(!b->isSatisfied(2.0 + 1e-9), "upper: just above not satisfied");
		check(!b->isSatisfied(kNaN), "upper: NaN not satisfied");
		check(closeTo(b->violation(5.0), 3.0), "upper: violation is distance above ub");
		check(b->violation(1.0) == 0.0, "upper: violation below ub is 0");
		check(b->violation(kNaN) == inf, "upper: violation of NaN is +inf");
		check(b->violation(inf) == inf, "upper: violation of +inf is +inf");

		unique_ptr<Bound> open(new UpperBounded(inf));
		check(open->isSatisfied(1e300), "upper(+inf): finite values satisfied");
		check(open->isSatisfied(inf), "upper(+inf): +inf satisfied");
	}

	// LowerBounded: value >= lb, inclusive.
	{
		unique_ptr<Bound> b(new LowerBounded(-1.0));
		check(b->isSatisfied(-1.0), "lower: boundary included");
		check(!b->isSatisfied(-1.5), "lower: below not satisfied");
		check(b->isSatisfied(1e300), "lower: large positive satisfied");
		check(!b->isSatisfied(kNaN), "lower: NaN not satisfied");
		check(closeTo(b->violation(-4.0), 3.0), "lower: violation is distance below lb");
		check(b->violation(0.0) == 0.0, "lower: violation above lb is 0");
		check(b->violation(-inf) == inf, "lower: violation of -inf is +inf");
	}

	// DoubleBounded: lb <= value <= ub.
	{
		unique_ptr<Bound> b(new DoubleBounded(0.0, 1.0));
		check(b->isSatisfied(0.0), "double: lower boundary included");
		check(b->isSatisfied(1.0), "double: upper boundary included");
		check(b->isSatisfied(0.5), "double: interior satisfied");
		check(!b->isSatisfied(-1e-12), "double: below not satisfied");
		check(!b->isSatisfied(1.0 + 1e-12), "double: above not satisfied");
		check(!b->isSatisfied(kNaN), "double: NaN not satisfied");
		check(closeTo(b->violation(-0.25), 0.25), "double: violation below lb");
		check(closeTo(b->violation(1.75), 0.75), "double: violation above ub");
		check(b->violation(0.3) == 0.0, "double: violation inside is 0");

		unique_ptr<Bound> point(new DoubleBounded(2.0, 2.0));
		check(point->isSatisfied(2.0), "double(degenerate): the single point is satisfied");
		check(!point->isSatisfied(2.0000001), "double(degenerate): other values not satisfied");
	}

	// ValuesList: exact by default, with tolerance on request.
	{
		unique_ptr<Bound> b(new ValuesList({ 1.0, 2.5, 4.0 }));
		check(b->isSatisfied(2.5), "list: listed value satisfied");
		check(!b->isSatisfied(2.5000001), "list: unlisted value not satisfied (exact)");
		check(!b->isSatisfied(kNaN), "list: NaN not satisfied");
		check(closeTo(b->violation(3.0), 0.5), "list: violation is distance to nearest value (2.5)");
		check(closeTo(b->violation(4.5), 0.5), "list: violation above last value");
		check(b->violation(2.5) == 0.0, "list: violation of listed value is 0");

		unique_ptr<Bound> tol(new ValuesList({ 1.0, 2.0 }, 0.01));
		check(tol->isSatisfied(1.005), "list(tol): value within tolerance satisfied");
		check(!tol->isSatisfied(1.02), "list(tol): value outside tolerance not satisfied");

		unique_ptr<Bound> infList(new ValuesList({ inf }));
		check(infList->isSatisfied(inf), "list: +inf matches +inf");
		check(!infList->isSatisfied(1e300), "list: finite value does not match +inf");
	}

	// Constructors reject invalid arguments.
	check(throwsInvalid([]() { UpperBounded{ kNaN }; }), "upper: NaN limit rejected");
	check(throwsInvalid([]() { LowerBounded{ kNaN }; }), "lower: NaN limit rejected");
	check(throwsInvalid([]() { DoubleBounded{ 2.0, 1.0 }; }), "double: lb > ub rejected");
	check(throwsInvalid([]() { DoubleBounded{ kNaN, 1.0 }; }), "double: NaN limit rejected");
	check(throwsInvalid([]() { ValuesList{ std::vector<double>{} }; }), "list: empty list rejected");
	check(throwsInvalid([]() { ValuesList{ std::vector<double>{ kNaN } }; }), "list: NaN value rejected");
	check(throwsInvalid([]() { ValuesList{ std::vector<double>{ 1.0 }, -0.1 }; }), "list: negative tolerance rejected");

	// Polymorphic use: one vector of bounds, one loop, one check per value.
	{
		vector<unique_ptr<Bound>> bounds;
		bounds.emplace_back(new FreeBound());
		bounds.emplace_back(new UpperBounded(10.0));
		bounds.emplace_back(new LowerBounded(0.0));
		bounds.emplace_back(new DoubleBounded(0.0, 10.0));
		bounds.emplace_back(new ValuesList({ 0.0, 5.0, 10.0 }));

		const double value = 5.0;
		const bool expected[] = { true, true, true, true, true };
		for (size_t i = 0; i < bounds.size(); ++i)
			check(bounds[i]->isSatisfied(value) == expected[i], "polymorphic: value 5 satisfies all bounds");
	}

	// AnalysisConstraint: its bound is built from the constraint definition.
	{
		auto db = AnalysisConstraintCreator::createConstraint("db", -1.0, 1.0);
		check(db->isSatisfied(0.0) && db->isSatisfied(-1.0) && db->isSatisfied(1.0), "constraint DB: limits inclusive");
		check(!db->isSatisfied(1.5) && !db->isSatisfied(kNaN), "constraint DB: outside and NaN not satisfied");

		auto lb = AnalysisConstraintCreator::createConstraint("lb", AnalysisConstraint::LB_, 1.0);
		check(lb->isSatisfied(1.0) && !lb->isSatisfied(0.5), "constraint LB: lower limit only");

		auto ub = AnalysisConstraintCreator::createConstraint("ub", AnalysisConstraint::UB_, 2.0);
		check(ub->isSatisfied(-50.0) && !ub->isSatisfied(2.1), "constraint UB: upper limit only");

		auto av = AnalysisConstraintCreator::createConstraint("av", std::vector<double>{ 1.0, 2.0 });
		check(av->isSatisfied(2.0) && !av->isSatisfied(3.0), "constraint AV: listed values only");

		check(throwsInvalid([]() { AnalysisConstraintCreator::createConstraint("e", std::vector<double>{}); }),
		      "constraint AV: empty list rejected");
	}

	// AnalysisParameter: its bound is built on creation and on copy.
	{
		auto p = AnalysisParameterCreator::createParameter("p", 0.0, 1.0);
		check(p->isSatisfied(0.0) && p->isSatisfied(1.0), "parameter: bounds inclusive");
		check(!p->isSatisfied(1.1) && !p->isSatisfied(kNaN), "parameter: outside and NaN not satisfied");

		auto v = AnalysisParameterCreator::createParameter("v", std::vector<double>{ 1.0, 2.0 });
		check(v->isSatisfied(2.0) && !v->isSatisfied(1.5), "parameter values: listed values only");

		auto copy = AnalysisParameterCreator::createParameter(v);
		check(copy->isSatisfied(1.0) && !copy->isSatisfied(1.5), "parameter copy keeps the values bound");
		auto copyB = AnalysisParameterCreator::createParameter(p);
		check(copyB->isSatisfied(0.5) && !copyB->isSatisfied(2.0), "parameter copy keeps the interval bound");
	}

	// AnalysisParameter setters: each one must refresh the bound it is checked against.
	// A rejected call (empty list, zero step count, lb >= ub) must leave the parameter unchanged.
	{
		auto p = AnalysisParameterCreator::createParameter("s", 0.0, 1.0);
		check(AnalysisParameterTestAccess::setValues(*p, 0.0, 1.0, 0.5) && p->isSatisfied(0.5), "setValues step: listed value accepted");
		check(!p->isSatisfied(0.25) && !p->isSatisfied(1.0), "setValues step: unlisted values and excluded end point rejected");

		check(AnalysisParameterTestAccess::setValues(*p, 0.0, 1.0, 4) && p->isSatisfied(0.75) && !p->isSatisfied(0.6),
		      "setValues count: four equispaced values");
		check(!AnalysisParameterTestAccess::setValues(*p, 0.0, 0.0, 0.5) && p->isSatisfied(0.75),
		      "setValues step: empty range rejected, previous values kept");
		check(!AnalysisParameterTestAccess::setValues(*p, 0.0, 1.0, 0) && p->isSatisfied(0.75),
		      "setValues count: zero elements rejected, previous values kept");

		check(!AnalysisParameterTestAccess::setValues(*p, std::vector<double>{}) && p->isSatisfied(0.75),
		      "setValues list: empty list rejected, previous values kept");
		check(AnalysisParameterTestAccess::setValues(*p, std::vector<double>{ 2.0, 7.0 }) && p->isSatisfied(7.0) && !p->isSatisfied(0.75),
		      "setValues list: replaces the values and the bound");

		check(AnalysisParameterTestAccess::appendValues(*p, std::vector<double>{ 9.0 }) && p->isSatisfied(9.0) && p->isSatisfied(2.0),
		      "appendValues list: adds to the existing values");
		check(AnalysisParameterTestAccess::appendValues(*p, 10.0, 11.0, 0.5) && p->isSatisfied(10.5) && p->isSatisfied(7.0),
		      "appendValues step: adds the generated values");
		check(!AnalysisParameterTestAccess::appendValues(*p, 5.0, 5.0, 0.5) && p->isSatisfied(10.5),
		      "appendValues step: empty range rejected, values kept");
		check(!AnalysisParameterTestAccess::appendValues(*p, std::vector<double>{}) && !p->isSatisfied(3.0),
		      "appendValues list: empty list rejected, values kept");

		check(AnalysisParameterTestAccess::setBounds(*p, 2.0, 3.0) && p->isSatisfied(2.5) && !p->isSatisfied(7.0),
		      "setBounds: interval replaces the list of values");
		check(p->lb() == 2.0 && p->ub() == 3.0, "setBounds: lb and ub updated");
		check(!AnalysisParameterTestAccess::setBounds(*p, 3.0, 3.0) && p->isSatisfied(2.5),
		      "setBounds: lb == ub rejected, interval kept");
		check(!AnalysisParameterTestAccess::setBounds(*p, 4.0, 3.0) && p->isSatisfied(2.5),
		      "setBounds: lb > ub rejected, interval kept");

		// Appending after setBounds starts a list: the interval is no longer the bound.
		check(AnalysisParameterTestAccess::appendValues(*p, std::vector<double>{ 8.0 }) && p->isSatisfied(8.0) && !p->isSatisfied(2.5),
		      "appendValues after setBounds: the bound becomes the new list");
	}

	// Problem: variable bounds and constraint convention g(x) <= 0.
	{
		Problem prob({ { 0.0, 1.0 }, { -1.0, 1.0 } }, { Sense::Minimize }, 1,
		             [](const std::vector<double>& x) {
		                 Evaluation e;
		                 e.objectives = { x[0] };
		                 e.constraints = { x[1] };
		                 return e;
		             });
		check(prob.withinBounds({ 0.5, 0.0 }), "problem: interior point within bounds");
		check(!prob.withinBounds({ 1.5, 0.0 }), "problem: variable above its bound");
		check(!prob.withinBounds({ 0.5 }), "problem: wrong dimension not within bounds");
		check(closeTo(totalViolation({ 0.3, -1.0, 2.0 }), 2.3), "problem: total violation sums positive g only");
		check(totalViolation({ kNaN }) == inf, "problem: NaN constraint counts as infinite violation");
	}

	if (failures == 0)
		std::printf("bounds: all checks passed\n");
	else
		std::printf("bounds: %d check(s) failed\n", failures);
	return failures == 0 ? 0 : 1;
}
