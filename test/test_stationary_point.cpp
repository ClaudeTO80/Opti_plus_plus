// Tests of stationaryPoint(): stationary point, nature and canonical form of a fitted second-order model.
// Responses come from known quadratic surfaces, sampled on a real design and fitted with fitOls(), so the
// whole path design -> model matrix -> OLS -> stationary point is exercised. Noise free.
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

// Responses of @p surface on the coded design, fitted by OLS with the full second-order model.
static OlsFit fitSurface(const DesignMatrix& design, const function<double(const vector<double>&)>& surface)
{
	vector<double> y;
	for (const auto& x : design.coded)
		y.push_back(surface(x));
	return fitOls(modelMatrix(design.coded, ModelTerms::Quadratic), y);
}

// Face-centred CCD with 3 centre runs: 2^k + 2k + 3 runs, enough for the k-factor quadratic model.
static DesignMatrix ccd(std::size_t k)
{
	CentralCompositeFaced ccf;
	DesignSpec spec;
	spec.bounds.assign(k, { -1.0, 1.0 });
	spec.centrePoints = 3;
	return ccf.generate(spec);
}

// Analytic surface of the probe: y = 10 + 2x1 - x2 + 0.5x1^2 + x2^2 + 0.8x1x2.
static double probe(const vector<double>& x)
{
	return 10 + 2 * x[0] - x[1] + 0.5 * x[0] * x[0] + x[1] * x[1] + 0.8 * x[0] * x[1];
}

static void testMinimumOutsideRegion()
{
	// grad = 0: 2 + x1 + 0.8 x2 = 0 and -1 + 2 x2 + 0.8 x1 = 0, so x2 = 2.6/1.36 and x1 = -2 - 0.8 x2.
	const double x2 = 2.6 / 1.36;
	const double x1 = -2.0 - 0.8 * x2;

	const OlsFit fit = fitSurface(ccd(2), probe);
	const StationaryPoint sp = stationaryPoint(fit, 2);

	CHECK(sp.exists);
	CHECK(near(sp.x[0], x1));
	CHECK(near(sp.x[1], x2));
	CHECK(near(sp.predicted, probe({ x1, x2 })));
	CHECK(sp.nature == StationaryNature::Minimum);  // both eigenvalues of [[0.5, 0.4], [0.4, 1]] are positive
	CHECK(!sp.insideRegion);                         // x1 = -3.53 lies outside the cube [-1, 1]^2

	// Eigenvalues of [[0.5, 0.4], [0.4, 1]]: (1.5 -+ sqrt(0.89)) / 2, sorted increasing.
	CHECK(sp.eigenvalues.size() == 2);
	CHECK(near(sp.eigenvalues[0], (1.5 - std::sqrt(0.89)) / 2.0));
	CHECK(near(sp.eigenvalues[1], (1.5 + std::sqrt(0.89)) / 2.0));
}

static void testCanonicalForm()
{
	// Canonical form: y(x) = y_s + sum_i lambda_i w_i^2, with w_i = axis_i . (x - x_s).
	const OlsFit fit = fitSurface(ccd(2), probe);
	const StationaryPoint sp = stationaryPoint(fit, 2);
	CHECK(sp.exists);

	// Axes are orthonormal.
	for (std::size_t i = 0; i < sp.axes.size(); ++i)
		for (std::size_t j = 0; j < sp.axes.size(); ++j)
		{
			double dot = 0.0;
			for (std::size_t r = 0; r < sp.axes[i].size(); ++r)
				dot += sp.axes[i][r] * sp.axes[j][r];
			CHECK(near(dot, i == j ? 1.0 : 0.0, 1e-12));
		}

	const vector<vector<double>> points = { { 0.3, -0.7 }, { -2.0, 1.5 }, { 0.0, 0.0 }, { 4.0, -3.0 } };
	for (const auto& x : points)
	{
		double w2 = 0.0;
		for (std::size_t i = 0; i < 2; ++i)
		{
			double w = 0.0;
			for (std::size_t r = 0; r < 2; ++r)
				w += sp.axes[i][r] * (x[r] - sp.x[r]);
			w2 += sp.eigenvalues[i] * w * w;
		}
		CHECK(near(probe(x), sp.predicted + w2, 1e-9));
	}
}

static void testMaximumInside()
{
	// y = 5 - (x1 - 0.2)^2 - (x2 + 0.4)^2: maximum at (0.2, -0.4), inside the design region.
	const auto surface = [](const vector<double>& x) {
		return 5.0 - (x[0] - 0.2) * (x[0] - 0.2) - (x[1] + 0.4) * (x[1] + 0.4);
	};
	const StationaryPoint sp = stationaryPoint(fitSurface(ccd(2), surface), 2);

	CHECK(sp.exists);
	CHECK(sp.nature == StationaryNature::Maximum);
	CHECK(near(sp.x[0], 0.2));
	CHECK(near(sp.x[1], -0.4));
	CHECK(near(sp.predicted, 5.0));
	CHECK(sp.insideRegion);
	CHECK(near(sp.eigenvalues[0], -1.0));
	CHECK(near(sp.eigenvalues[1], -1.0));
}

static void testSaddle()
{
	// y = x1^2 - x2^2 + 0.3: saddle at the origin, eigenvalues -1 and +1.
	const StationaryPoint sp = stationaryPoint(
	    fitSurface(ccd(2), [](const vector<double>& x) { return x[0] * x[0] - x[1] * x[1] + 0.3; }), 2);

	CHECK(sp.exists);
	CHECK(sp.nature == StationaryNature::Saddle);
	CHECK(near(sp.x[0], 0.0, 1e-9) && near(sp.x[1], 0.0, 1e-9));
	CHECK(near(sp.predicted, 0.3));
	CHECK(near(sp.eigenvalues[0], -1.0));
	CHECK(near(sp.eigenvalues[1], 1.0));
}

static void testMinimumThreeFactors()
{
	// y = 1 + (x1 - 0.5)^2 + 2 x2^2 + 3 (x3 + 0.25)^2 on a Box-Behnken design: minimum at (0.5, 0, -0.25).
	BoxBehnken bb;
	DesignSpec spec;
	spec.bounds.assign(3, { -1.0, 1.0 });
	spec.centrePoints = 3;
	const auto surface = [](const vector<double>& x) {
		return 1.0 + (x[0] - 0.5) * (x[0] - 0.5) + 2.0 * x[1] * x[1] + 3.0 * (x[2] + 0.25) * (x[2] + 0.25);
	};
	const StationaryPoint sp = stationaryPoint(fitSurface(bb.generate(spec), surface), 3);

	CHECK(sp.exists);
	CHECK(sp.nature == StationaryNature::Minimum);
	CHECK(near(sp.x[0], 0.5));
	CHECK(near(sp.x[1], 0.0, 1e-9));
	CHECK(near(sp.x[2], -0.25));
	CHECK(near(sp.predicted, 1.0));
	CHECK(sp.insideRegion);
	CHECK(sp.eigenvalues.size() == 3);
	CHECK(near(sp.eigenvalues[0], 1.0));
	CHECK(near(sp.eigenvalues[1], 2.0));
	CHECK(near(sp.eigenvalues[2], 3.0));
}

static void testSingularHasNoStationaryPoint()
{
	// y = x1^2 + x2: the quadratic matrix diag(1, 0) is singular, so there is no unique stationary point.
	const StationaryPoint sp = stationaryPoint(
	    fitSurface(ccd(2), [](const vector<double>& x) { return x[0] * x[0] + x[1]; }), 2);

	CHECK(!sp.exists);
	CHECK(sp.nature == StationaryNature::Undefined);
	CHECK(sp.x.empty());
	CHECK(sp.eigenvalues.size() == 2);
	CHECK(near(sp.eigenvalues[0], 0.0, 1e-9));
	CHECK(near(sp.eigenvalues[1], 1.0, 1e-9));
}

static void testInputErrors()
{
	const OlsFit fit = fitSurface(ccd(2), probe);

	bool threwZero = false;
	try { stationaryPoint(fit, 0); } catch (const invalid_argument&) { threwZero = true; }
	CHECK(threwZero);

	// Two factors need 6 quadratic coefficients; a 3-factor request must be rejected.
	bool threwMismatch = false;
	try { stationaryPoint(fit, 3); } catch (const invalid_argument& e) {
		threwMismatch = string(e.what()).find("coefficients") != string::npos;
	}
	CHECK(threwMismatch);

	// A linear fit has no quadratic terms: the coefficient count is wrong for Quadratic and must throw.
	OlsFit linear = fitOls(modelMatrix(ccd(2).coded, ModelTerms::Linear),
	                       vector<double>(ccd(2).coded.size(), 1.0));
	bool threwLinear = false;
	try { stationaryPoint(linear, 2); } catch (const invalid_argument&) { threwLinear = true; }
	CHECK(threwLinear);
}

int main()
{
	testMinimumOutsideRegion();
	testCanonicalForm();
	testMaximumInside();
	testSaddle();
	testMinimumThreeFactors();
	testSingularHasNoStationaryPoint();
	testInputErrors();

	if (failures == 0)
		cout << "test_stationary_point: all checks passed\n";
	else
		cout << "test_stationary_point: " << failures << " check(s) failed\n";
	return failures == 0 ? 0 : 1;
}
