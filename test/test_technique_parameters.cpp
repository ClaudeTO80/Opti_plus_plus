// Tests of the technique parameter hierarchy: TechniqueParameters (base) and the derived sets
// ExplorerParameters, OptimizerParameters, RobustDesignParameters.
// Plain executable: returns 0 when every check passes.
#include <cmath>
#include <functional>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <vector>
#include "Explorer.h"
#include "Optimizer.h"
#include "RobustDesignAlgorithm.h"
#include "TechniqueParameters.h"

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

// Two-variable, one-objective problem that counts its evaluations.
static Problem countingProblem(size_t& calls)
{
	return Problem({ { 0.0, 1.0 }, { 0.0, 1.0 } }, { Sense::Minimize }, 0,
		[&calls](const vector<double>& x) {
			++calls;
			Evaluation e;
			e.objectives = { x[0] + x[1] };
			return e;
		});
}

static void testTypeAliases()
{
	static_assert(is_same<Explorer::Method, ExplorerParameters::Method>::value, "Explorer::Method must alias the parameter enum");
	static_assert(is_same<OptimizerOptions, OptimizerParameters>::value, "OptimizerOptions must alias OptimizerParameters");
	static_assert(is_base_of<TechniqueParameters, ExplorerParameters>::value, "ExplorerParameters must derive from the base");
	static_assert(is_base_of<TechniqueParameters, OptimizerParameters>::value, "OptimizerParameters must derive from the base");
	static_assert(is_base_of<TechniqueParameters, RobustDesignParameters>::value, "RobustDesignParameters must derive from the base");
}

static void testPolymorphicAccess()
{
	size_t calls = 0;
	Problem p = countingProblem(calls);

	Explorer ex(Explorer::Method::LatinHypercube, 4);
	const TechniqueParameters& base = ex.parameters();
	const auto* ep = dynamic_cast<const ExplorerParameters*>(&base);
	CHECK(ep != nullptr);
	CHECK(ep && ep->size == 4 && ep->method == ExplorerParameters::Method::LatinHypercube);
	CHECK(&base == &ex.options);  // the base reference refers to the public options

	Nsga2 nsga;
	CHECK(dynamic_cast<const OptimizerParameters*>(&nsga.parameters()) != nullptr);

	RobustDesignAlgorithm rd(make_shared<Explorer>(Explorer::Method::FullFactorial, 3), { 0.1, 0.1 }, 5);
	CHECK(dynamic_cast<const RobustDesignParameters*>(&rd.parameters()) != nullptr);

	// validateFor through the base reference reaches the derived override.
	RobustDesignParameters wrongSize({ 0.1 }, 5);
	const TechniqueParameters& baseRd = wrongSize;
	CHECK(throwsInvalid([&] { baseRd.validateFor(p); }, "one entry per variable"));
	CHECK(calls == 0);
}

static void testExplorerParameters()
{
	size_t calls = 0;
	Problem p = countingProblem(calls);

	// The constructor forms and the parameter-set form describe the same explorer.
	Explorer byArgs(Explorer::Method::LatinHypercube, 6);
	byArgs.setSeed(3);
	Explorer byParams(ExplorerParameters(Explorer::Method::LatinHypercube, 6));
	byParams.setSeed(3);
	auto ra = byArgs.run(p);
	auto rb = byParams.run(p);
	CHECK(ra.x == rb.x);
	CHECK(ra.f == rb.f);
	CHECK(ra.x.size() == 6);

	// Zero size is rejected at construction, by the parameter set and by the explorer.
	CHECK(throwsInvalid([] { Explorer e(Explorer::Method::FullFactorial, 0); }, "size must be at least 1"));
	CHECK(throwsInvalid([] { ExplorerParameters(Explorer::Method::FullFactorial, 0).validate(); }, "size must be at least 1"));
	CHECK(throwsInvalid([] { Explorer e(ExplorerParameters(Explorer::Method::FullFactorial, 0)); }, "size must be at least 1"));

	// Options changed after construction are validated by run(), before any evaluation.
	calls = 0;
	Explorer late(Explorer::Method::FullFactorial, 3);
	late.options.size = 0;
	CHECK(throwsInvalid([&] { late.run(p); }, "size must be at least 1"));
	CHECK(calls == 0);
}

static void testOptimizerParameters()
{
	size_t calls = 0;
	Problem p = countingProblem(calls);

	// Defaults are valid.
	CHECK(OptimizerParameters().populationSize == 100);
	OptimizerParameters defaults;
	CHECK(!throwsInvalid([&] { defaults.validate(); }, ""));

	// Population of one individual: rejected by run() before any evaluation.
	Nsga2 small;
	small.options.populationSize = 1;
	CHECK(throwsInvalid([&] { small.run(p); }, "populationSize must be at least 2"));
	CHECK(calls == 0);

	// Probabilities outside [0, 1] and NaN are rejected; a negative mutation probability means the default.
	OptimizerParameters bad;
	bad.crossoverProbability = 1.5;
	CHECK(throwsInvalid([&] { bad.validate(); }, "crossoverProbability"));
	bad = OptimizerParameters();
	bad.crossoverProbability = std::nan("");
	CHECK(throwsInvalid([&] { bad.validate(); }, "crossoverProbability"));
	bad = OptimizerParameters();
	bad.mutationProbability = 2.0;
	CHECK(throwsInvalid([&] { bad.validate(); }, "mutationProbability"));
	bad = OptimizerParameters();
	bad.mutationProbability = -1.0;
	CHECK(!throwsInvalid([&] { bad.validate(); }, "mutationProbability"));

	// Distribution indices must be finite and non-negative.
	bad = OptimizerParameters();
	bad.etaCrossover = -1.0;
	CHECK(throwsInvalid([&] { bad.validate(); }, "etaCrossover"));
	bad = OptimizerParameters();
	bad.etaMutation = std::nan("");
	CHECK(throwsInvalid([&] { bad.validate(); }, "etaMutation"));

	// The former name still works for existing code.
	OptimizerOptions old;
	old.populationSize = 12;
	Nsga2 viaOld;
	viaOld.options = old;
	CHECK(viaOld.options.populationSize == 12);
}

static void testRobustDesignParameters()
{
	size_t calls = 0;
	Problem p = countingProblem(calls);

	// Construction-time checks (no problem needed).
	CHECK(throwsInvalid([] {
		RobustDesignAlgorithm rd(make_shared<Explorer>(Explorer::Method::FullFactorial, 3), { 0.1, 0.1 }, 1);
	}, "at least 2 perturbations"));
	CHECK(throwsInvalid([] {
		RobustDesignAlgorithm rd(make_shared<Explorer>(Explorer::Method::FullFactorial, 3), { 0.1, std::nan("") }, 5);
	}, "finite and non-negative"));
	CHECK(throwsInvalid([] {
		RobustDesignAlgorithm rd(make_shared<Explorer>(Explorer::Method::FullFactorial, 3), { -0.1, 0.1 }, 5);
	}, "finite and non-negative"));
	CHECK(throwsInvalid([] {
		RobustDesignAlgorithm rd(shared_ptr<Algorithm>(), RobustDesignParameters({ 0.1, 0.1 }, 5));
	}, "base algorithm is null"));

	// Sigma with the wrong number of entries: rejected by run(), and the base algorithm does not run.
	RobustDesignAlgorithm wrong(make_shared<Explorer>(Explorer::Method::FullFactorial, 3), { 0.1 }, 5);
	CHECK(throwsInvalid([&] { wrong.run(p); }, "one entry per variable"));
	CHECK(calls == 0);

	// The parameter-set form and the three-argument form give the same result.
	auto baseA = make_shared<Explorer>(Explorer::Method::FullFactorial, 4);
	auto baseB = make_shared<Explorer>(Explorer::Method::FullFactorial, 4);
	RobustDesignAlgorithm byArgs(baseA, { 0.05, 0.02 }, 8);
	byArgs.setSeed(9);
	RobustDesignAlgorithm byParams(baseB, RobustDesignParameters({ 0.05, 0.02 }, 8));
	byParams.setSeed(9);
	Result ra = byArgs.run(p);
	Result rb = byParams.run(p);
	CHECK(ra.x == rb.x);
	CHECK(ra.f == rb.f);
	CHECK(ra.fStd == rb.fStd);

	// An invalid base algorithm is reported by its own run(), through the robust design.
	auto badBase = make_shared<Nsga2>();
	badBase->options.populationSize = 1;
	RobustDesignAlgorithm overBad(badBase, { 0.1, 0.1 }, 5);
	CHECK(throwsInvalid([&] { overBad.run(p); }, "populationSize must be at least 2"));
}

int main()
{
	testTypeAliases();
	testPolymorphicAccess();
	testExplorerParameters();
	testOptimizerParameters();
	testRobustDesignParameters();

	if (failures == 0)
		cout << "test_technique_parameters: all checks passed" << endl;
	else
		cout << "test_technique_parameters: " << failures << " check(s) failed" << endl;
	return failures == 0 ? 0 : 1;
}
