// Oracle test: runs NSGA-II-cpp (3rdParty/NSGA-II-cpp) on LOTZ and checks that its final
// population covers the exact Pareto front.
//
// Exact front of LOTZ with n bits: f1 = leading ones, f2 = trailing zeros. Any string has
// f1 + f2 <= n, and the strings 1^i 0^(n-i) reach every value (i, n-i) for i = 0..n,
// so the front has exactly n + 1 points.
//
// Exit code 0 when every front point is covered, 1 otherwise.
#include <cstdio>
#include <set>
#include <utility>
#include "benchmark.h"
#include "nsga2.h"
#include "utils.h"

int main()
{
	const std::size_t n = 20;   // bits
	const std::size_t N = 40;   // population size

	auto f = [](const nsga2::individual_t& x) { return benchmark::mlotz(2, x); };
	nsga2::NSGA2 alg(n, 2, N, f, 7u);
	auto population = alg.run(end_criteria::max_iterations(1000));

	std::set<std::pair<int, int>> reached;
	for (const auto& x : population)
	{
		auto v = benchmark::mlotz(2, x);
		reached.insert({ static_cast<int>(v[0]), static_cast<int>(v[1]) });
	}

	std::size_t covered = 0;
	for (std::size_t i = 0; i <= n; ++i)
		if (reached.count({ static_cast<int>(i), static_cast<int>(n - i) }))
			++covered;

	std::printf("oracle_nsga2_cpp: front covered %zu of %zu points\n", covered, n + 1);
	return covered == n + 1 ? 0 : 1;
}
