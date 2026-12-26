// Tests of the phase 9 DOE extensions: Plackett-Burman, definitive screening, maximin Latin hypercube, Sobol sequence,
// D- and I-optimal designs, and the regression analysis (OLS, coefficient errors, lack of fit).
// Plain executable: returns 0 when every check passes.
#include <cmath>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>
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

int main()
{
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
