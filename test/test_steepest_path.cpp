// Tests of steepestPath(): steepest ascent and descent from a first-order fit.
// The responses come from a known linear surface sampled on a full 2^2 factorial with centre runs, fitted by OLS.
// Plain executable: returns 0 when every check passes.
#include <cmath>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

#include "DesignAnalysis.h"
#include "DesignStrategy.h"

using namespace std;
using namespace AnalysisGenerator;

static int failures = 0;
#define CHECK(cond)                                                                 \
	do {                                                                            \
		if (!(cond)) {                                                              \
			++failures;                                                             \
			cerr << __FILE__ << ":" << __LINE__ << ": CHECK failed: " #cond << endl; \
		}                                                                           \
	} while (0)

static bool near(double a, double b, double tol = 1e-9)
{
	return std::fabs(a - b) <= tol * (1.0 + std::fabs(b));
}

// Full 2^k factorial with 3 centre runs, fitted with the first-order model.
static OlsFit fitLinear(std::size_t k, const function<double(const vector<double>&)>& surface)
{
	FractionalFactorial ff(k, {});
	DesignSpec spec;
	spec.bounds.assign(k, { -1.0, 1.0 });
	spec.centrePoints = 3;
	const DesignMatrix design = ff.generate(spec);
	vector<double> y;
	for (const auto& x : design.coded)
		y.push_back(surface(x));
	return fitOls(modelMatrix(design.coded, ModelTerms::Linear), y);
}

// Linear surface y = 3 + 2 x1 - 0.5 x2: main effects (2, -0.5), so the steepest ascent direction is (1, -0.25).
static double linear(const vector<double>& x)
{
	return 3.0 + 2.0 * x[0] - 0.5 * x[1];
}

static void testAscentDirectionAndPoints()
{
	const OlsFit fit = fitLinear(2, linear);
	const AscentPath path = steepestPath(fit, 2, 0.5, 4, PathSense::Ascent);

	CHECK(near(path.direction[0], 1.0));
	CHECK(near(path.direction[1], -0.25));
	CHECK(path.points.size() == 5);
	CHECK(path.predicted.size() == 5);
	CHECK(path.insideRegion.size() == 5);

	// Point s is s * step * direction; the predicted response is the fitted surface evaluated at that point.
	for (std::size_t s = 0; s <= 4; ++s)
	{
		const double t = 0.5 * static_cast<double>(s);
		CHECK(near(path.points[s][0], t));
		CHECK(near(path.points[s][1], -0.25 * t));
		CHECK(near(path.predicted[s], linear(path.points[s])));
	}
	CHECK(near(path.points[0][0], 0.0) && near(path.points[0][1], 0.0));  // centre of the design
	CHECK(near(path.predicted[0], 3.0));
	for (std::size_t s = 1; s <= 4; ++s)
		CHECK(path.predicted[s] > path.predicted[s - 1]);                    // ascent: strictly increasing
}

static void testInsideRegionFlags()
{
	// Step 0.5 on factor 1 (largest effect): x1 = 0, 0.5, 1, 1.5, 2 and x2 stays within [-1, 1] throughout.
	const AscentPath path = steepestPath(fitLinear(2, linear), 2, 0.5, 4);
	CHECK(path.insideRegion[0]);
	CHECK(path.insideRegion[1]);
	CHECK(path.insideRegion[2]);   // x1 = 1 is on the boundary, still inside
	CHECK(!path.insideRegion[3]);  // x1 = 1.5 leaves the cube
	CHECK(!path.insideRegion[4]);
}

static void testDescent()
{
	const OlsFit fit = fitLinear(2, linear);
	const AscentPath up = steepestPath(fit, 2, 0.5, 3, PathSense::Ascent);
	const AscentPath down = steepestPath(fit, 2, 0.5, 3, PathSense::Descent);

	// Descent follows the opposite direction, so its points are the negatives of the ascent ones.
	for (std::size_t j = 0; j < 2; ++j)
		CHECK(near(down.direction[j], -up.direction[j]));
	for (std::size_t s = 0; s <= 3; ++s)
	{
		CHECK(near(down.points[s][0], -up.points[s][0]));
		CHECK(near(down.points[s][1], -up.points[s][1]));
	}
	for (std::size_t s = 1; s <= 3; ++s)
		CHECK(down.predicted[s] < down.predicted[s - 1]);                    // descent: strictly decreasing
}

static void testSingleActiveFactor()
{
	// y = 1 - 3 x2: only factor 2 has an effect, so the path moves along x2 alone.
	const AscentPath path = steepestPath(
	    fitLinear(2, [](const vector<double>& x) { return 1.0 - 3.0 * x[1]; }), 2, 0.25, 2, PathSense::Descent);
	CHECK(near(path.direction[0], 0.0));
	CHECK(near(path.direction[1], 1.0));  // descent: -(-3) / |-3| = +1, so x2 increases to lower y
	CHECK(near(path.points[2][1], 0.5));
	CHECK(near(path.points[2][0], 0.0));
}

static void testInputErrors()
{
	const OlsFit fit = fitLinear(2, linear);

	auto threw = [](const function<void()>& fn, const string& fragment) {
		try
		{
			fn();
		}
		catch (const invalid_argument& e)
		{
			return string(e.what()).find(fragment) != string::npos;
		}
		return false;
	};

	CHECK(threw([&] { steepestPath(fit, 0, 0.5, 2); }, "at least one factor"));
	CHECK(threw([&] { steepestPath(fit, 2, 0.0, 2); }, "step must be positive"));
	CHECK(threw([&] { steepestPath(fit, 2, -0.5, 2); }, "step must be positive"));
	CHECK(threw([&] { steepestPath(fit, 2, 0.5, 0); }, "at least one step"));

	// A fit with interaction terms has more coefficients than a first-order model: rejected.
	CHECK(threw([&] {
		OlsFit wrong = fit;
		wrong.coefficients.push_back(0.0);  // as if an interaction term were present
		steepestPath(wrong, 2, 0.5, 2);
	}, "first-order fit"));

	// Constant response: no main effect, so there is no direction.
	CHECK(threw([&] { steepestPath(fitLinear(2, [](const vector<double>&) { return 7.0; }), 2, 0.5, 2); },
	            "no direction"));
}

int main()
{
	testAscentDirectionAndPoints();
	testInsideRegionFlags();
	testDescent();
	testSingleActiveFactor();
	testInputErrors();

	if (failures == 0)
		cout << "test_steepest_path: all checks passed\n";
	else
		cout << "test_steepest_path: " << failures << " check(s) failed\n";
	return failures == 0 ? 0 : 1;
}
