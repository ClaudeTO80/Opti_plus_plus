/**
 * @file test_bradley_lecithin.cpp
 * @brief Regression test of the second-order analysis against a published case study.
 * @details Data: Table 5.1 of N. Bradley, "The Response Surface Methodology", MSc thesis, Indiana University
 *          South Bend, 2007 (chapter 5, deoiled rapeseed lecithin, 25-run central composite design, 4 factors).
 *          Reference values: the Minitab output of Figure 5.2 of the thesis (coefficients, standard errors,
 *          p-values, ANOVA, R^2, S).
 *
 *          Two corrections to the printed table, both needed to reproduce the printed Minitab output:
 *          - run 16 (-1, 1, -1, -1): the table prints 14.0; the analysis matches 14.4 (the other runs unchanged);
 *          - axial level: the table prints 1.414; the analysis matches sqrt(2) = 1.41421356 (the value of the
 *            Khuri-Cornell orthogonal design that the thesis uses, rounded to 1.414 in print).
 *          With the printed values, the coefficients differ from the thesis by up to 0.025, which is far above the
 *          4-decimal precision of the Minitab output. With both corrections the largest difference is 5e-5.
 *          These corrections are inferred from the thesis's own output; they have not been checked against the
 *          original data.
 *
 *          The thesis stationary point (section 5.3) is not used as a reference: it does not satisfy the stationarity
 *          equations of the thesis's own B and b. The reference here is recomputed from those same B and b.
 *          Plain executable: returns 0 when every check passes.
 */
#include <cmath>
#include <iostream>
#include <string>
#include <vector>

#include "DesignAnalysis.h"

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

namespace
{
	// Coded design (A, B, C, D) and yield, rows 1 to 25 of Table 5.1, with the two corrections described above.
	struct Run
	{
		double a, b, c, d, yield;
	};

	const double alpha = std::sqrt(2.0);

	const vector<Run> runs = {
	    { 1, 1, 1, 1, 27.6 },        { -1, -1, 1, 1, 16.6 },   { 1, -1, -1, 1, 15.4 },   { -1, 1, -1, 1, 17.4 },
	    { 1, -1, 1, -1, 17.0 },      { -1, 1, 1, -1, 19.0 },   { 1, 1, -1, -1, 17.4 },   { -1, -1, -1, -1, 12.6 },
	    { 1, -1, 1, 1, 18.6 },       { -1, 1, 1, 1, 22.4 },    { 1, 1, -1, 1, 21.4 },    { -1, -1, -1, 1, 14.0 },
	    { 1, 1, 1, -1, 24.0 },       { -1, -1, 1, -1, 15.6 },  { 1, -1, -1, -1, 13.0 },  { -1, 1, -1, -1, 14.4 },  // run 16 corrected
	    { 0, 0, 0, 0, 22.6 },
	    { alpha, 0, 0, 0, 23.4 },    { -alpha, 0, 0, 0, 20.6 }, { 0, alpha, 0, 0, 22.6 },  { 0, -alpha, 0, 0, 13.4 },
	    { 0, 0, alpha, 0, 20.6 },    { 0, 0, -alpha, 0, 15.6 }, { 0, 0, 0, alpha, 21.0 },  { 0, 0, 0, -alpha, 17.6 },
	};

	// Minitab output, Figure 5.2, in the column order of modelRow(ModelTerms::Quadratic):
	// intercept, A, B, C, D, AB, AC, AD, BC, BD, CD, A^2, B^2, C^2, D^2.
	const vector<double> paperCoef = { 21.4480, 1.3180, 2.6905, 2.1136, 1.2604, 0.7500, 0.3000, 0.1750,
	                                   0.6000,  0.4750, -0.0750, 0.4200, -1.5800, -1.5300, -0.9300 };
	const vector<double> paperSe = { 0.4313, 0.1607, 0.1607, 0.1607, 0.1607, 0.1797, 0.1797, 0.1797,
	                                 0.1797, 0.1797, 0.1797, 0.2541, 0.2541, 0.2541, 0.2541 };
	// p-values as printed (3 decimals), for the 14 terms after the intercept, in the same column order.
	const vector<double> paperP = { 0.000, 0.000, 0.000, 0.000, 0.002, 0.126, 0.353,
	                                0.008, 0.025, 0.685, 0.129, 0.000, 0.000, 0.004 };
}

int main()
{
	vector<vector<double>> coded;
	vector<double> y;
	for (const Run& r : runs)
	{
		coded.push_back({ r.a, r.b, r.c, r.d });
		y.push_back(r.yield);
	}
	CHECK(coded.size() == 25);

	const OlsFit fit = fitOls(modelMatrix(coded, ModelTerms::Quadratic), y);
	const auto terms = termEstimates(coded, fit, ModelTerms::Quadratic);
	CHECK(fit.coefficients.size() == paperCoef.size());

	// Coefficients and standard errors, printed to 4 decimals by Minitab.
	for (std::size_t i = 0; i < paperCoef.size(); ++i)
	{
		CHECK(near(fit.coefficients[i], paperCoef[i], 1e-4));
		CHECK(near(fit.standardErrors[i], paperSe[i], 1e-4));
	}

	// p-values of the 14 terms after the intercept: printed to 3 decimals, the tolerance covers the rounding.
	for (std::size_t i = 1; i < paperCoef.size(); ++i)
	{
		const double p = terms[i].pValue;
		CHECK(near(p, paperP[i - 1], 6e-4));
	}

	// Fit statistics: S = 0.7188, R-Sq = 98.6%, R-Sq(adj) = 96.7%.
	CHECK(near(std::sqrt(fit.sigma2), 0.7188, 5e-5));
	CHECK(near(fit.r2, 0.986, 5e-4));
	CHECK(near(fit.adjustedR2, 0.967, 5e-4));
	CHECK(fit.dfResidual == 10);

	// ANOVA: Regression 14 df, SS 368.056, F 50.88; Residual 10 df, SS 5.167; Total 24 df, SS 373.222.
	const auto table = anova(coded, y, ModelTerms::Quadratic);
	bool haveModel = false;
	bool haveResidual = false;
	bool haveTotal = false;
	for (const AnovaRow& row : table)
	{
		if (row.source == "Model")
		{
			haveModel = true;
			CHECK(row.df == 14);
			CHECK(near(row.ss, 368.056, 1e-3));
			CHECK(near(row.fStatistic, 50.88, 5e-3));
		}
		else if (row.source == "Residual")
		{
			haveResidual = true;
			CHECK(row.df == 10);
			CHECK(near(row.ss, 5.167, 1e-3));
		}
		else if (row.source == "Total")
		{
			haveTotal = true;
			CHECK(row.df == 24);
			CHECK(near(row.ss, 373.222, 1e-3));
		}
	}
	CHECK(haveModel && haveResidual && haveTotal);

	// One centre point only: the thesis states that Minitab cannot compute the lack of fit. Same here.
	CHECK(!lackOfFit(coded, y, ModelTerms::Quadratic).computable);

	// Stationary point, recomputed from the thesis's own B (quadratic terms on the diagonal, half the mixed terms
	// off it) and b (first-order coefficients). Solving B x = -b/2 gives the reference below.
	const StationaryPoint sp = stationaryPoint(fit, 4);
	CHECK(sp.exists);
	const vector<double> referenceX = { -2.3181, 0.4894, 0.5456, 0.5625 };
	for (std::size_t r = 0; r < 4; ++r)
		CHECK(near(sp.x[r], referenceX[r], 1e-3));
	CHECK(near(sp.predicted, 21.5099, 1e-3));
	CHECK(!sp.insideRegion);  // x1 = -2.32 is outside the axial range [-1.414, 1.414]
	// Eigenvalues -1.9118, -1.3481, -0.8795, +0.5194: mixed signs, so a saddle, not a maximum.
	CHECK(sp.nature == StationaryNature::Saddle);
	CHECK(sp.eigenvalues.size() == 4);
	CHECK(near(sp.eigenvalues[0], -1.9118, 1e-3));
	CHECK(near(sp.eigenvalues[3], 0.5194, 1e-3));

	if (failures == 0)
		cout << "test_bradley_lecithin: all checks passed\n";
	else
		cout << "test_bradley_lecithin: " << failures << " check(s) failed\n";
	return failures == 0 ? 0 : 1;
}
