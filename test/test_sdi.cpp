// Tests of the Stochastic Design Improvement technique (Sdi): convergence on a convex problem,
// feasibility handling, determinism for a fixed seed, parameter validation, and the sensitivity maps.
#include <cmath>
#include <cstdio>
#include <stdexcept>
#include <vector>

#include "Problem.h"
#include "Sdi.h"

using namespace AnalysisGenerator;

namespace
{
	int g_failures = 0;
	int g_checks = 0;

#define CHECK(cond)                                                                       \
	do {                                                                                  \
		++g_checks;                                                                       \
		if (!(cond)) {                                                                    \
			++g_failures;                                                                 \
			std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
		}                                                                                 \
	} while (0)

	double norm(const std::vector<double>& x)
	{
		double s = 0.0;
		for (double v : x)
			s += v * v;
		return std::sqrt(s);
	}

	Problem sphere(std::size_t dim, double bound, std::size_t constraints = 0)
	{
		std::vector<std::pair<double, double>> bounds(dim, { -bound, bound });
		auto f = [constraints](const std::vector<double>& x) {
			Evaluation e;
			double s = 0.0;
			for (double v : x)
				s += v * v;
			e.objectives = { s };
			if (constraints > 0)
				e.constraints = { 1.0 - x[0] }; // feasible when x0 >= 1
			return e;
		};
		return Problem(bounds, { Sense::Minimize }, constraints, f);
	}
}

int main()
{
	// Convergence on a 4-D sphere with target 0: the best point should approach the origin.
	{
		auto problem = sphere(4, 5.0);
		SdiParameters p({ 0.0 });
		p.iterations = 10;
		Sdi sdi(p);
		sdi.setSeed(7);
		Result r = sdi.run(problem);
		double best = 1e300;
		for (const auto& x : r.x)
			best = std::min(best, norm(x));
		std::printf("sphere 4-D: evaluations %zu, closest point at distance %.4f from the origin\n", r.x.size(), best);
		// Screening (100) plus whole batches of 16; a stagnation stop may end the run early.
		CHECK(r.x.size() > 100);
		CHECK((r.x.size() - 100) % 16 == 0);
		CHECK(r.x.size() <= 100 + 10 * 16);
		CHECK(best < 0.5);
		CHECK(!r.pareto.empty());
	}

	// Determinism: the same seed gives the same points.
	{
		auto problem = sphere(3, 2.0);
		SdiParameters p({ 0.0 });
		Sdi a(p), b(p);
		a.setSeed(11);
		b.setSeed(11);
		Result ra = a.run(problem), rb = b.run(problem);
		CHECK(ra.x == rb.x);
		CHECK(ra.f == rb.f);
	}

	// Feasibility: x0 >= 1 is required. The best feasible point must satisfy it, and stay near the constrained optimum.
	{
		auto problem = sphere(2, 5.0, 1);
		SdiParameters p({ 0.0 });
		p.iterations = 12;
		Sdi sdi(p);
		sdi.setSeed(3);
		Result r = sdi.run(problem);
		bool any = false;
		double bestF = 1e300;
		for (std::size_t i = 0; i < r.x.size(); ++i)
			if (r.violation[i] == 0.0)
			{
				any = true;
				if (r.x[i][0] < 1.0 - 1e-12)
					CHECK(false);
				bestF = std::min(bestF, r.f[i][0]);
			}
		std::printf("constrained: feasible point found %d, best feasible objective %.4f (optimum 1)\n", any, bestF);
		CHECK(any);
		CHECK(bestF < 1.5);
	}

	// Validation: wrong target size is rejected before any evaluation; invalid values are rejected at construction.
	{
		auto problem = sphere(2, 1.0);
		Sdi sdi(SdiParameters({ 0.0, 0.0 }));
		bool threw = false;
		try {
			(void)sdi.run(problem);
		} catch (const std::invalid_argument&) {
			threw = true;
		}
		CHECK(threw);

		threw = false;
		try {
			SdiParameters bad({ 0.0 });
			bad.batchSize = 1;
			Sdi s(bad);
		} catch (const std::invalid_argument&) {
			threw = true;
		}
		CHECK(threw);
	}

	// Sensitivity on the screening sample only (iterations = 0): the optimisation path itself is not a
	// uniform design, so correlations measured on it would mix the effect of the search with the model.
	// f = 3 x0 + 0.5 x1: x0 must dominate. (f = 3 x0 alone makes the rank correlation matrix singular,
	// so PRCC is undefined there; the NaN is correct and is not tested as a value.)
	{
		std::vector<std::pair<double, double>> bounds{ { -1.0, 1.0 }, { -1.0, 1.0 } };
		auto f = [](const std::vector<double>& x) {
			Evaluation e;
			e.objectives = { 3.0 * x[0] + 0.5 * x[1] };
			return e;
		};
		Problem problem(bounds, { Sense::Minimize }, 0, f);
		SdiParameters p({ -3.0 });
		p.iterations = 0;
		Sdi sdi(p);
		sdi.setSeed(5);
		Result r = sdi.run(problem);
		CHECK(r.x.size() == p.initialSamples);
		auto rho = Sdi::spearmanMap(r);
		auto prcc = Sdi::prccMap(r);
		std::printf("sensitivity: spearman x0 %.4f x1 %.4f | prcc x0 %.4f x1 %.4f\n",
		            rho[0][0], rho[1][0], prcc[0][0], prcc[1][0]);
		CHECK(rho[0][0] > 0.95);
		CHECK(std::abs(rho[1][0]) < 0.5);
		// PRCC controls for the other inputs, not for the output: with independent inputs and an additive model,
		// x1 keeps a high partial coefficient even though its marginal Spearman coefficient is small.
		CHECK(prcc[0][0] > 0.9);
		CHECK(prcc[1][0] > 0.9);
	}

	std::printf("%d checks, %d failures\n", g_checks, g_failures);
	return g_failures == 0 ? 0 : 1;
}
