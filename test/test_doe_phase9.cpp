// Tests of the phase 9 DOE extensions: Plackett-Burman, definitive screening, maximin Latin hypercube, Sobol sequence,
// D- and I-optimal designs, and the regression analysis (OLS, coefficient errors, lack of fit).
// Plain executable: returns 0 when every check passes.
#include <algorithm>
#include <cmath>
#include <functional>
#include <iostream>
#include <limits>
#include <map>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>
#include "DesignAnalysis.h"
#include "DesignStrategy.h"
#include "OptimalDesign.h"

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

using Matrix = vector<vector<double>>;

// Returns true when @p fn throws std::invalid_argument whose message contains @p fragment.
static bool throwsInvalid(const function<void()>& fn, const string& fragment)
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

// Returns true when @p fn throws any std::exception whose message contains @p fragment.
static bool throwsAny(const function<void()>& fn, const string& fragment)
{
	try
	{
		fn();
	}
	catch (const exception& e)
	{
		return string(e.what()).find(fragment) != string::npos;
	}
	catch (...)
	{
	}
	return false;
}

// Specification with @p k continuous factors on [-1, 1].
static DesignSpec specFor(size_t k)
{
	DesignSpec s;
	s.bounds.assign(k, { -1.0, 1.0 });
	return s;
}

// Gram matrix X'X of a coded design.
static Matrix gram(const Matrix& X)
{
	const size_t p = X[0].size();
	Matrix G(p, vector<double>(p, 0.0));
	for (const auto& row : X)
		for (size_t i = 0; i < p; ++i)
			for (size_t j = 0; j < p; ++j)
				G[i][j] += row[i] * row[j];
	return G;
}

// Strata index of a coded value in a Latin hypercube with @p n runs.
static size_t stratum(double x, size_t n)
{
	size_t s = static_cast<size_t>(std::floor((x + 1.0) * 0.5 * static_cast<double>(n)));
	return s >= n ? n - 1 : s;
}

// ---------------------------------------------------------------- Plackett-Burman

static void testPlackettBurman()
{
	CHECK(PlackettBurman::runsFor(3) == 8);
	CHECK(PlackettBurman::runsFor(7) == 8);
	CHECK(PlackettBurman::runsFor(8) == 12);
	CHECK(PlackettBurman::runsFor(11) == 12);
	CHECK(PlackettBurman::runsFor(19) == 20);
	CHECK(PlackettBurman::runsFor(23) == 24);
	CHECK(PlackettBurman::runsFor(24) == 0);

	// Balance and orthogonality: every column sums to zero, entries are +-1, and X'X is N times the identity.
	for (size_t k : { 3, 7, 11, 19, 23 })
	{
		PlackettBurman pb;
		const size_t N = PlackettBurman::runsFor(k);
		const DesignMatrix d = pb.generate(specFor(k));
		CHECK(d.runs() == N);
		CHECK(d.resolution == 3);
		for (const auto& row : d.coded)
			for (double v : row)
				CHECK(v == 1.0 || v == -1.0);
		const Matrix G = gram(d.coded);
		for (size_t i = 0; i < k; ++i)
		{
			CHECK(std::fabs(G[i][i] - static_cast<double>(N)) < 1e-12);
			for (size_t j = i + 1; j < k; ++j)
				CHECK(std::fabs(G[i][j]) < 1e-12);
		}
		if (k == 11)
			cout << "  PB k=11: " << N << " runs, orthogonal columns checked\n";
	}

	// Centre points are appended after the design.
	{
		DesignSpec s = specFor(7);
		s.centrePoints = 2;
		const DesignMatrix d = PlackettBurman().generate(s);
		CHECK(d.runs() == 10);
		CHECK(d.coded[8][0] == 0.0 && d.coded[9][6] == 0.0);
	}

	// Incompatibilities name the rule they violate.
	CHECK(throwsInvalid([] { PlackettBurman().generate(specFor(24)); }, "no tabulated Plackett-Burman"));
	{
		DesignSpec s = specFor(5);
		s.extremeCornersAllowed = false;
		CHECK(throwsInvalid([&] { PlackettBurman().generate(s); }, "bound"));
	}
	{
		DesignSpec s = specFor(11);
		s.maxRuns = 10;
		CHECK(throwsInvalid([&] { PlackettBurman().generate(s); }, "budget"));
	}
	{
		DesignSpec s = specFor(3);
		s.levels = { { -1.0, 1.0 }, {}, {} };
		CHECK(throwsInvalid([&] { PlackettBurman().generate(s); }, "optimal designs"));
	}
}

// ---------------------------------------------------------------- definitive screening

static void testDefinitiveScreening()
{
	CHECK(DefinitiveScreening::supports(6));   // q = 5
	CHECK(DefinitiveScreening::supports(14));  // q = 13
	CHECK(!DefinitiveScreening::supports(8));  // q = 7 = 3 (mod 4): Paley I does not apply
	CHECK(!DefinitiveScreening::supports(10)); // q = 9 is not prime
	CHECK(!DefinitiveScreening::supports(2));

	for (size_t k : { 6, 14 })
	{
		const DesignMatrix d = DefinitiveScreening().generate(specFor(k));
		CHECK(d.runs() == 2 * k + 1);

		// First k rows: conference matrix C, zero diagonal, +-1 elsewhere, symmetric, C'C = (k-1) I.
		Matrix C(d.coded.begin(), d.coded.begin() + static_cast<long>(k));
		for (size_t i = 0; i < k; ++i)
		{
			CHECK(C[i][i] == 0.0);
			for (size_t j = 0; j < k; ++j)
			{
				if (i != j)
					CHECK(std::fabs(std::fabs(C[i][j]) - 1.0) < 1e-12);
				CHECK(C[i][j] == C[j][i]);
			}
		}
		const Matrix CtC = gram(C);
		for (size_t i = 0; i < k; ++i)
			for (size_t j = 0; j < k; ++j)
				CHECK(std::fabs(CtC[i][j] - (i == j ? static_cast<double>(k - 1) : 0.0)) < 1e-12);

		// Next k rows: the foldover -C. Last row: the centre run.
		for (size_t i = 0; i < k; ++i)
			for (size_t j = 0; j < k; ++j)
				CHECK(std::fabs(d.coded[k + i][j] + C[i][j]) < 1e-12);
		for (double v : d.coded[2 * k])
			CHECK(v == 0.0);

		// Main effects are orthogonal to each other (the foldover doubles C'C, the centre run adds nothing).
		const Matrix G = gram(d.coded);
		for (size_t i = 0; i < k; ++i)
			for (size_t j = i + 1; j < k; ++j)
				CHECK(std::fabs(G[i][j]) < 1e-12);

		// No run sets every factor to a bound: each conference row has exactly one zero.
		for (size_t r = 0; r < k; ++r)
		{
			size_t zeros = 0;
			for (double v : d.coded[r])
				if (v == 0.0)
					++zeros;
			CHECK(zeros == 1);
		}
	}

	// Centre points add to the 2k+1 runs.
	{
		DesignSpec s = specFor(6);
		s.centrePoints = 3;
		CHECK(DefinitiveScreening().generate(s).runs() == 16);
	}

	CHECK(throwsInvalid([] { DefinitiveScreening().generate(specFor(8)); }, "not supported"));
	{
		DesignSpec s = specFor(6);
		s.maxRuns = 12;
		CHECK(throwsInvalid([&] { DefinitiveScreening().generate(s); }, "budget"));
	}
}

// ---------------------------------------------------------------- maximin Latin hypercube

static void testMaximinLatinHypercube()
{
	const size_t n = 10;
	const size_t k = 3;
	const DesignMatrix d = MaximinLatinHypercube(n, 7, 20).generate(specFor(k));
	CHECK(d.runs() == n);
	for (size_t j = 0; j < k; ++j)
	{
		vector<bool> seen(n, false);
		for (size_t i = 0; i < n; ++i)
		{
			const double x = d.coded[i][j];
			CHECK(x >= -1.0 && x <= 1.0);
			const size_t s = stratum(x, n);
			CHECK(!seen[s]);
			seen[s] = true;
		}
	}

	// The first start of a 20-restart run is the single start of a 1-restart run, and local search never lowers
	// the distance, so 20 restarts can only match or beat 1 restart.
	const DesignMatrix one = MaximinLatinHypercube(n, 7, 1).generate(specFor(k));
	const double dOne = MaximinLatinHypercube::minimumDistance(one.coded);
	const double dMany = MaximinLatinHypercube::minimumDistance(d.coded);
	cout << "  maximin LHS n=10 k=3: min distance " << dOne << " (1 restart) -> " << dMany << " (20 restarts)\n";
	CHECK(dMany >= dOne - 1e-12);
	CHECK(dMany > 0.0);

	// Deterministic for a given seed.
	const DesignMatrix again = MaximinLatinHypercube(n, 7, 20).generate(specFor(k));
	CHECK(again.coded == d.coded);

	CHECK(throwsInvalid([] { MaximinLatinHypercube(1); }, "at least 2 runs"));
	CHECK(throwsInvalid([] { MaximinLatinHypercube(4, 1, 0); }, "restarts"));
	{
		DesignSpec s = specFor(k);
		s.maxRuns = 9;
		CHECK(throwsInvalid([&] { MaximinLatinHypercube(n).generate(s); }, "budget"));
	}
}

// ---------------------------------------------------------------- Sobol sequence

static void testSobolSequence()
{
	// Points 1..3 of the 3-dimensional Sobol sequence in [0, 1) are (1/2,1/2,1/2), (3/4,1/4,1/4), (1/4,3/4,3/4).
	// Coded values are 2u - 1, so they are exact in binary.
	const DesignMatrix d = SobolSequence(3).generate(specFor(3));
	CHECK(d.runs() == 3);
	const Matrix expected = { { 0.0, 0.0, 0.0 }, { 0.5, -0.5, -0.5 }, { -0.5, 0.5, 0.5 } };
	CHECK(d.coded == expected);

	// Centre points are appended after the sequence runs.
	DesignSpec withCentre = specFor(3);
	withCentre.centrePoints = 2;
	const DesignMatrix c = SobolSequence(3).generate(withCentre);
	CHECK(c.runs() == 5);
	CHECK(c.coded[3] == vector<double>(3, 0.0) && c.coded[4] == vector<double>(3, 0.0));
	CHECK(vector<vector<double>>(c.coded.begin(), c.coded.begin() + 3) == expected);

	// Deterministic and inside the box: 16 points in 5 dimensions, all distinct.
	const DesignMatrix big = SobolSequence(16).generate(specFor(5));
	CHECK(big.runs() == 16);
	CHECK(big.coded == SobolSequence(16).generate(specFor(5)).coded);
	for (const auto& row : big.coded)
		for (double x : row)
			CHECK(x >= -1.0 && x < 1.0);
	for (std::size_t a = 0; a < big.runs(); ++a)
		for (std::size_t b = a + 1; b < big.runs(); ++b)
			CHECK(big.coded[a] != big.coded[b]);

	CHECK(throwsInvalid([] { SobolSequence(0); }, "at least 1 run"));
	CHECK(throwsInvalid([] { SobolSequence(4).generate(specFor(12)); }, "at most 11 factors"));
	CHECK(throwsInvalid([] { SobolSequence(4).generate(DesignSpec{}); }, "at least 1 factor"));
	{
		DesignSpec s = specFor(3);
		s.maxRuns = 2;  // 3 runs exceed the budget of 2
		CHECK(throwsInvalid([&] { SobolSequence(3).generate(s); }, "budget"));
	}
	CHECK(throwsInvalid([] { byName("sobol"); }, "Sobol"));
}

// ---------------------------------------------------------------- optimal designs

static void testDOptimal()
{
	// Linear model, 8 runs, 3 factors: the 2^3 full factorial is D-optimal, det(X'X) = 8^4.
	{
		DesignSpec s = specFor(3);
		s.maxRuns = 8;
		s.terms = ModelTerms::Linear;
		const DesignMatrix d = OptimalDesign(OptimalityCriterion::D, 1, 5).generate(s);
		CHECK(d.runs() == 8);
		const double expected = 4.0 * std::log(8.0);
		const double got = logDeterminant(d.coded, ModelTerms::Linear);
		cout << "  D-optimal 2^3 linear: log det = " << got << " (exact " << expected << ")\n";
		CHECK(std::fabs(got - expected) < 1e-9);
	}

	// Full quadratic model in 2 factors, 9 runs: the 3x3 grid is D-optimal.
	{
		DesignSpec s = specFor(2);
		s.maxRuns = 9;
		s.terms = ModelTerms::Quadratic;
		const DesignMatrix d = OptimalDesign(OptimalityCriterion::D, 3, 5).generate(s);
		Matrix grid;
		for (double a : { -1.0, 0.0, 1.0 })
			for (double b : { -1.0, 0.0, 1.0 })
				grid.push_back({ a, b });
		const double gridValue = logDeterminant(grid, ModelTerms::Quadratic);
		const double got = logDeterminant(d.coded, ModelTerms::Quadratic);
		cout << "  D-optimal 3^2 quadratic: log det = " << got << " (3x3 grid " << gridValue << ")\n";
		CHECK(std::fabs(got - gridValue) < 1e-9);
	}

	// Without corners, no run sets every factor to a bound.
	{
		DesignSpec s = specFor(3);
		s.maxRuns = 8;
		s.extremeCornersAllowed = false;
		const DesignMatrix d = OptimalDesign(OptimalityCriterion::D).generate(s);
		for (const auto& row : d.coded)
		{
			bool allBound = true;
			for (double v : row)
				if (std::fabs(v) != 1.0)
					allBound = false;
			CHECK(!allBound);
		}
		CHECK(std::isfinite(logDeterminant(d.coded, ModelTerms::Linear)));
	}

	// Discrete factors: the design uses only the declared levels, and centre points are appended.
	{
		DesignSpec s = specFor(2);
		s.levels = { { -1.0, 1.0 }, { -1.0, 0.0, 1.0 } };
		s.maxRuns = 10;
		s.centrePoints = 2;
		s.terms = ModelTerms::LinearInteractions;
		CHECK(OptimalDesign::candidateSet(s).size() == 6);
		const DesignMatrix d = OptimalDesign(OptimalityCriterion::D).generate(s);
		CHECK(d.runs() == 10);
		for (size_t r = 0; r + 2 < d.runs(); ++r)
		{
			CHECK(d.coded[r][0] == 1.0 || d.coded[r][0] == -1.0);
			CHECK(d.coded[r][1] == -1.0 || d.coded[r][1] == 0.0 || d.coded[r][1] == 1.0);
		}
		CHECK(d.coded[8] == vector<double>({ 0.0, 0.0 }));
	}

	// Incompatibilities.
	CHECK(throwsInvalid([] { OptimalDesign(OptimalityCriterion::D).generate(specFor(3)); }, "run budget"));
	{
		DesignSpec s = specFor(3);
		s.maxRuns = 3;
		CHECK(throwsInvalid([&] { OptimalDesign(OptimalityCriterion::D).generate(s); }, "needs at least 4 runs"));
	}
	{
		DesignSpec s = specFor(2);
		s.maxRuns = 8;
		s.levels = { { -2.0, 1.0 }, {} };
		CHECK(throwsInvalid([&] { OptimalDesign(OptimalityCriterion::D).generate(s); }, "outside [-1, 1]"));
	}
	CHECK(throwsInvalid([] { OptimalDesign(OptimalityCriterion::D, 1, 0); }, "restarts"));
}

static void testIOptimal()
{
	// The 2^3 full factorial has A = 8 I, so trace(A^-1 M) = (1 + 3 * 2/3) / 8 = 0.375 over the grid {-1, 0, 1}^3.
	{
		Matrix factorial;
		for (double a : { -1.0, 1.0 })
			for (double b : { -1.0, 1.0 })
				for (double c : { -1.0, 1.0 })
					factorial.push_back({ a, b, c });
		DesignSpec s = specFor(3);
		const auto candidates = OptimalDesign::candidateSet(s);
		CHECK(candidates.size() == 27);
		const double value = averagePredictionVariance(factorial, candidates, ModelTerms::Linear);
		cout << "  average prediction variance of 2^3 linear: " << value << " (exact 0.375)\n";
		CHECK(std::fabs(value - 0.375) < 1e-12);
	}

	// The optimiser must reach at most that value for the same budget.
	{
		DesignSpec s = specFor(3);
		s.maxRuns = 8;
		const DesignMatrix d = OptimalDesign(OptimalityCriterion::I, 1, 5).generate(s);
		const double value = averagePredictionVariance(d.coded, OptimalDesign::candidateSet(s), ModelTerms::Linear);
		cout << "  I-optimal 8 runs linear: average prediction variance " << value << "\n";
		CHECK(value <= 0.375 + 1e-9);
	}
	CHECK(OptimalDesign(OptimalityCriterion::I).name() == "i-optimal");
	CHECK(OptimalDesign(OptimalityCriterion::D).name() == "d-optimal");
	CHECK(byName("i-optimal")->name() == "i-optimal");
	CHECK(byName("d-optimal")->name() == "d-optimal");
	CHECK(byName("definitive-screening")->name() == "definitive-screening");
	CHECK(byName("plackett-burman")->name() == "plackett-burman");
}

// ---------------------------------------------------------------- analysis

static void testModelTermsAndRows()
{
	CHECK(modelSize(3, ModelTerms::Linear) == 4);
	CHECK(modelSize(3, ModelTerms::LinearInteractions) == 7);
	CHECK(modelSize(3, ModelTerms::Quadratic) == 10);

	const auto row = modelRow({ 2.0, -3.0 }, ModelTerms::Quadratic);
	CHECK(row == vector<double>({ 1.0, 2.0, -3.0, -6.0, 4.0, 9.0 }));
}

static void testOlsExactRecovery()
{
	// Full factorial 2^3 in standard order, noise-free: the model with interactions is recovered exactly.
	Matrix coded;
	for (double c : { -1.0, 1.0 })
		for (double b : { -1.0, 1.0 })
			for (double a : { -1.0, 1.0 })
				coded.push_back({ a, b, c });
	vector<double> y;
	for (const auto& x : coded)
		y.push_back(1.0 + 2.0 * x[0] - 3.0 * x[1] + 0.5 * x[0] * x[1]);

	const OlsFit fit = fitOls(modelMatrix(coded, ModelTerms::LinearInteractions), y);
	const vector<double> expected = { 1.0, 2.0, -3.0, 0.0, 0.5, 0.0, 0.0 };
	for (size_t j = 0; j < expected.size(); ++j)
		CHECK(std::fabs(fit.coefficients[j] - expected[j]) < 1e-10);
	CHECK(fit.sse < 1e-18);
	CHECK(std::fabs(fit.r2 - 1.0) < 1e-12);
	CHECK(fit.dfResidual == 1);

	// Quadratic model on a face-centred CCF in 3 factors: the curvature in x3 is recovered.
	const DesignMatrix ccf = CentralCompositeFaced().generate([] {
		DesignSpec s = specFor(3);
		s.centrePoints = 2;
		return s;
	}());
	vector<double> yq;
	for (const auto& x : ccf.coded)
		yq.push_back(2.0 + x[0] - x[1] - 0.5 * x[0] * x[2] + 3.0 * x[2] * x[2]);
	const OlsFit q = fitOls(modelMatrix(ccf.coded, ModelTerms::Quadratic), yq);
	const vector<double> expectedQ = { 2.0, 1.0, -1.0, 0.0, 0.0, -0.5, 0.0, 0.0, 0.0, 3.0 };
	for (size_t j = 0; j < expectedQ.size(); ++j)
		CHECK(std::fabs(q.coefficients[j] - expectedQ[j]) < 1e-9);
}

static void testOlsStandardErrors()
{
	// Orthogonal 2^3 design: (X'X)^-1 = I / 8, so each standard error is sigma / sqrt(8).
	Matrix coded;
	for (double c : { -1.0, 1.0 })
		for (double b : { -1.0, 1.0 })
			for (double a : { -1.0, 1.0 })
				coded.push_back({ a, b, c });
	const vector<double> y = { 1.0, 4.0, 2.0, 7.0, 3.0, 6.0, 5.0, 9.0 };
	const OlsFit fit = fitOls(modelMatrix(coded, ModelTerms::Linear), y);
	CHECK(fit.dfResidual == 4);
	CHECK(std::fabs(fit.sigma2 - fit.sse / 4.0) < 1e-12);
	for (double se : fit.standardErrors)
		CHECK(std::fabs(se - std::sqrt(fit.sigma2 / 8.0)) < 1e-12);

	// Residuals are orthogonal to the model columns.
	const Matrix X = modelMatrix(coded, ModelTerms::Linear);
	for (size_t j = 0; j < X[0].size(); ++j)
	{
		double s = 0.0;
		for (size_t i = 0; i < X.size(); ++i)
			s += X[i][j] * fit.residuals[i];
		CHECK(std::fabs(s) < 1e-10);
	}
}

static void testOlsRejections()
{
	CHECK(throwsInvalid([] { fitOls({ { 1.0, 1.0 }, { 1.0, 1.0 }, { 1.0, 1.0 } }, { 1.0, 2.0, 3.0 }); }, "rank deficient"));
	CHECK(throwsInvalid([] { fitOls({ { 1.0, 0.0, 0.0 }, { 1.0, 1.0, 0.0 } }, { 1.0, 2.0 }); }, "more runs"));
	CHECK(throwsInvalid([] { fitOls({ { 1.0, 0.0 }, { 1.0, 1.0 } }, { 1.0 }); }, "responses"));
}

static void testLackOfFit()
{
	// 2^2 factorial with 3 centre runs. Pure error comes from the centre replicates only.
	Matrix coded = { { -1, -1 }, { 1, -1 }, { -1, 1 }, { 1, 1 }, { 0, 0 }, { 0, 0 }, { 0, 0 } };

	// Corners follow y = 4 + x1 + x2 exactly, and the centre replicates scatter around the model value 4 with mean 4:
	// the pure error is 0.08 and the lack of fit is zero.
	{
		vector<double> y = { 2.0, 4.0, 4.0, 6.0, 4.2, 3.8, 4.0 };
		const LackOfFit lof = lackOfFit(coded, y, ModelTerms::Linear);
		CHECK(lof.computable);
		CHECK(lof.dfPure == 2);
		CHECK(lof.dfLof == 2);
		CHECK(std::fabs(lof.ssPure - 0.08) < 1e-12);
		CHECK(std::fabs(lof.ssLof) < 1e-10);
		CHECK(std::fabs(lof.fStatistic) < 1e-8);
	}

	// Curvature in x1 (x1^2 = 1 at the corners, 0 at the centre) makes the linear model fail: F is large.
	{
		vector<double> y;
		for (const auto& x : coded)
			y.push_back(1.0 + x[0] + x[1] + 3.0 * x[0] * x[0]);
		y[4] += 0.1;
		y[5] -= 0.1;
		const LackOfFit lof = lackOfFit(coded, y, ModelTerms::Linear);
		cout << "  lack of fit with curvature: F = " << lof.fStatistic << " on (" << lof.dfLof << ", " << lof.dfPure << ") df\n";
		CHECK(lof.computable);
		CHECK(lof.fStatistic > 100.0);
	}

	// Identity: the sums of squares partition the residual sum of squares.
	{
		vector<double> y = { 2.0, 4.0, 4.0, 6.0, 1.2, 0.8, 1.0 };
		const OlsFit fit = fitOls(modelMatrix(coded, ModelTerms::Linear), y);
		const LackOfFit lof = lackOfFit(coded, y, ModelTerms::Linear);
		CHECK(std::fabs(lof.ssPure + lof.ssLof - fit.sse) < 1e-10);
		CHECK(lof.dfPure + lof.dfLof == fit.dfResidual);
	}

	// Without replicates the test cannot be computed.
	{
		Matrix factorial = { { -1, -1 }, { 1, -1 }, { -1, 1 }, { 1, 1 } };
		const LackOfFit lof = lackOfFit(factorial, { 1.0, 2.0, 3.0, 5.0 }, ModelTerms::Linear);
		CHECK(!lof.computable);
		CHECK(lof.dfPure == 0);
	}
}

// ---------------------------------------------------------------- Extensions: F and t tails, ANOVA, effects (110)

// |a - b| within a relative tolerance (absolute for values near zero).
static bool near(double a, double b, double rel)
{
	return std::fabs(a - b) <= rel * std::max(std::fabs(b), 1e-300) + 1e-14;
}

// Oracle: scipy.stats.f.sf and scipy.stats.t.sf (values to 15 significant digits).
static void testFAndTTails()
{
	struct Case { double f, d1, d2, p; };
	const Case cases[] = {
		{ 19.0, 2, 2, 0.05 },
		{ 3.478, 1, 20, 0.0769316478481465 },
		{ 2.5, 5, 12, 0.0898241536049356 },
		{ 771.4285714, 2, 2, 0.00129461808771203 },
		{ 0.7, 3, 7, 0.581249678905587 },
		{ 12.0, 10, 40, 3.26107496562145e-09 },
		{ 1e-3, 4, 30, 0.999997869887471 },
	};
	for (const auto& c : cases)
		CHECK(near(fSurvival(c.f, c.d1, c.d2), c.p, 1e-9));

	// Closed form for d1 = 2: P(F > f) = (1 + 2 f / d2)^(-d2/2).
	CHECK(near(fSurvival(5.0, 2, 7), std::pow(1.0 + 2.0 * 5.0 / 7.0, -3.5), 1e-10));

	CHECK(fSurvival(-1.0, 3, 7) == 1.0);
	CHECK(fSurvival(std::numeric_limits<double>::infinity(), 3, 7) == 0.0);
	CHECK(throwsInvalid([] { fSurvival(1.0, 0, 5); }, "degrees of freedom"));

	const double tCases[][3] = {
		{ 2.0, 5, 0.101939478829858 },
		{ 0.3, 12, 0.769310474088252 },
		{ -3.1, 20, 0.00564487693912417 },
		{ 10.0, 3, 0.00212839905841415 },
		{ 1.2, 100, 0.232974567218242 },
	};
	for (const auto& c : tCases)
		CHECK(near(tTwoSidedP(c[0], c[1]), c[2], 1e-9));
	CHECK(tTwoSidedP(0.0, 9) == 1.0);
	CHECK(tTwoSidedP(std::numeric_limits<double>::infinity(), 9) == 0.0);
	CHECK(throwsInvalid([] { tTwoSidedP(1.0, 0.0); }, "degrees of freedom"));
}

// Dataset of a 2^3 design with two centre runs (10 runs, 7 model terms, one replicated point).
// Oracle: numpy.linalg.lstsq and scipy, see the values below.
static void regressionFixture(Matrix& coded, std::vector<double>& y)
{
	coded.clear();
	for (double a : { -1.0, 1.0 })
		for (double b : { -1.0, 1.0 })
			for (double c : { -1.0, 1.0 })
				coded.push_back({ a, b, c });
	coded.push_back({ 0.0, 0.0, 0.0 });
	coded.push_back({ 0.0, 0.0, 0.0 });
	y = { 3.1, 5.2, 4.0, 7.9, 2.2, 4.8, 3.6, 9.4, 4.4, 4.1 };
}

static void testEffectsAndAnova()
{
	Matrix coded;
	std::vector<double> y;
	regressionFixture(coded, y);

	const auto X = modelMatrix(coded, ModelTerms::LinearInteractions);
	const OlsFit fit = fitOls(X, y);
	// Oracle (numpy): coefficients 1, A, B, C, AB, AC, BC; SSE 1.251; SST 43.261; df residual 3.
	const double coef[] = { 4.87, -0.025, 1.2, 1.8, 0.3, 0.3, 0.625 };
	for (std::size_t j = 0; j < 7; ++j)
		CHECK(near(fit.coefficients[j], coef[j], 1e-10));
	CHECK(near(fit.sse, 1.251, 1e-10));
	CHECK(near(fit.sst, 43.261, 1e-10));
	CHECK(fit.dfResidual == 3);

	const auto terms = termEstimates(coded, fit, ModelTerms::LinearInteractions);
	CHECK(terms.size() == 7);
	const char* labels[] = { "1", "A", "B", "C", "AB", "AC", "BC" };
	for (std::size_t j = 0; j < terms.size() && j < 7; ++j)
		CHECK(terms[j].label == labels[j]);

	// Oracle: two-sided t p-values of the coefficients (numpy SE, scipy t.sf), in column order.
	const double pv[] = { 0.000161564454718564, 0.919719163971185, 0.013415615562026, 0.00425230558306641,
	                      0.280286600969811, 0.280286600969811, 0.0714872724647209 };
	for (std::size_t j = 0; j < terms.size() && j < 7; ++j)
		CHECK(near(terms[j].pValue, pv[j], 1e-8));

	// Effects are twice the coefficients for the linear and interaction terms; the intercept is not scaled.
	CHECK(terms[0].kind == TermEstimate::Kind::Coefficient);
	CHECK(near(terms[0].estimate, 4.87, 1e-10));
	CHECK(terms[1].kind == TermEstimate::Kind::Effect);
	CHECK(near(terms[1].estimate, -0.05, 1e-10));
	CHECK(near(terms[2].estimate, 2.4, 1e-10));
	CHECK(near(terms[3].estimate, 3.6, 1e-10));
	CHECK(near(terms[6].estimate, 1.25, 1e-10));
	CHECK(near(terms[2].standardError, 2.0 * fit.standardErrors[2], 1e-12));
	// The t statistic is unchanged by the scaling: effect / (2 SE) = coefficient / SE.
	CHECK(near(terms[2].tStatistic, 1.2 / (fit.standardErrors[2]), 1e-10));

	// ANOVA with replicates: Model, Residual, Lack of fit, Pure error, Total.
	const auto table = anova(coded, y, ModelTerms::LinearInteractions);
	CHECK(table.size() == 5);
	if (table.size() == 5)
	{
		CHECK(table[0].source == "Model" && table[0].df == 6);
		CHECK(near(table[0].ss, 42.01, 1e-10));
		CHECK(near(table[0].fStatistic, 16.7905675459632, 1e-9));
		CHECK(near(table[0].pValue, 0.0207750584597306, 1e-8));
		CHECK(table[1].source == "Residual" && table[1].df == 3);
		CHECK(near(table[1].ss, 1.251, 1e-10));
		CHECK(table[2].source == "Lack of fit" && table[2].df == 2);
		CHECK(near(table[2].ss, 1.206, 1e-10));
		CHECK(near(table[2].fStatistic, 13.3999999999999, 1e-9));
		CHECK(near(table[2].pValue, 0.189660810452721, 1e-8));
		CHECK(table[3].source == "Pure error" && table[3].df == 1);
		CHECK(near(table[3].ss, 0.045, 1e-9));
		CHECK(table[4].source == "Total" && table[4].df == 9);
		CHECK(near(table[4].ss, 43.261, 1e-10));
		// Identities of the table: Model + Residual = Total, Lack of fit + Pure error = Residual.
		CHECK(near(table[0].ss + table[1].ss, table[4].ss, 1e-10));
		CHECK(near(table[2].ss + table[3].ss, table[1].ss, 1e-10));
	}

	// Without replicates the Lack of fit rows are absent, the regression test stays.
	Matrix factorial;
	std::vector<double> yf;
	for (double a : { -1.0, 1.0 })
		for (double b : { -1.0, 1.0 })
			for (double c : { -1.0, 1.0 })
				factorial.push_back({ a, b, c });
	yf = { 1.0, 2.0, 3.0, 5.0, 2.5, 4.0, 4.5, 8.0 };
	const auto plain = anova(factorial, yf, ModelTerms::Linear);
	CHECK(plain.size() == 3);
	CHECK(plain.size() == 3 && plain[0].source == "Model" && plain[1].source == "Residual" &&
	      plain[2].source == "Total");

	CHECK(throwsInvalid([] { termEstimates({}, OlsFit{}, ModelTerms::Linear); }, "at least one run"));
}

// ---------------------------------------------------------------- Maximin LHS: phi_p criterion (112)

static void testPhiPCriterion()
{
	// Two runs at distance 0.5: phi_p = (0.5^-p)^(1/p) = 2 for every p.
	CHECK(near(MaximinLatinHypercube::phiP({ { 0.0 }, { 0.5 } }, 5.0), 2.0, 1e-12));
	// Three points on a line at 0, 1, 3 with p = 2: distances 1, 3, 2, so phi = sqrt(1 + 1/9 + 1/4) = 7/6.
	CHECK(near(MaximinLatinHypercube::phiP({ { 0.0 }, { 1.0 }, { 3.0 } }, 2.0), 7.0 / 6.0, 1e-12));
	CHECK(std::isinf(MaximinLatinHypercube::phiP({ { 0.0, 0.0 }, { 0.0, 0.0 } }, 10.0)));
	CHECK(MaximinLatinHypercube::phiP({ { 0.3 } }, 10.0) == 0.0);

	CHECK(throwsInvalid([] { MaximinLatinHypercube(5, 1, 1, MaximinLatinHypercube::Criterion::PhiP, 0.0); },
	                    "exponent"));
	CHECK(throwsInvalid([] { MaximinLatinHypercube(5, 1, 1, MaximinLatinHypercube::Criterion::PhiP,
	                                              std::numeric_limits<double>::quiet_NaN()); },
	                    "exponent"));

	// The phi_p search keeps the Latin property, and more restarts never give a worse design (the first start is
	// shared, so the best of 20 is at least as good as the first start alone).
	DesignSpec spec = specFor(3);
	const auto one = MaximinLatinHypercube(10, 7, 1, MaximinLatinHypercube::Criterion::PhiP, 50.0).generate(spec);
	const auto many = MaximinLatinHypercube(10, 7, 20, MaximinLatinHypercube::Criterion::PhiP, 50.0).generate(spec);
	CHECK(many.runs() == 10);
	CHECK(MaximinLatinHypercube::phiP(many.coded, 50.0) <= MaximinLatinHypercube::phiP(one.coded, 50.0) + 1e-12);
	for (std::size_t j = 0; j < 3; ++j)
	{
		std::vector<int> seen(10, 0);
		for (const auto& row : many.coded)
			++seen[stratum(row[j], 10)];
		for (int c : seen)
			CHECK(c == 1);
	}
	// Determinism: same seed, same design.
	const auto again = MaximinLatinHypercube(10, 7, 20, MaximinLatinHypercube::Criterion::PhiP, 50.0).generate(spec);
	CHECK(again.coded == many.coded);
}

// ---------------------------------------------------------------- Taguchi arrays (113)

// Strength 2 with equal frequencies: for every pair of columns, each of the L*L level pairs occurs equally often.
static bool isBalancedPairwise(const Matrix& rows, std::size_t levels, bool coded_pm1)
{
	const std::size_t k = rows[0].size();
	auto levelOf = [&](double v) -> int {
		if (coded_pm1)
			return v < 0.0 ? 0 : 1;
		return static_cast<int>(std::lround(v + 1.0));  // -1, 0, +1 -> 0, 1, 2
	};
	for (std::size_t i = 0; i < k; ++i)
		for (std::size_t j = i + 1; j < k; ++j)
		{
			std::map<std::pair<int, int>, int> count;
			for (const auto& row : rows)
				++count[{ levelOf(row[i]), levelOf(row[j]) }];
			const std::size_t cells = levels * levels;
			if (count.size() != cells)
				return false;
			const int expected = static_cast<int>(rows.size() / cells);
			for (const auto& kv : count)
				if (kv.second != expected)
					return false;
		}
	return true;
}

static void testTaguchiArrays()
{
	// L8: 8 runs, 7 two-level columns, orthogonal; the interaction of two columns is a third column.
	{
		TaguchiArray l8(TaguchiArray::Table::L8);
		CHECK(l8.name() == "taguchi-l8");
		CHECK(l8.runs() == 8 && l8.columns() == 7 && l8.levels() == 2);
		const auto d = l8.generate(specFor(7));
		CHECK(d.runs() == 8);
		CHECK(isBalancedPairwise(d.coded, 2, true));
		CHECK(l8.interactionColumn(0, 1) == 2);
		CHECK(l8.interactionColumn(3, 5) == 1);  // (3+1) XOR (5+1) = 2, column 2 is index 1
		bool productRule = true;
		for (std::size_t i = 0; i < 7; ++i)
			for (std::size_t j = 0; j < 7; ++j)
			{
				if (i == j)
					continue;
				const std::size_t c = l8.interactionColumn(i, j);
				if (c == i || c == j)
					productRule = false;
				// Also: column c equals the product of columns i and j in every run.
				for (const auto& row : d.coded)
					if (row[c] != row[i] * row[j])
						productRule = false;
			}
		CHECK(productRule);
		CHECK(throwsAny([&] { l8.interactionColumn(2, 2); }, "distinct"));  // std::out_of_range
	}

	// L9: 9 runs, 4 three-level columns, every pair of levels once per pair of columns.
	{
		TaguchiArray l9(TaguchiArray::Table::L9);
		CHECK(l9.levels() == 3 && l9.columns() == 4 && l9.runs() == 9);
		const auto d = l9.generate(specFor(4));
		CHECK(d.runs() == 9);
		CHECK(isBalancedPairwise(d.coded, 3, false));
		for (const auto& row : d.coded)
			for (double v : row)
				CHECK(v == -1.0 || v == 0.0 || v == 1.0);
		CHECK(throwsAny([] { TaguchiArray(TaguchiArray::Table::L9).interactionColumn(0, 1); }, "only L8"));  // std::logic_error
	}

	// L12: 12 runs, 11 two-level columns, orthogonal and balanced, the last run all at -1.
	{
		TaguchiArray l12(TaguchiArray::Table::L12);
		CHECK(l12.runs() == 12 && l12.columns() == 11);
		const auto d = l12.generate(specFor(11));
		CHECK(d.runs() == 12);
		CHECK(isBalancedPairwise(d.coded, 2, true));
		const auto G = gram(d.coded);
		for (std::size_t i = 0; i < 11; ++i)
			for (std::size_t j = 0; j < 11; ++j)
				if (i != j)
					CHECK(G[i][j] == 0.0);
	}

	// Fewer factors than columns is fine; too many, or corners not allowed for two-level arrays, are rejected.
	{
		TaguchiArray l8(TaguchiArray::Table::L8);
		CHECK(l8.generate(specFor(3)).runs() == 8);
		CHECK(throwsInvalid([] { TaguchiArray(TaguchiArray::Table::L8).generate(specFor(8)); }, "columns"));
		DesignSpec noCorners = specFor(3);
		noCorners.extremeCornersAllowed = false;
		CHECK(throwsInvalid([&] { l8.generate(noCorners); }, "bound"));
		TaguchiArray l9(TaguchiArray::Table::L9);
		CHECK(l9.generate(noCorners).runs() == 9);  // three-level arrays have a centre level
		DesignSpec budget = specFor(4);
		budget.maxRuns = 8;
		CHECK(throwsInvalid([&] { l9.generate(budget); }, "budget"));
	}

	CHECK(byName("taguchi-l9")->name() == "taguchi-l9");
	CHECK(byName("taguchi-l12")->name() == "taguchi-l12");
}

// ---------------------------------------------------------------- Blocking (113)

static void testBlockedFactorial()
{
	// 2^3 in two blocks of four, block word ABC: the block is orthogonal to A, B, C, AB, AC and BC, not to ABC.
	{
		BlockedFactorial bf(3, { "ABC" });
		CHECK(bf.blocks() == 2);
		const auto d = bf.generate(specFor(3));
		CHECK(d.runs() == 8 && d.group.size() == 8);
		std::map<std::size_t, int> size;
		for (std::size_t g : d.group)
			++size[g];
		CHECK(size.size() == 2 && size[0] == 4 && size[1] == 4);

		auto sign = [](std::size_t g) { return g == 0 ? 1.0 : -1.0; };
		auto contrast = [&](auto term) {
			double s = 0.0;
			for (std::size_t r = 0; r < d.runs(); ++r)
				s += sign(d.group[r]) * term(d.coded[r]);
			return s;
		};
		CHECK(contrast([](const std::vector<double>& x) { return x[0]; }) == 0.0);
		CHECK(contrast([](const std::vector<double>& x) { return x[0] * x[1]; }) == 0.0);
		CHECK(contrast([](const std::vector<double>& x) { return x[1] * x[2]; }) == 0.0);
		CHECK(contrast([](const std::vector<double>& x) { return x[0] * x[1] * x[2]; }) != 0.0);  // confounded
	}

	// Two block words over six factors: ABCD and CDEF, product ABEF has four letters, so 4 blocks of 16 runs.
	{
		BlockedFactorial bf(6, { "ABCD", "CDEF" });
		const auto d = bf.generate(specFor(6));
		CHECK(bf.blocks() == 4 && d.runs() == 64);
		std::map<std::size_t, int> size;
		for (std::size_t g : d.group)
			++size[g];
		CHECK(size.size() == 4);
		for (const auto& kv : size)
			CHECK(kv.second == 16);
	}

	// Centre runs are dealt to the blocks in turn.
	{
		DesignSpec spec = specFor(3);
		spec.centrePoints = 3;
		const auto d = BlockedFactorial(3, { "ABC" }).generate(spec);
		CHECK(d.runs() == 11);
		CHECK(d.group[8] == 0 && d.group[9] == 1 && d.group[10] == 0);
	}

	// Rejections: a main effect or two-factor interaction confounded with blocks, dependent words, bad words.
	CHECK(throwsInvalid([] { BlockedFactorial(3, { "AB" }).generate(specFor(3)); }, "confounds"));
	CHECK(throwsInvalid([] { BlockedFactorial(4, { "ABC", "ABC" }).generate(specFor(4)); }, "dependent"));
	// Regression: the dependent pair ABC, ABC is found before the nonzero word DEFG, so the zero product
	// must not be overwritten by a later word length (it used to be accepted, with 4 "blocks" of which 2 are equal).
	CHECK(throwsInvalid([] { BlockedFactorial(7, { "ABC", "ABC", "DEFG" }).generate(specFor(7)); }, "dependent"));
	CHECK(throwsInvalid([] { BlockedFactorial(5, { "ABCD", "BCDE" }).generate(specFor(5)); }, "confounds"));
	CHECK(throwsInvalid([] { BlockedFactorial(3, { "ABZ" }); }, "not a factor"));
	CHECK(throwsInvalid([] { BlockedFactorial(3, { "AAB" }); }, "repeats"));
	CHECK(throwsInvalid([] { BlockedFactorial(3, { "" }); }, "empty"));
	CHECK(throwsInvalid([] { BlockedFactorial(3, { "ABC" }).generate(specFor(2)); }, "factors"));

	// No block words: a single block, same runs as the full factorial.
	const auto single = BlockedFactorial(2, {}).generate(specFor(2));
	CHECK(single.runs() == 4);
	for (std::size_t g : single.group)
		CHECK(g == 0);
}

// ---------------------------------------------------------------- Split-plot (113)

static void testSplitPlot()
{
	// 2 hard-to-change and 2 easy-to-change factors: 4 whole plots, each with the full 2^2 subplot factorial.
	SplitPlotFactorial sp(2, 2, 11);
	CHECK(sp.wholePlots() == 4);
	const auto d = sp.generate(specFor(4));
	CHECK(d.runs() == 16 && d.group.size() == 16);

	std::map<std::size_t, std::vector<std::size_t>> plots;
	for (std::size_t r = 0; r < d.runs(); ++r)
		plots[d.group[r]].push_back(r);
	CHECK(plots.size() == 4);

	bool hardConstant = true;
	bool allSubplots = true;
	std::vector<std::pair<double, double>> hardLevels;
	for (const auto& kv : plots)
	{
		const auto& rows = kv.second;
		CHECK(rows.size() == 4);
		const auto& first = d.coded[rows[0]];
		hardLevels.push_back({ first[0], first[1] });
		std::map<std::pair<double, double>, int> easy;
		for (std::size_t r : rows)
		{
			if (d.coded[r][0] != first[0] || d.coded[r][1] != first[1])
				hardConstant = false;
			++easy[{ d.coded[r][2], d.coded[r][3] }];
		}
		if (easy.size() != 4)
			allSubplots = false;
	}
	CHECK(hardConstant);
	CHECK(allSubplots);
	// Each hard combination appears in exactly one whole plot.
	std::sort(hardLevels.begin(), hardLevels.end());
	CHECK(std::unique(hardLevels.begin(), hardLevels.end()) == hardLevels.end());

	// Runs of one whole plot are contiguous, so the group index is nondecreasing in run order.
	bool contiguous = true;
	for (std::size_t r = 1; r < d.runs(); ++r)
		if (d.group[r] < d.group[r - 1])
			contiguous = false;
	CHECK(contiguous);

	// Same seed, same order; a different seed gives a different run order for this design.
	CHECK(SplitPlotFactorial(2, 2, 11).generate(specFor(4)).coded == d.coded);
	CHECK(SplitPlotFactorial(2, 2, 12).generate(specFor(4)).coded != d.coded);

	// Rejections.
	DesignSpec withCentre = specFor(4);
	withCentre.centrePoints = 1;
	CHECK(throwsInvalid([&] { sp.generate(withCentre); }, "centre points"));
	DesignSpec noCorners = specFor(4);
	noCorners.extremeCornersAllowed = false;
	CHECK(throwsInvalid([&] { sp.generate(noCorners); }, "bound"));
	CHECK(throwsInvalid([&] { sp.generate(specFor(3)); }, "factors"));
	CHECK(throwsInvalid([] { SplitPlotFactorial(0, 2); }, "at least one"));
	CHECK(throwsInvalid([] { SplitPlotFactorial(2, 0); }, "at least one"));
}

int main()
{
	testFAndTTails();
	testEffectsAndAnova();
	testPhiPCriterion();
	testTaguchiArrays();
	testBlockedFactorial();
	testSplitPlot();

	testPlackettBurman();
	testDefinitiveScreening();
	testMaximinLatinHypercube();
	testSobolSequence();
	testDOptimal();
	testIOptimal();
	testModelTermsAndRows();
	testOlsExactRecovery();
	testOlsStandardErrors();
	testOlsRejections();
	testLackOfFit();

	if (failures == 0)
		cout << "test_doe_phase9: all checks passed" << endl;
	else
		cerr << "test_doe_phase9: " << failures << " check(s) failed" << endl;
	return failures == 0 ? 0 : 1;
}
