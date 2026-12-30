// Tests of the Stochastic Design Improvement technique (Sdi): convergence on a convex problem,
// feasibility handling, determinism for a fixed seed, parameter validation, and the sensitivity maps.
#include <cmath>
#include <limits>
#include <cstdio>
#include <stdexcept>
#include <vector>

#include <span>
#include <algorithm>

#include "Problem.h"
#include "Sdi.h"
#include "numina/statistics.hpp"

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

	// Correlated screening: the screening points carry the requested rank correlation between variables.
	// Problem with two variables and one objective; only the screening points are used (iterations = 0).
	auto sum2 = [] {
		std::vector<std::pair<double, double>> bounds(2, { -5.0, 5.0 });
		auto f = [](const std::vector<double>& x) {
			Evaluation e;
			e.objectives = { x[0] + x[1] };
			return e;
		};
		return Problem(bounds, { Sense::Minimize }, 0, f);
	};
	auto pairSpearman = [](const Result& r) {
		std::vector<double> a, b;
		for (std::size_t i = 0; i < 300; ++i)
		{
			a.push_back(r.x[i][0]);
			b.push_back(r.x[i][1]);
		}
		return *numina::statistics::spearman_correlation(std::span<const double>(a), std::span<const double>(b));
	};
	{
		auto problem = sum2();
		SdiParameters p({ 0.0 });
		p.initialSamples = 300;
		p.iterations = 0;
		p.screening = ScreeningDesign::Ulhs;
		Sdi sdi(p);
		sdi.setSeed(9);
		Result r = sdi.run(problem);
		CHECK(r.x.size() == 300);
		const double rho = pairSpearman(r);
		std::printf("sdi screening ULHS: spearman(x0, x1) = %.4f\n", rho);
		CHECK(std::abs(rho) < 0.03);
	}
	{
		auto problem = sum2();
		SdiParameters p({ 0.0 });
		p.initialSamples = 300;
		p.iterations = 0;
		p.screening = ScreeningDesign::ImanConover;
		p.screeningCorrelation = { { 1.0, 0.7 }, { 0.7, 1.0 } };
		Sdi sdi(p);
		sdi.setSeed(9);
		Result r = sdi.run(problem);
		const double rho = pairSpearman(r);
		std::printf("sdi screening Iman-Conover: spearman(x0, x1) = %.4f (target 0.7)\n", rho);
		CHECK(std::abs(rho - 0.7) < 0.07);
	}
	{
		// Invalid screening setups are rejected before any evaluation.
		SdiParameters wrongSize({ 0.0 });
		wrongSize.screening = ScreeningDesign::ImanConover;
		wrongSize.screeningCorrelation = { { 1.0 } };
		SdiParameters tooFewSamples({ 0.0 });
		tooFewSamples.screening = ScreeningDesign::Ulhs;
		tooFewSamples.initialSamples = 2;
		int evaluations = 0;
		auto counted = [&evaluations](const std::vector<double>& x) {
			++evaluations;
			Evaluation e;
			e.objectives = { x[0] };
			return e;
		};
		Problem counting({ { -1.0, 1.0 }, { -1.0, 1.0 } }, { Sense::Minimize }, 0, counted);
		bool rejectedSize = false, rejectedSamples = false;
		try { Sdi s(wrongSize); (void)s.run(counting); } catch (const std::invalid_argument&) { rejectedSize = true; }
		try { Sdi s(tooFewSamples); (void)s.run(counting); } catch (const std::invalid_argument&) { rejectedSamples = true; }
		CHECK(rejectedSize);
		CHECK(rejectedSamples);
		CHECK(evaluations == 0);
	}

	// adaptStep = false keeps the step at initialStep (SDI paper); adaptStep = true moves it.
	{
		SdiParameters fixed({ 0.0 });
		fixed.adaptStep = false;
		fixed.iterations = 4;
		Sdi s(fixed);
		s.setSeed(2);
		(void)s.run(sphere(2, 5.0));
		CHECK(s.finalStep() == fixed.initialStep);

		SdiParameters adaptive({ 0.0 });
		adaptive.iterations = 4;
		Sdi t(adaptive);
		t.setSeed(2);
		(void)t.run(sphere(2, 5.0));
		CHECK(t.finalStep() != adaptive.initialStep);
	}

	// Failed evaluations (NaN objective for x0 > 0.5) are counted, not silently dropped.
	{
		std::vector<std::pair<double, double>> bounds{ { -1.0, 1.0 }, { -1.0, 1.0 } };
		auto f = [](const std::vector<double>& x) {
			Evaluation e;
			e.objectives = { x[0] > 0.5 ? std::numeric_limits<double>::quiet_NaN() : x[0] * x[0] + x[1] * x[1] };
			return e;
		};
		Problem problem(bounds, { Sense::Minimize }, 0, f);
		SdiParameters p({ 0.0 });
		p.iterations = 3;
		Sdi s(p);
		s.setSeed(9);
		Result r = s.run(problem);
		std::size_t nonFinite = 0;
		for (const auto& row : r.f)
			if (!std::isfinite(row[0]))
				++nonFinite;
		std::printf("failures: counted %zu, non-finite rows %zu\n", s.failedEvaluations(), nonFinite);
		CHECK(nonFinite > 0);
		CHECK(s.failedEvaluations() == nonFinite);

		// verify() around a point near the failing region reports the failures it meets.
		VerificationResult v = s.verify(problem, { 0.45, 0.0 }, 100, 0.2, 4);
		CHECK(v.samples == 100);
		CHECK(v.failed > 0);
		CHECK(v.failed + (v.samples - v.failed) == v.samples);
	}

	// verify() on the sphere: mean near f(centre), positive spread, no failure, reproducible with the seed.
	{
		Sdi s(SdiParameters({ 0.0 }));
		auto problem = sphere(2, 5.0);
		VerificationResult a = s.verify(problem, { 1.0, 0.0 }, 100, 0.01, 3);
		VerificationResult b = s.verify(problem, { 1.0, 0.0 }, 100, 0.01, 3);
		std::printf("verify sphere at (1,0): mean %.4f, stddev %.4f, cov %.4f\n", a.mean[0], a.stddev[0], a.cov[0]);
		CHECK(a.failed == 0);
		CHECK(a.infeasible == 0);
		CHECK(std::abs(a.mean[0] - 1.0) < 0.1);
		CHECK(a.stddev[0] > 0.0);
		CHECK(a.cov[0] == a.stddev[0] / std::abs(a.mean[0]));
		CHECK(a.mean == b.mean);

		bool threw = false;
		try {
			(void)s.verify(problem, { 1.0 }, 100, 0.01, 3);
		} catch (const std::invalid_argument&) {
			threw = true;
		}
		CHECK(threw);
	}

	// targetQuantiles: linear interpolation over the usable points; failed points are excluded.
	{
		Result r;
		r.x = { { 0.0 }, { 0.0 }, { 0.0 }, { 0.0 }, { 0.0 }, { 0.0 } };
		r.f = { { 1.0 }, { 2.0 }, { 3.0 }, { 4.0 }, { 5.0 }, { std::numeric_limits<double>::infinity() } };
		CHECK(Sdi::targetQuantiles(r, 0.0)[0] == 1.0);
		CHECK(Sdi::targetQuantiles(r, 0.5)[0] == 3.0);
		CHECK(Sdi::targetQuantiles(r, 1.0)[0] == 5.0);
		CHECK(std::abs(Sdi::targetQuantiles(r, 0.1)[0] - 1.4) < 1e-12);

		Result none;
		none.f = { { std::numeric_limits<double>::infinity() } };
		none.x = { { 0.0 } };
		CHECK(std::isnan(Sdi::targetQuantiles(none, 0.5)[0]));

		bool threw = false;
		try {
			(void)Sdi::targetQuantiles(r, 1.5);
		} catch (const std::invalid_argument&) {
			threw = true;
		}
		CHECK(threw);
	}

	std::printf("%d checks, %d failures\n", g_checks, g_failures);
	return g_failures == 0 ? 0 : 1;
}
