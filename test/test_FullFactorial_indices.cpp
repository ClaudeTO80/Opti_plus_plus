// Regression test for the Full Factorial design: the generated table must match an
// independent oracle. Row order is the standard (Yates) order: the first variable varies
// fastest and the last one slowest.
#include <cmath>
#include <cstdio>
#include <functional>
#include <memory>
#include <vector>
#include "Optipp.h"

using namespace std;
using namespace AnalysisGenerator;

int main()
{
	auto block = AnalysisParametersBlock::create();
	// Levels: a = 2 (discrete), b = 3 (continuous in [0,1]), c = 3 (discrete).
	block->addParameter("a", vector<double>{10, 20});
	block->addParameter("b", 0, 1);
	block->addParameter("c", vector<double>{7, 8, 9});
	block->addObjective("o1", AnalysisObjective::MIN_);

	auto gen = make_shared<FullFactorial>(block);
	gen->setOption("b", "3");

	// Expected table, built from the definition of the full factorial design (standard order).
	const vector<double> aVals{10, 20}, cVals{7, 8, 9};
	const vector<double> bVals{0.0, 0.5, 1.0};
	vector<vector<double>> expected;
	for (size_t i = 0; i < aVals.size() * bVals.size() * cVals.size(); ++i)
		expected.push_back({ aVals[i % 2], bVals[(i / 2) % 3], cVals[i / 6] });

	if (!gen->generate())
	{
		printf("FAIL: generate() returned false\n");
		return 1;
	}
	const auto& got = gen->getMatrix();

	int failures = 0;
	if (got.size() != expected.size())
	{
		printf("FAIL: expected %zu rows, got %zu\n", expected.size(), got.size());
		return 1;
	}
	for (size_t i = 0; i < expected.size(); ++i)
	{
		for (size_t j = 0; j < 3; ++j)
		{
			if (fabs(got[i][j] - expected[i][j]) > 1e-12)
			{
				printf("FAIL: row %zu col %zu: expected %g, got %g\n", i, j, expected[i][j], got[i][j]);
				++failures;
			}
		}
	}

	// Calling generate() again must give the same table (levels are rebuilt on each call).
	gen->generate();
	if (gen->getMatrix().size() != expected.size())
	{
		printf("FAIL: second generate() changed the number of rows\n");
		++failures;
	}

	if (failures)
		return 1;
	printf("PASS: full factorial table matches the oracle (%zu rows)\n", expected.size());
	return 0;
}
