// Unit tests of the algorithm framework: Pareto helpers, Explorer, Nsga2, RobustDesign, Model adapter.
// Plain executable: returns 0 when every check passes.
#include <algorithm>
#include <cmath>
#include <functional>
#include <iostream>
#include <limits>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include "Algorithm.h"
#include "AnalysisParametersBlock.h"
#include "Explorer.h"
#include "FullFactorial.h"
#include "LatinHypercube.h"
#include "Model.h"
#include "Optimizer.h"
#include "Pareto.h"
#include "RobustDesignAlgorithm.h"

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

// ZDT1 (Zitzler, Deb, Thiele 2000), n variables in [0,1]. Pareto front: f2 = 1 - sqrt(f1), x_i = 0 for i >= 1.
static Problem zdt1(size_t n)
{
	auto f = [n](const vector<double>& x) {
		double sum = 0.0;
		for (size_t i = 1; i < n; ++i)
			sum += x[i];
		double g = 1.0 + 9.0 * sum / (double)(n - 1);
		Evaluation e;
		e.objectives = { x[0], g * (1.0 - sqrt(x[0] / g)) };
		return e;
	};
	return Problem(vector<pair<double, double>>(n, { 0.0, 1.0 }), { Sense::Minimize, Sense::Minimize }, 0, f);
}

static void testPareto()
{
	vector<vector<double>> f = { { 1, 5 }, { 2, 2 }, { 5, 1 }, { 3, 3 }, { 6, 6 } };
	vector<double> viol(f.size(), 0.0);
	CHECK(Pareto::dominates(f[1], f[3]));
	CHECK(!Pareto::dominates(f[0], f[2]));
	auto fronts = Pareto::nonDominatedSort(f, viol);
	CHECK(fronts.size() == 3);
	CHECK(fronts.size() > 0 && fronts[0].size() == 3);  // {0,1,2}
	size_t total = 0;
	for (const auto& fr : fronts)
		total += fr.size();
	CHECK(total == f.size());

	// Infeasible point never beats a feasible one, whatever its objectives.
	vector<double> v2 = { 0, 0, 0, 0, 0 };
	v2[1] = 1.0;  // point 1 infeasible
	auto fr2 = Pareto::nonDominatedSort(f, v2);
	CHECK(!fr2.empty());
	for (size_t idx : fr2.front())
		CHECK(v2[idx] == 0.0);

	auto d = Pareto::crowdingDistance(f, { 0, 1, 2 });
	CHECK(std::isinf(d[0]) && std::isinf(d[2]) && std::isfinite(d[1]));
}

static void testProblemValidation()
{
	bool threw = false;
	try {
		Problem p({ { 1.0, 0.0 } }, { Sense::Minimize }, 0, [](const vector<double>&) { return Evaluation{ { 0.0 }, {} }; });
	} catch (const invalid_argument&) {
		threw = true;
	}
	CHECK(threw);
}

static void testExplorerFullFactorial()
{
	Problem p = zdt1(2);
	Explorer ex(Explorer::Method::FullFactorial, 3);
	Result r = ex.run(p);
	CHECK(r.x.size() == 9);            // 3 x 3 levels
	CHECK(r.f.size() == 9);
	CHECK(!r.pareto.empty());
	// The grid contains the corners of the box.
	bool hasCorner = false;
	for (const auto& x : r.x)
		if (x[0] == 1.0 && x[1] == 1.0)
			hasCorner = true;
	CHECK(hasCorner);
}

// Random sampling: `size` points uniformly inside the box, reproducible from the seed and rejected
// before any evaluation when a bound is infinite.
static void testExplorerRandomSampling()
{
	Problem p = zdt1(3);
	Explorer ex(Explorer::Method::RandomSampling, 50);
	ex.setSeed(11);
	Result a = ex.run(p);
	CHECK(a.x.size() == 50);
	CHECK(a.f.size() == 50);
	CHECK(!a.pareto.empty());
	for (const auto& x : a.x)
	{
		CHECK(x.size() == 3);
		for (double v : x)
			CHECK(v >= 0.0 && v < 1.0);
	}

	// Same seed, same design; another seed, another design.
	Explorer again(Explorer::Method::RandomSampling, 50);
	again.setSeed(11);
	CHECK(again.run(p).x == a.x);
	Explorer other(Explorer::Method::RandomSampling, 50);
	other.setSeed(12);
	CHECK(other.run(p).x != a.x);

	// Infinite bound: rejected by validateFor, so no point is evaluated.
	int calls = 0;
	Problem unbounded({ { 0.0, std::numeric_limits<double>::infinity() } }, { Sense::Minimize }, 0,
	                  [&calls](const vector<double>& x) {
	                      ++calls;
	                      Evaluation e;
	                      e.objectives = { x[0] };
	                      return e;
	                  });
	bool rejected = false;
	try
	{
		Explorer(Explorer::Method::RandomSampling, 5).run(unbounded);
	}
	catch (const invalid_argument&)
	{
		rejected = true;
	}
	CHECK(rejected);
	CHECK(calls == 0);
}

static void testExplorerLatinHypercubeRegression()
{
	// Regression: more variables than samples used to write out of bounds.
	auto f = [](const vector<double>& x) {
		double s = 0;
		for (double v : x) s += v;
		Evaluation e;
		e.objectives = { s };
		return e;
	};
	Problem p(vector<pair<double, double>>(5, { 0.0, 1.0 }), { Sense::Minimize }, 0, f);
	Explorer ex(Explorer::Method::LatinHypercube, 3);
	Result r = ex.run(p);
	CHECK(r.x.size() == 3);
	CHECK(r.x.empty() || r.x[0].size() == 5);
}

static void testGeneratorRepeatedCall()
{
	// Regression: a second generate() used to append levels and crash.
	auto block = AnalysisParametersBlock::create();
	block->addParameter("a", 0, 1);
	block->addParameter("b", 0, 1);
	shared_ptr<Generator> ff(new FullFactorial(block));
	ff->setOption("a", "3");
	ff->setOption("b", "2");
	ff->generate();
	size_t first = ff->getMatrix().size();
	ff->generate();
	CHECK(first == 6);
	CHECK(ff->getMatrix().size() == 6);
}

static void testSingleLevelContinuous()
{
	// Regression: one level on a continuous parameter gave NaN.
	auto block = AnalysisParametersBlock::create();
	block->addParameter("c", 0, 1);
	shared_ptr<Generator> ff(new FullFactorial(block));
	ff->setOption("c", "1");
	ff->generate();
	CHECK(ff->getMatrix().size() == 1);
	CHECK(!std::isnan(ff->getMatrix()[0][0]));
	CHECK(ff->getMatrix()[0][0] == 0.0);
}

static void testNsga2ZDT1()
{
	Problem p = zdt1(10);
	Nsga2 alg;
	alg.setSeed(7);
	alg.options.populationSize = 100;
	alg.options.generations = 200;
	Result r = alg.run(p);

	CHECK(!r.pareto.empty());
	size_t close = 0;
	for (size_t idx : r.pareto)
	{
		double f1 = r.f[idx][0];
		double f2 = r.f[idx][1];
		// Distance above the true front f2 = 1 - sqrt(f1).
		if (f2 - (1.0 - sqrt(f1)) < 0.05)
			++close;
	}
	CHECK(close == r.pareto.size());
	CHECK(r.pareto.size() >= 20);
}

// LOTZ with n bits, decoded from real variables by thresholding (bit = x >= 0.5).
// Exact front (see test/oracle/nsga2_cpp_oracle.cpp): points (i, n - i), i = 0..n.
static void testNsga2LotzExactFront()
{
	const size_t n = 20;
	auto f = [n](const vector<double>& x) {
		vector<int> b(n);
		for (size_t i = 0; i < n; ++i)
			b[i] = x[i] >= 0.5;
		int lead = 0;
		while (lead < (int)n && b[lead])
			++lead;
		int trail = 0;
		while (trail < (int)n && !b[n - 1 - trail])
			++trail;
		Evaluation e;
		e.objectives = { (double)lead, (double)trail };
		return e;
	};
	Problem p(vector<pair<double, double>>(n, { 0.0, 1.0 }), { Sense::Maximize, Sense::Maximize }, 0, f);
	Nsga2 alg;
	alg.setSeed(4);
	alg.options.populationSize = 100;
	alg.options.generations = 1000;
	Result r = alg.run(p);

	set<pair<int, int>> reached;
	for (size_t idx : r.pareto)
		reached.insert({ (int)r.f[idx][0], (int)r.f[idx][1] });
	size_t covered = 0;
	for (size_t i = 0; i <= n; ++i)
		if (reached.count({ (int)i, (int)(n - i) }))
			++covered;
	CHECK(covered == n + 1);
}

static void testNsga2Deterministic()
{
	Problem p = zdt1(5);
	Nsga2 a, b;
	a.setSeed(3);
	b.setSeed(3);
	a.options.populationSize = 40;
	a.options.generations = 30;
	b.options = a.options;
	b.setThreads(4);  // same result with a different number of threads
	Result ra = a.run(p);
	Result rb = b.run(p);
	CHECK(ra.x == rb.x);
	CHECK(ra.f == rb.f);
}

// Crowding distance on a front of four points on a line: f = (0,3), (1,2), (2,1), (3,0).
// Boundary points get infinity; each interior point gets (3-1)/3 from each objective, so 4/3 in total.
static void testCrowdingDistance()
{
	vector<vector<double>> f = { { 0, 3 }, { 1, 2 }, { 2, 1 }, { 3, 0 } };
	vector<size_t> front = { 0, 1, 2, 3 };
	auto d = Pareto::crowdingDistance(f, front);
	CHECK(d.size() == 4);
	CHECK(std::isinf(d[0]) && std::isinf(d[3]));
	CHECK(fabs(d[1] - 4.0 / 3.0) < 1e-12);
	CHECK(fabs(d[2] - 4.0 / 3.0) < 1e-12);

	// Fronts of one or two points are all boundary.
	vector<size_t> two = { 0, 3 };
	auto d2 = Pareto::crowdingDistance(f, two);
	CHECK(std::isinf(d2[0]) && std::isinf(d2[1]));
}

// Default operators: the mutation index must stay at the tuned value (5), see TODO voce 39.
static void testNsga2DefaultMutationIndex()
{
	OptimizerParameters defaults;
	CHECK(defaults.etaMutation == 5.0);
}

// LOTZ-20 at a fixed budget of 300 generations (population 100, about 30k evaluations).
// Counts how many of 10 seeds recover the whole exact front (21 points). Before the tuning of
// etaMutation (20 -> 5) the count at 200 generations was 11/30; after it, 27/30 at 200 generations.
static void testNsga2LotzBudget()
{
	const size_t n = 20;
	auto f = [n](const vector<double>& x) {
		vector<int> b(n);
		for (size_t i = 0; i < n; ++i)
			b[i] = x[i] >= 0.5;
		int lead = 0;
		while (lead < (int)n && b[lead])
			++lead;
		int trail = 0;
		while (trail < (int)n && !b[n - 1 - trail])
			++trail;
		Evaluation e;
		e.objectives = { (double)lead, (double)trail };
		return e;
	};
	Problem p(vector<pair<double, double>>(n, { 0.0, 1.0 }), { Sense::Maximize, Sense::Maximize }, 0, f);

	size_t fullRuns = 0;
	for (unsigned seed = 1; seed <= 10; ++seed)
	{
		Nsga2 alg;
		alg.setSeed(seed);
		alg.options.populationSize = 100;
		alg.options.generations = 300;
		Result r = alg.run(p);
		set<pair<int, int>> reached;
		for (size_t idx : r.pareto)
			reached.insert({ (int)r.f[idx][0], (int)r.f[idx][1] });
		size_t covered = 0;
		for (size_t i = 0; i <= n; ++i)
			if (reached.count({ (int)i, (int)(n - i) }))
				++covered;
		if (covered == n + 1)
			++fullRuns;
	}
	CHECK(fullRuns >= 8);
}

static void testConstraint()
{
	// Minimise f = (x0, 1 - x0) subject to x0 >= 0.5 (g = 0.5 - x0 <= 0).
	auto f = [](const vector<double>& x) {
		Evaluation e;
		e.objectives = { x[0], 1.0 - x[0] };
		e.constraints = { 0.5 - x[0] };
		return e;
	};
	Problem p({ { 0.0, 1.0 } }, { Sense::Minimize, Sense::Minimize }, 1, f);
	Nsga2 alg;
	alg.setSeed(11);
	alg.options.populationSize = 40;
	alg.options.generations = 40;
	Result r = alg.run(p);
	CHECK(!r.pareto.empty());
	for (size_t idx : r.pareto)
		CHECK(r.x[idx][0] >= 0.5 - 1e-12);
}

static void testFailedEvaluation()
{
	auto f = [](const vector<double>& x) {
		if (x[0] > 0.9)
			throw runtime_error("model failed");
		Evaluation e;
		e.objectives = { x[0] };
		return e;
	};
	Problem p({ { 0.0, 1.0 } }, { Sense::Minimize }, 0, f);
	Explorer ex(Explorer::Method::FullFactorial, 11);
	Result r = ex.run(p);
	bool failedMarked = false;
	for (size_t i = 0; i < r.x.size(); ++i)
		if (r.x[i][0] > 0.9)
		{
			failedMarked = true;
			CHECK(std::isinf(r.f[i][0]));
			CHECK(r.violation[i] > 0.0);
		}
	CHECK(failedMarked);
	for (size_t idx : r.pareto)
		CHECK(r.x[idx][0] <= 0.9);
}

static void testRobustDesign()
{
	auto f = [](const vector<double>& x) {
		Evaluation e;
		e.objectives = { x[0] + x[1] };
		return e;
	};
	Problem p({ { 0.0, 1.0 }, { 0.0, 1.0 } }, { Sense::Minimize }, 0, f);
	auto base = make_shared<Explorer>(Explorer::Method::FullFactorial, 5);
	RobustDesignAlgorithm rd(base, { 0.01, 0.01 }, 30);
	rd.setSeed(5);
	Result r = rd.run(p);
	CHECK(r.x.size() == r.f.size());
	CHECK(r.fStd.size() == r.f.size());
	for (size_t i = 0; i < r.f.size(); ++i)
	{
		CHECK(r.fStd[i][0] >= 0.0);
		CHECK(r.fStd[i][0] < 0.1);  // linear objective, sigma 0.01: spread stays small
		CHECK(std::fabs(r.f[i][0] - (r.x[i][0] + r.x[i][1])) < 0.05);
	}
}

// Failed perturbations: a point with any failed perturbation is infeasible (violation +inf) and is never
// in the Pareto front; no NaN may appear in the mean or in the spread (regression: inf - inf gave NaN).
static void testRobustDesignFailedPerturbations()
{
	// f1 = x, f2 = 1 - x: the nominal points 0, 0.5 are both non-dominated. x > 0.6 throws, so the
	// nominal point x = 1 fails and the perturbations of x = 0.5 fail with probability ~0.37 each.
	auto f = [](const vector<double>& x) {
		if (x[0] > 0.6)
			throw runtime_error("model failed");
		Evaluation e;
		e.objectives = { x[0], 1.0 - x[0] };
		return e;
	};
	Problem p({ { 0.0, 1.0 } }, { Sense::Minimize, Sense::Minimize }, 0, f);
	auto base = make_shared<Explorer>(Explorer::Method::FullFactorial, 3);
	RobustDesignAlgorithm rd(base, { 0.3 }, 30);
	rd.setSeed(3);
	Result r = rd.run(p);

	bool sawInfeasible = false;
	for (size_t i = 0; i < r.x.size(); ++i)
	{
		CHECK(r.violation[i] == 0.0 || std::isinf(r.violation[i]));
		for (double v : r.f[i])
			CHECK(!std::isnan(v));
		for (double s : r.fStd[i])
			CHECK(!std::isnan(s));
		if (std::isinf(r.violation[i]))
			sawInfeasible = true;
		else
			for (double s : r.fStd[i])
				CHECK(std::isfinite(s));
	}
	CHECK(sawInfeasible);  // the failing scenario really occurs with this seed
	for (size_t idx : r.pareto)
		CHECK(r.violation[idx] == 0.0);
	// The perturbed point x = 0.5 is the one that cannot be made robust.
	for (size_t i = 0; i < r.x.size(); ++i)
		if (std::fabs(r.x[i][0] - 0.5) < 1e-12)
			CHECK(std::isinf(r.violation[i]));
}

// Every perturbation of every point fails: no finite statistics exist, and the result has no Pareto front.
static void testRobustDesignAllPerturbationsFail()
{
	auto f = [](const vector<double>&) -> Evaluation {
		throw runtime_error("model always fails");
	};
	Problem p({ { 0.0, 1.0 } }, { Sense::Minimize, Sense::Minimize }, 0, f);
	auto base = make_shared<Explorer>(Explorer::Method::FullFactorial, 3);
	RobustDesignAlgorithm rd(base, { 0.1 }, 5);
	Result r = rd.run(p);
	CHECK(r.x.size() == 3);
	CHECK(r.pareto.empty());
	for (size_t i = 0; i < r.x.size(); ++i)
	{
		CHECK(std::isinf(r.violation[i]));
		for (double v : r.f[i])
			CHECK(std::isinf(v) && v > 0.0);  // worst value of a Minimize objective
		for (double s : r.fStd[i])
			CHECK(std::isinf(s) && s > 0.0);
	}
}

// Model::run(Algorithm&): the adapter must match a Problem written by hand, including
// constraints (DB_ in the block, g(x) <= 0 in the Problem) and failed evaluations.
static void testModelAdapter()
{
	auto block = AnalysisParametersBlock::create();
	block->addParameter("x0", 0.0, 1.0);
	block->addParameter("x1", 0.0, 2.0);
	block->addObjective("f1", AnalysisObjective::MIN_);
	block->addObjective("f2", AnalysisObjective::MAX_);
	block->addConstraint("c", 0.5, 2.5);  // feasible when 0.5 <= x0 + x1 <= 2.5

	std::function<bool(shared_ptr<AnalysisParametersBlock>&, int)> objf =
		[](shared_ptr<AnalysisParametersBlock>& b, int i) -> bool
	{
		double x0 = b->getValue("x0", i);
		double x1 = b->getValue("x1", i);
		if (x0 > 0.9)
			return false;  // point that cannot be evaluated: must be marked as failed
		b->setObjective("f1", x0, i);
		b->setObjective("f2", x1, i);
		b->setConstraint("c", x0 + x1, i);
		return true;
	};

	Model model;
	model.setBlock(block);
	model.setObjf(objf);

	Explorer viaModel(Explorer::Method::FullFactorial, 5);
	Result rModel = model.run(viaModel);

	Problem byHand({ { 0.0, 1.0 }, { 0.0, 2.0 } }, { Sense::Minimize, Sense::Maximize }, 1,
		[](const vector<double>& x) {
			if (x[0] > 0.9)
				throw runtime_error("x0 > 0.9");
			double s = x[0] + x[1];
			Evaluation e;
			e.objectives = { x[0], x[1] };
			e.constraints = { std::max(0.5 - s, s - 2.5) };
			return e;
		});
	Explorer viaHand(Explorer::Method::FullFactorial, 5);
	Result rHand = viaHand.run(byHand);

	CHECK(rModel.x.size() == 25);
	CHECK(rModel.x == rHand.x);
	CHECK(rModel.f == rHand.f);
	CHECK(rModel.violation == rHand.violation);
	CHECK(rModel.pareto == rHand.pareto);
	CHECK(!rModel.pareto.empty());
	for (size_t idx : rModel.pareto)
		CHECK(rModel.violation[idx] == 0.0 && rModel.x[idx][0] <= 0.9);

	// The block itself is not modified by the run.
	CHECK(block->getNumSamples() == 0);

	// Parallel evaluation through the adapter: same result as serial (each evaluation has its own block copy).
	viaModel.setThreads(4);
	Result rPar = model.run(viaModel);
	CHECK(rPar.x == rModel.x);
	CHECK(rPar.f == rModel.f);
	CHECK(rPar.violation == rModel.violation);
	viaModel.setThreads(1);

	// Nsga2 through the model: every point of the returned front is feasible.
	Nsga2 nsga;
	nsga.setSeed(9);
	nsga.options.populationSize = 30;
	nsga.options.generations = 20;
	Result rNsga = model.run(nsga);
	CHECK(!rNsga.pareto.empty());
	for (size_t idx : rNsga.pareto)
		CHECK(rNsga.violation[idx] == 0.0);

	// Unsupported inputs are rejected with a clear exception, not silently changed.
	auto fixedBlock = AnalysisParametersBlock::create();
	fixedBlock->addParameter("d", vector<double>{ 0.0, 1.0 });
	fixedBlock->addObjective("f", AnalysisObjective::MIN_);
	Model fixedModel;
	fixedModel.setBlock(fixedBlock);
	fixedModel.setObjf(objf);
	bool rejectedFixed = false;
	try { fixedModel.run(viaModel); } catch (const std::invalid_argument&) { rejectedFixed = true; }
	CHECK(rejectedFixed);

	bool rejectedNoObjf = false;
	Model noObjf;
	noObjf.setBlock(block);
	try { noObjf.run(viaModel); } catch (const std::logic_error&) { rejectedNoObjf = true; }
	CHECK(rejectedNoObjf);
}

// Regression for item 21: a throwing objective must give the same failed points serially and in parallel.
// The parallel run is repeated on the same algorithm object, so the second call reuses the thread pool.
static void testFailedEvaluationSerialVsParallel()
{
	auto f = [](const vector<double>& x) {
		if (x[0] > 0.9)
			throw runtime_error("model failed");
		Evaluation e;
		e.objectives = { x[0] };
		return e;
	};
	Problem p({ { 0.0, 1.0 } }, { Sense::Minimize }, 0, f);

	Explorer serial(Explorer::Method::FullFactorial, 31);
	Result rs = serial.run(p);

	Explorer parallel(Explorer::Method::FullFactorial, 31);
	parallel.setThreads(4);
	Result rp1 = parallel.run(p);
	Result rp2 = parallel.run(p);  // second call: pool reused

	CHECK(rp1.x == rs.x);
	CHECK(rp1.f == rs.f);
	CHECK(rp1.violation == rs.violation);
	CHECK(rp1.pareto == rs.pareto);
	CHECK(rp2.f == rs.f);
	CHECK(rp2.violation == rs.violation);

	size_t failed = 0;
	for (size_t i = 0; i < rs.x.size(); ++i)
		if (rs.x[i][0] > 0.9)
		{
			++failed;
			CHECK(std::isinf(rp1.f[i][0]));
			CHECK(rp1.violation[i] > 0.0);
		}
	CHECK(failed > 0);
}

// Same regression through the Model adapter: an objective that throws is a failed point, serial and parallel.
static void testModelFailedEvaluationSerialVsParallel()
{
	auto block = AnalysisParametersBlock::create();
	block->addParameter("x0", 0.0, 1.0);
	block->addObjective("f1", AnalysisObjective::MIN_);

	std::function<bool(shared_ptr<AnalysisParametersBlock>&, int)> objf =
		[](shared_ptr<AnalysisParametersBlock>& b, int i) -> bool
	{
		double x0 = b->getValue("x0", i);
		if (x0 > 0.9)
			throw runtime_error("objective threw");
		b->setObjective("f1", x0, i);
		return true;
	};

	Model model;
	model.setBlock(block);
	model.setObjf(objf);

	Explorer serial(Explorer::Method::FullFactorial, 31);
	Result rs = model.run(serial);

	Explorer parallel(Explorer::Method::FullFactorial, 31);
	parallel.setThreads(4);
	Result rp = model.run(parallel);

	CHECK(rp.x == rs.x);
	CHECK(rp.f == rs.f);
	CHECK(rp.violation == rs.violation);
	CHECK(rp.pareto == rs.pareto);

	size_t failed = 0;
	for (size_t i = 0; i < rp.x.size(); ++i)
		if (rp.x[i][0] > 0.9)
		{
			++failed;
			CHECK(std::isinf(rp.f[i][0]));
			CHECK(rp.violation[i] > 0.0);
		}
	CHECK(failed > 0);
	CHECK(block->getNumSamples() == 0);  // the block itself is still untouched
}

int main()
{
	testPareto();
	testProblemValidation();
	testExplorerFullFactorial();
	testExplorerLatinHypercubeRegression();
	testExplorerRandomSampling();
	testGeneratorRepeatedCall();
	testSingleLevelContinuous();
	testNsga2ZDT1();
	testNsga2LotzExactFront();
	testNsga2Deterministic();
	testNsga2DefaultMutationIndex();
	testNsga2LotzBudget();
	testCrowdingDistance();
	testConstraint();
	testFailedEvaluation();
	testFailedEvaluationSerialVsParallel();
	testModelFailedEvaluationSerialVsParallel();
	testRobustDesign();
	testRobustDesignFailedPerturbations();
	testRobustDesignAllPerturbationsFail();
	testModelAdapter();

	if (failures == 0)
		cout << "test_algorithms: all checks passed" << endl;
	else
		cout << "test_algorithms: " << failures << " check(s) failed" << endl;
	return failures == 0 ? 0 : 1;
}
