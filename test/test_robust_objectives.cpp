// Regression test: robust design adds mean_/stdvar_ objectives once, even when run() is called again.
#include <cstdio>
#include <memory>
#include <vector>
#include "Model.h"
#include "FullFactorial.h"

using namespace std;
using namespace AnalysisGenerator;

int main()
{
	auto block = AnalysisParametersBlock::create();
	auto x = block->addParameter("x", 0, 1);
	x->stdDeviation(0.05, AnalysisParameter::deviationType::ABSOLUTE_);
	block->addObjective("o1", AnalysisObjective::MIN_);

	shared_ptr<Generator> gen(new FullFactorial(block));
	gen->setOption("x", "2");

	Model model(gen);
	model.setObjf([](shared_ptr<AnalysisParametersBlock>& b, int i) -> bool
	{
		b->setObjective("o1", b->getValue("x", i), i);
		return true;
	});
	model.setRobustDesign(true, 3);

	model.run();
	const size_t afterFirst = block->getObjectives().size();
	model.run();
	const size_t afterSecond = block->getObjectives().size();

	if (afterFirst != 3 || afterSecond != 3)
	{
		printf("FAIL: expected 3 objectives (o1, mean_o1, stdvar_o1), got %zu after first and %zu after second run\n",
		       afterFirst, afterSecond);
		return 1;
	}
	printf("PASS: robust design objectives are not duplicated on repeated run()\n");
	return 0;
}
