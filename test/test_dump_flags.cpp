// Regression test for the dump flags OPTIPP_DUMP_FEAS and OPTIPP_DUMP_PARETO.
// Checks the number of rows written against an oracle built in the test itself.
#include <cstdio>
#include <fstream>
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include "Model.h"
#include "FullFactorial.h"

using namespace std;
using namespace AnalysisGenerator;

namespace
{
	// Counts data rows in a dump file (header excluded).
	int countRows(const string& file)
	{
		ifstream ifs(file);
		string line;
		int n = -1;  // first line is the header
		while (getline(ifs, line))
			++n;
		return n;
	}

	struct Point { double o1, o2; bool feasible; };

	// Brute-force non-dominated set: o1 MIN, o2 MAX.
	int oracleParetoCount(const vector<Point>& pts)
	{
		int count = 0;
		for (size_t i = 0; i < pts.size(); ++i)
		{
			bool dominated = false;
			for (size_t k = 0; k < pts.size() && !dominated; ++k)
			{
				if (k == i) continue;
				bool notWorse = pts[k].o1 <= pts[i].o1 && pts[k].o2 >= pts[i].o2;
				bool better = pts[k].o1 < pts[i].o1 || pts[k].o2 > pts[i].o2;
				dominated = notWorse && better;
			}
			if (!dominated) ++count;
		}
		return count;
	}
}

int main()
{
	// Pareto part: no constraints, so the oracle is independent of feasibility.
	{
		auto block = AnalysisParametersBlock::create();
		block->addParameter("x", 0, 4);
		block->addParameter("z", 0, 4);
		block->addObjective("o1", AnalysisObjective::MIN_);
		block->addObjective("o2", AnalysisObjective::MAX_);

		shared_ptr<Generator> gen(new FullFactorial(block));
		gen->setOption("x", "5");
		gen->setOption("z", "5");

		Model model(gen);
		model.setObjf([](shared_ptr<AnalysisParametersBlock>& b, int i) -> bool
		{
			auto x = b->getValue("x", i);
			auto z = b->getValue("z", i);
			b->setObjective("o1", x + z, i);
			b->setObjective("o2", x - z, i);
			return true;
		});
		model.run();

		// Oracle uses the objective values stored in the block.
		vector<Point> fromBlock;
		for (int i = 0; i < 25; ++i)
			fromBlock.push_back({ block->getSampleObjectives(i)->getValues()[0],
			                      block->getSampleObjectives(i)->getValues()[1], true });

		model.dumpSamples("dump_pareto.txt", OPTIPP_DUMP_PARETO);
		int expected = oracleParetoCount(fromBlock);
		int got = countRows("dump_pareto.txt");
		if (got != expected)
		{
			printf("FAIL: OPTIPP_DUMP_PARETO wrote %d rows, oracle expects %d\n", got, expected);
			return 1;
		}

		model.dumpSamples("dump_none.txt", 0);
		if (countRows("dump_none.txt") != 25)
		{
			printf("FAIL: opts=0 must write all 25 samples\n");
			return 1;
		}
	}

	// Feasibility part: constraint x + z <= 4 on an unconstrained-objective block.
	{
		auto block = AnalysisParametersBlock::create();
		block->addParameter("x", 0, 4);
		block->addParameter("z", 0, 4);
		block->addObjective("o1", AnalysisObjective::MIN_);
		block->addConstraint("c1", -100, 4);

		shared_ptr<Generator> gen(new FullFactorial(block));
		gen->setOption("x", "5");
		gen->setOption("z", "5");

		Model model(gen);
		model.setObjf([](shared_ptr<AnalysisParametersBlock>& b, int i) -> bool
		{
			auto x = b->getValue("x", i);
			auto z = b->getValue("z", i);
			b->setObjective("o1", x + z, i);
			b->setConstraint("c1", x + z, i);
			return true;
		});
		model.run();

		int expectedFeasible = 0;
		for (int x = 0; x < 5; ++x)
			for (int z = 0; z < 5; ++z)
				if (x + z <= 4)
					++expectedFeasible;

		model.dumpSamples("dump_feas.txt", OPTIPP_DUMP_FEAS);
		int got = countRows("dump_feas.txt");
		if (got != expectedFeasible)
		{
			printf("FAIL: OPTIPP_DUMP_FEAS wrote %d rows, oracle expects %d\n", got, expectedFeasible);
			return 1;
		}
	}

	printf("PASS: dump flags OPTIPP_DUMP_FEAS and OPTIPP_DUMP_PARETO\n");
	return 0;
}
