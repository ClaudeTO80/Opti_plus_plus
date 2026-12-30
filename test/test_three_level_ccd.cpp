/**
 * @file test_three_level_ccd.cpp
 * @brief Tests of ThreeLevelFractionalFactorial (3^(k-p)) and CentralComposite (rotatable and orthogonal CCD).
 * @details The 3^(4-2) array is the Taguchi L9: each column balanced, each pair of columns showing all nine level pairs
 *          once. The orthogonal CCD is checked through the Khuri-Cornell property of its centred quadratic columns,
 *          with a negative control (alpha = 1.2 does not give it). Plain executable: returns 0 when every check passes.
 */
#include <algorithm>
#include <cmath>
#include <functional>
#include <iostream>
#include <map>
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

static bool near(double a, double b, double tol)
{
	return std::fabs(a - b) <= tol;
}

// True when @p fn throws std::invalid_argument whose message contains @p fragment.
static bool throwsWith(const function<void()>& fn, const string& fragment)
{
	try
	{
		fn();
	}
	catch (const invalid_argument& e)
	{
		return string(e.what()).find(fragment) != string::npos;
	}
	catch (...)
	{
	}
	return false;
}

static DesignSpec spec(std::size_t k, std::size_t centre = 0)
{
	DesignSpec s;
	s.bounds.assign(k, { -1.0, 1.0 });
	s.centrePoints = centre;
	return s;
}

static void testL9IsOrthogonalArray()
{
	ThreeLevelFractionalFactorial l9(2, { "C=A+B", "D=A-B" });
	CHECK(l9.numFactors() == 4);
	const DesignMatrix d = l9.generate(spec(4));
	CHECK(d.runs() == 9);
	CHECK(d.resolution == 0);  // not computed for three-level designs

	// Every entry is -1, 0 or +1.
	for (const auto& row : d.coded)
		for (double v : row)
			CHECK(v == -1.0 || v == 0.0 || v == 1.0);

	// Each column takes each level 3 times.
	for (std::size_t j = 0; j < 4; ++j)
	{
		map<double, int> count;
		for (const auto& row : d.coded)
			++count[row[j]];
		CHECK(count.size() == 3);
		for (const auto& [level, c] : count)
			CHECK(c == 3);
	}

	// Each pair of columns shows all nine level pairs exactly once (strength-2 orthogonal array).
	for (std::size_t i = 0; i < 4; ++i)
		for (std::size_t j = i + 1; j < 4; ++j)
		{
			map<pair<double, double>, int> pairs;
			for (const auto& row : d.coded)
				++pairs[{ row[i], row[j] }];
			CHECK(pairs.size() == 9);
			for (const auto& [p, c] : pairs)
				CHECK(c == 1);
		}
}

static void testRowsAndCentre()
{
	ThreeLevelFractionalFactorial l9(2, { "C=A+B", "D=A-B" });
	const DesignMatrix d = l9.generate(spec(4, 2));
	CHECK(d.runs() == 11);

	// Run 2 has A at level 2 (coded +1) and B at level 0 (coded -1): C = 2 + 0 = 2 (coded +1), D = 2 - 0 = 2 (+1).
	CHECK(d.coded[2][0] == 1.0 && d.coded[2][1] == -1.0 && d.coded[2][2] == 1.0 && d.coded[2][3] == 1.0);
	// Run 1 has A at level 1 (coded 0), B at level 0 (coded -1): C = 1 (coded 0), D = 1 (coded 0).
	CHECK(d.coded[1][0] == 0.0 && d.coded[1][1] == -1.0 && d.coded[1][2] == 0.0 && d.coded[1][3] == 0.0);
	// The two centre runs come last, all at zero.
	for (std::size_t r = 9; r < 11; ++r)
		for (double v : d.coded[r])
			CHECK(v == 0.0);
}

static void testGeneratorErrors()
{
	CHECK(throwsWith([] { ThreeLevelFractionalFactorial bad(2, { "D=A+B" }); }, "next free letter"));
	CHECK(throwsWith([] { ThreeLevelFractionalFactorial bad(2, { "C=A+E" }); }, "not a base factor"));
	CHECK(throwsWith([] { ThreeLevelFractionalFactorial bad(2, { "C=A++B" }); }, "two signs"));
	CHECK(throwsWith([] { ThreeLevelFractionalFactorial bad(2, { "C=A+" }); }, "sign without a letter"));
	CHECK(throwsWith([] { ThreeLevelFractionalFactorial bad(2, { "C=AA" }); }, "used twice"));
	CHECK(throwsWith([] { ThreeLevelFractionalFactorial bad(2, { "C=" }); }, "expected"));
	CHECK(throwsWith([] { ThreeLevelFractionalFactorial bad(0, {}); }, "between 1 and 10"));
}

static void testIncompatibility()
{
	ThreeLevelFractionalFactorial l9(2, { "C=A+B", "D=A-B" });

	// The array has corner runs, for example A = +1, B = -1, C = +1, D = +1, so it is excluded when corners are not allowed.
	CHECK(l9.incompatibility(spec(4)).empty());
	DesignSpec noCorners = spec(4);
	noCorners.extremeCornersAllowed = false;
	CHECK(l9.incompatibility(noCorners).find("bound") != string::npos);

	DesignSpec tight = spec(4);
	tight.maxRuns = 8;
	CHECK(l9.incompatibility(tight).find("budget") != string::npos);

	CHECK(l9.incompatibility(spec(3)).find("factors") != string::npos);
}

static void testRotatableAndOrthogonalAlpha()
{
	CHECK(near(CentralComposite::rotatableAlpha(16), 2.0, 1e-12));     // (2^4)^(1/4), k = 4 full factorial
	CHECK(near(CentralComposite::rotatableAlpha(8), std::pow(8.0, 0.25), 1e-12));
	// Khuri-Cornell with 16 cube runs and 25 total runs (the thesis case study): alpha = sqrt(2).
	CHECK(near(CentralComposite::orthogonalAlpha(16, 25), std::sqrt(2.0), 1e-12));
	// Check the defining equation (F + 2 alpha^2)^2 = F N for another pair.
	const double a = CentralComposite::orthogonalAlpha(8, 20);
	CHECK(near((8.0 + 2.0 * a * a) * (8.0 + 2.0 * a * a), 8.0 * 20.0, 1e-9));

	bool threwOrth = false;
	try { CentralComposite::orthogonalAlpha(16, 16); } catch (const invalid_argument&) { threwOrth = true; }
	CHECK(threwOrth);

	bool threwAlpha = false;
	try { CentralComposite bad(0.5); } catch (const invalid_argument&) { threwAlpha = true; }
	CHECK(threwAlpha);
}

static void testAlphaOneIsFaceCentred()
{
	// With alpha = 1 the CCD must coincide with the face-centred design, row by row.
	CentralComposite ccd(1.0);
	CentralCompositeFaced ccf;
	const DesignSpec s = spec(3, 2);
	const DesignMatrix a = ccd.generate(s);
	const DesignMatrix b = ccf.generate(s);
	CHECK(a.coded == b.coded);
}

static void testCcdPointsAndBounds()
{
	const double alpha = std::sqrt(2.0);
	CentralComposite ccd(alpha);
	const DesignMatrix d = ccd.generate(spec(4, 1));
	CHECK(d.runs() == 16 + 8 + 1);

	// Cube at +-1/alpha: no entry is +-1 in the cube rows, and every entry lies in the bounds.
	for (std::size_t r = 0; r < 16; ++r)
		for (double v : d.coded[r])
			CHECK(near(std::fabs(v), 1.0 / alpha, 1e-12));
	// Axial rows at +-1 on one factor, zero elsewhere.
	for (std::size_t r = 16; r < 24; ++r)
	{
		int nonzero = 0;
		for (double v : d.coded[r])
			if (v != 0.0)
			{
				++nonzero;
				CHECK(near(std::fabs(v), 1.0, 1e-12));
			}
		CHECK(nonzero == 1);
	}
	for (const auto& row : d.coded)
		for (double v : row)
			CHECK(std::fabs(v) <= 1.0 + 1e-12);

	// Corners are not at the bounds when alpha > 1, so they are allowed when extremeCornersAllowed is false.
	DesignSpec noCorners = spec(4, 1);
	noCorners.extremeCornersAllowed = false;
	CHECK(ccd.incompatibility(noCorners).empty());
	CentralComposite faced(1.0);
	CHECK(faced.incompatibility(noCorners).find("corners") != string::npos);
}

// Centred quadratic columns (x_j^2 - mean) of the coded design, one per factor.
static vector<vector<double>> centredSquares(const vector<vector<double>>& coded)
{
	const std::size_t k = coded[0].size();
	vector<vector<double>> cols(k, vector<double>(coded.size()));
	for (std::size_t j = 0; j < k; ++j)
	{
		double mean = 0.0;
		for (const auto& row : coded)
			mean += row[j] * row[j];
		mean /= static_cast<double>(coded.size());
		for (std::size_t r = 0; r < coded.size(); ++r)
			cols[j][r] = coded[r][j] * coded[r][j] - mean;
	}
	return cols;
}

// Largest absolute inner product between the centred quadratic columns and the first-order and interaction columns,
// and between the centred quadratic columns themselves.
static double orthogonalityDefect(const vector<vector<double>>& coded)
{
	const std::size_t k = coded[0].size();
	const auto sq = centredSquares(coded);
	double worst = 0.0;
	auto dot = [](const vector<double>& a, const vector<double>& b) {
		double s = 0.0;
		for (std::size_t r = 0; r < a.size(); ++r)
			s += a[r] * b[r];
		return s;
	};
	for (std::size_t i = 0; i < k; ++i)
	{
		for (std::size_t j = i + 1; j < k; ++j)
			worst = std::max(worst, std::fabs(dot(sq[i], sq[j])));
		for (std::size_t j = 0; j < k; ++j)
		{
			vector<double> lin(coded.size());
			for (std::size_t r = 0; r < coded.size(); ++r)
				lin[r] = coded[r][j];
			worst = std::max(worst, std::fabs(dot(sq[i], lin)));
		}
		for (std::size_t j = 0; j < k; ++j)
			for (std::size_t l = j + 1; l < k; ++l)
			{
				vector<double> inter(coded.size());
				for (std::size_t r = 0; r < coded.size(); ++r)
					inter[r] = coded[r][j] * coded[r][l];
				worst = std::max(worst, std::fabs(dot(sq[i], inter)));
			}
	}
	return worst;
}

static void testKhuriCornellOrthogonality()
{
	// Thesis case: 4 factors, 16 cube runs, 1 centre run, alpha = sqrt(2): the design is orthogonal.
	const DesignMatrix orth = CentralComposite(std::sqrt(2.0)).generate(spec(4, 1));
	CHECK(orthogonalityDefect(orth.coded) < 1e-9);

	// Negative control: alpha = 1.2 with the same runs does not have the property.
	const DesignMatrix other = CentralComposite(1.2).generate(spec(4, 1));
	CHECK(orthogonalityDefect(other.coded) > 1e-3);
}

int main()
{
	testL9IsOrthogonalArray();
	testRowsAndCentre();
	testGeneratorErrors();
	testIncompatibility();
	testRotatableAndOrthogonalAlpha();
	testAlphaOneIsFaceCentred();
	testCcdPointsAndBounds();
	testKhuriCornellOrthogonality();

	if (failures == 0)
		cout << "test_three_level_ccd: all checks passed\n";
	else
		cout << "test_three_level_ccd: " << failures << " check(s) failed\n";
	return failures == 0 ? 0 : 1;
}
