#pragma once
// Closed-form test functions for the optimisers of Opti++ (see test/test_benchmark_functions.cpp).
// Every function returns an AnalysisGenerator::Problem. Only explicit formulas are used: no rotations,
// no compositions, no instances read from files.
//
// Constraints follow the library convention g(x) <= 0 when satisfied. Literature constraints written as
// h(x) >= 0 are converted to -h(x) <= 0, and an equality constraint is not used.
//
// Known optima are recorded in each comment and are used by the tests as reference values.
#include <cmath>
#include <cstddef>
#include <utility>
#include <vector>
#include "Problem.h"

namespace TestFunctions
{
	using AnalysisGenerator::Evaluation;
	using AnalysisGenerator::Problem;
	using AnalysisGenerator::Sense;

	constexpr double kPi = 3.14159265358979323846;
	constexpr double kE = 2.71828182845904523536;

	namespace detail
	{
		/// Box with the same interval for every variable.
		inline std::vector<std::pair<double, double>> box(std::size_t n, double lb, double ub)
		{
			return std::vector<std::pair<double, double>>(n, { lb, ub });
		}

		inline Evaluation single(double f)
		{
			Evaluation e;
			e.objectives = { f };
			return e;
		}

		inline Evaluation pair(double f1, double f2)
		{
			Evaluation e;
			e.objectives = { f1, f2 };
			return e;
		}
	}

	// ---------------------------------------------------------------------------------------------
	// 1. Single objective, continuous, unconstrained.
	// ---------------------------------------------------------------------------------------------

	/// Sphere: sum x_i^2. Global minimum 0 at x = 0. Bounds [-5.12, 5.12].
	inline Problem sphere(std::size_t n)
	{
		return Problem(detail::box(n, -5.12, 5.12), { Sense::Minimize }, 0,
		               [](const std::vector<double>& x) {
			               double s = 0.0;
			               for (double v : x) s += v * v;
			               return detail::single(s);
		               });
	}

	/// Rosenbrock: sum_{i<n} [100 (x_{i+1} - x_i^2)^2 + (1 - x_i)^2]. Global minimum 0 at x = 1. Bounds [-2.048, 2.048].
	inline Problem rosenbrock(std::size_t n)
	{
		return Problem(detail::box(n, -2.048, 2.048), { Sense::Minimize }, 0,
		               [](const std::vector<double>& x) {
			               double s = 0.0;
			               for (std::size_t i = 0; i + 1 < x.size(); ++i)
			               {
				               const double a = x[i + 1] - x[i] * x[i];
				               const double b = 1.0 - x[i];
				               s += 100.0 * a * a + b * b;
			               }
			               return detail::single(s);
		               });
	}

	/// Ellipsoidal: sum 10^{6 (i-1)/(n-1)} x_i^2 (requires n >= 2). Global minimum 0 at x = 0. Bounds [-5.12, 5.12].
	inline Problem ellipsoid(std::size_t n)
	{
		return Problem(detail::box(n, -5.12, 5.12), { Sense::Minimize }, 0,
		               [n](const std::vector<double>& x) {
			               double s = 0.0;
			               for (std::size_t i = 0; i < n; ++i)
			               {
				               const double w = std::pow(10.0, 6.0 * double(i) / double(n - 1));
				               s += w * x[i] * x[i];
			               }
			               return detail::single(s);
		               });
	}

	/// Rastrigin: 10 n + sum [x_i^2 - 10 cos(2 pi x_i)]. Global minimum 0 at x = 0. Bounds [-5.12, 5.12].
	inline Problem rastrigin(std::size_t n)
	{
		return Problem(detail::box(n, -5.12, 5.12), { Sense::Minimize }, 0,
		               [n](const std::vector<double>& x) {
			               double s = 10.0 * double(n);
			               for (double v : x) s += v * v - 10.0 * std::cos(2.0 * kPi * v);
			               return detail::single(s);
		               });
	}

	/// Ackley: -20 exp(-0.2 sqrt(mean x^2)) - exp(mean cos(2 pi x)) + 20 + e. Global minimum 0 at x = 0. Bounds [-32.768, 32.768].
	inline Problem ackley(std::size_t n)
	{
		return Problem(detail::box(n, -32.768, 32.768), { Sense::Minimize }, 0,
		               [n](const std::vector<double>& x) {
			               double sq = 0.0, cs = 0.0;
			               for (double v : x)
			               {
				               sq += v * v;
				               cs += std::cos(2.0 * kPi * v);
			               }
			               const double dn = double(n);
			               const double f = -20.0 * std::exp(-0.2 * std::sqrt(sq / dn)) - std::exp(cs / dn) + 20.0 + kE;
			               return detail::single(f);
		               });
	}

	/// Griewank: 1 + sum x_i^2 / 4000 - prod cos(x_i / sqrt(i)). Global minimum 0 at x = 0. Bounds [-600, 600].
	inline Problem griewank(std::size_t n)
	{
		return Problem(detail::box(n, -600.0, 600.0), { Sense::Minimize }, 0,
		               [](const std::vector<double>& x) {
			               double s = 0.0, p = 1.0;
			               for (std::size_t i = 0; i < x.size(); ++i)
			               {
				               s += x[i] * x[i];
				               p *= std::cos(x[i] / std::sqrt(double(i + 1)));
			               }
			               return detail::single(1.0 + s / 4000.0 - p);
		               });
	}

	/// Schwefel 2.26: 418.9829 n - sum x_i sin(sqrt|x_i|). Global minimum 0 at x_i = 420.9687. Bounds [-500, 500].
	inline Problem schwefel226(std::size_t n)
	{
		return Problem(detail::box(n, -500.0, 500.0), { Sense::Minimize }, 0,
		               [n](const std::vector<double>& x) {
			               double s = 418.9829 * double(n);
			               for (double v : x) s -= v * std::sin(std::sqrt(std::fabs(v)));
			               return detail::single(s);
		               });
	}

	// ---------------------------------------------------------------------------------------------
	// 2. Several local and global minima (2D, explicit formulas).
	// ---------------------------------------------------------------------------------------------

	/// Himmelblau: (x^2 + y - 11)^2 + (x + y^2 - 7)^2. Four global minima with f = 0, e.g. (3, 2). Bounds [-5, 5]^2.
	inline Problem himmelblau()
	{
		return Problem(detail::box(2, -5.0, 5.0), { Sense::Minimize }, 0,
		               [](const std::vector<double>& x) {
			               const double a = x[0] * x[0] + x[1] - 11.0;
			               const double b = x[0] + x[1] * x[1] - 7.0;
			               return detail::single(a * a + b * b);
		               });
	}

	/// Six-hump camel: (4 - 2.1 x^2 + x^4 / 3) x^2 + x y + (-4 + 4 y^2) y^2. Global minimum -1.0316285 at
	/// (0.0898, -0.7126) and (-0.0898, 0.7126). Bounds x in [-3, 3], y in [-2, 2].
	inline Problem sixHumpCamel()
	{
		return Problem({ { -3.0, 3.0 }, { -2.0, 2.0 } }, { Sense::Minimize }, 0,
		               [](const std::vector<double>& v) {
			               const double x = v[0], y = v[1];
			               const double f = (4.0 - 2.1 * x * x + x * x * x * x / 3.0) * x * x + x * y + (-4.0 + 4.0 * y * y) * y * y;
			               return detail::single(f);
		               });
	}

	/// Branin: (y - 5.1 x^2 / (4 pi^2) + 5 x / pi - 6)^2 + 10 (1 - 1 / (8 pi)) cos x + 10.
	/// Three global minima with f = 0.397887, e.g. (pi, 2.275). Bounds x in [-5, 10], y in [0, 15].
	inline Problem branin()
	{
		return Problem({ { -5.0, 10.0 }, { 0.0, 15.0 } }, { Sense::Minimize }, 0,
		               [](const std::vector<double>& v) {
			               const double x = v[0], y = v[1];
			               const double a = y - 5.1 * x * x / (4.0 * kPi * kPi) + 5.0 * x / kPi - 6.0;
			               const double f = a * a + 10.0 * (1.0 - 1.0 / (8.0 * kPi)) * std::cos(x) + 10.0;
			               return detail::single(f);
		               });
	}

	/// Shubert: (sum_{i=1..5} i cos((i+1) x + i)) (sum_{i=1..5} i cos((i+1) y + i)).
	/// Global minimum -186.7309 (18 minima). Bounds [-10, 10]^2.
	inline Problem shubert()
	{
		return Problem(detail::box(2, -10.0, 10.0), { Sense::Minimize }, 0,
		               [](const std::vector<double>& v) {
			               double sx = 0.0, sy = 0.0;
			               for (int i = 1; i <= 5; ++i)
			               {
				               sx += i * std::cos((i + 1) * v[0] + i);
				               sy += i * std::cos((i + 1) * v[1] + i);
			               }
			               return detail::single(sx * sy);
		               });
	}

	// ---------------------------------------------------------------------------------------------
	// 3. Constrained (explicit constraints, g(x) <= 0 when satisfied).
	// ---------------------------------------------------------------------------------------------

	/// Disc: (x1 - 3)^2 + (x2 - 2)^2 subject to x1^2 + x2^2 <= 4. The optimum lies on the boundary at
	/// (6, 4) / sqrt(13) with f = (sqrt(13) - 2)^2 = 2.577793. Bounds [-2, 2]^2.
	inline Problem discDisk()
	{
		return Problem(detail::box(2, -2.0, 2.0), { Sense::Minimize }, 1,
		               [](const std::vector<double>& x) {
			               Evaluation e;
			               e.objectives = { (x[0] - 3.0) * (x[0] - 3.0) + (x[1] - 2.0) * (x[1] - 2.0) };
			               e.constraints = { x[0] * x[0] + x[1] * x[1] - 4.0 };
			               return e;
		               });
	}

	/// Mishra's Bird with the constraint (x + 5)^2 + (y + 5)^2 < 25, written as g <= 0.
	/// Constrained minimum -106.7645 at (-3.1302468, -1.5821422). Bounds [-10, 0]^2.
	inline Problem mishraBird()
	{
		return Problem(detail::box(2, -10.0, 0.0), { Sense::Minimize }, 1,
		               [](const std::vector<double>& v) {
			               const double x = v[0], y = v[1];
			               Evaluation e;
			               e.objectives = { std::sin(y) * std::exp((1.0 - std::cos(x)) * (1.0 - std::cos(x)))
			                                + std::cos(x) * std::exp((1.0 - std::sin(y)) * (1.0 - std::sin(y)))
			                                + (x - y) * (x - y) };
			               e.constraints = { (x + 5.0) * (x + 5.0) + (y + 5.0) * (y + 5.0) - 25.0 };
			               return e;
		               });
	}

	/// G06 (Michalewicz et al.): (x1 - 10)^3 + (x2 - 20)^3. Constraints (x1 - 5)^2 + (x2 - 5)^2 >= 100 and
	/// (x1 - 6)^2 + (x2 - 5)^2 <= 82.81, written as g <= 0. Optimum -6961.81381 at (14.095, 0.84296).
	/// Bounds x1 in [13, 100], x2 in [0, 100].
	inline Problem g06()
	{
		return Problem({ { 13.0, 100.0 }, { 0.0, 100.0 } }, { Sense::Minimize }, 2,
		               [](const std::vector<double>& x) {
			               Evaluation e;
			               const double a = x[0] - 10.0, b = x[1] - 20.0;
			               e.objectives = { a * a * a + b * b * b };
			               e.constraints = {
				               100.0 - (x[0] - 5.0) * (x[0] - 5.0) - (x[1] - 5.0) * (x[1] - 5.0),
				               (x[0] - 6.0) * (x[0] - 6.0) + (x[1] - 5.0) * (x[1] - 5.0) - 82.81
			               };
			               return e;
		               });
	}

	// ---------------------------------------------------------------------------------------------
	// 4. Multi-objective, continuous.
	// ---------------------------------------------------------------------------------------------

	/// Schaffer N.1: f1 = x^2, f2 = (x - 2)^2. Pareto set x in [0, 2], convex front f2 = (sqrt(f1) - 2)^2.
	/// Bounds [-10, 10] (the optimal set is inside).
	inline Problem schaffer1()
	{
		return Problem(detail::box(1, -10.0, 10.0), { Sense::Minimize, Sense::Minimize }, 0,
		               [](const std::vector<double>& x) {
			               return detail::pair(x[0] * x[0], (x[0] - 2.0) * (x[0] - 2.0));
		               });
	}

	/// Kursawe: f1 = sum_{i<n} -10 exp(-0.2 sqrt(x_i^2 + x_{i+1}^2)), f2 = sum_i (|x_i|^0.8 + 5 sin(x_i^3)).
	/// Disconnected, non-convex front. Bounds [-5, 5]^n. No closed-form reference front is used in the tests.
	inline Problem kursawe(std::size_t n)
	{
		return Problem(detail::box(n, -5.0, 5.0), { Sense::Minimize, Sense::Minimize }, 0,
		               [n](const std::vector<double>& x) {
			               double f1 = 0.0, f2 = 0.0;
			               for (std::size_t i = 0; i + 1 < n; ++i)
			                   f1 += -10.0 * std::exp(-0.2 * std::sqrt(x[i] * x[i] + x[i + 1] * x[i + 1]));
			               for (std::size_t i = 0; i < n; ++i)
			                   f2 += std::pow(std::fabs(x[i]), 0.8) + 5.0 * std::sin(x[i] * x[i] * x[i]);
			               return detail::pair(f1, f2);
		               });
	}

	/// ZDT family (Zitzler, Deb, Thiele 2000), n variables in [0, 1]. g = 1 + 9/(n-1) sum_{i>=2} x_i.
	/// Pareto front when g = 1:
	///   ZDT1: f2 = 1 - sqrt(f1)            (convex)
	///   ZDT2: f2 = 1 - f1^2                (concave)
	///   ZDT3: f2 = 1 - sqrt(f1) - f1 sin(10 pi f1)  (disconnected, f1 in [0, 1])
	enum class Zdt { Zdt1, Zdt2, Zdt3 };

	inline Problem zdt(Zdt kind, std::size_t n)
	{
		return Problem(detail::box(n, 0.0, 1.0), { Sense::Minimize, Sense::Minimize }, 0,
		               [kind, n](const std::vector<double>& x) {
			               double sum = 0.0;
			               for (std::size_t i = 1; i < n; ++i) sum += x[i];
			               const double g = 1.0 + 9.0 * sum / double(n - 1);
			               const double r = x[0] / g;
			               double h = 0.0;
			               switch (kind)
			               {
			               case Zdt::Zdt1: h = 1.0 - std::sqrt(r); break;
			               case Zdt::Zdt2: h = 1.0 - r * r; break;
			               case Zdt::Zdt3: h = 1.0 - std::sqrt(r) - r * std::sin(10.0 * kPi * x[0]); break;
			               }
			               return detail::pair(x[0], g * h);
		               });
	}

	/// Front value f2 of a ZDT problem at f1 when g = 1: the reference used by the tests.
	inline double zdtFrontF2(Zdt kind, double f1)
	{
		switch (kind)
		{
		case Zdt::Zdt1: return 1.0 - std::sqrt(f1);
		case Zdt::Zdt2: return 1.0 - f1 * f1;
		case Zdt::Zdt3: return 1.0 - std::sqrt(f1) - f1 * std::sin(10.0 * kPi * f1);
		}
		return 0.0;
	}
}
