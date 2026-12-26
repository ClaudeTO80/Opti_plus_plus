/**
 * @file external_simulator.cpp
 * @brief Example: optimises objectives computed by an external program (makeExternalFunction, External.h).
 * @details The same executable plays two roles.
 *          - Without arguments it is the driver: it explores a two-variable design space with a Latin hypercube.
 *            Each sample runs this executable again, in its own directory, with the argument "--simulate".
 *          - With "--simulate" it is the simulator: it reads "x0 = ..." and "x1 = ..." from input.txt and writes
 *            the key/value file output.txt with f1, f2 and g1, the values a real external program would produce.
 *          The objectives are f1 = x0^2 + x1^2 and f2 = (x0 - 2)^2 + (x1 - 2)^2, both minimised. The constraint
 *          g1 = x0 + x1 - 1 must be <= 0.
 *          The driver must be started with a path (for example ./exampleExternalSimulator): the simulator is
 *          launched from argv[0].
 */
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "External.h"
#include "Explorer.h"
#include "Optimize.h"

using namespace AnalysisGenerator;

namespace
{
	/// Simulator role: reads input.txt in the current directory and writes output.txt there.
	int runSimulator()
	{
		std::ifstream in("input.txt", std::ios::binary);
		std::stringstream text;
		text << in.rdbuf();
		std::vector<double> x;
		std::string error;
		if (!in || !parseKeyValueText(text.str(), { "x0", "x1" }, x, error)) {
			std::cerr << "simulator: bad input: " << error << '\n';
			return 1;
		}
		const double f1 = x[0] * x[0] + x[1] * x[1];
		const double f2 = (x[0] - 2) * (x[0] - 2) + (x[1] - 2) * (x[1] - 2);
		const double g1 = x[0] + x[1] - 1;

		std::ofstream out("output.txt", std::ios::binary);
		char line[128];
		std::snprintf(line, sizeof line, "f1 = %.17g\nf2 = %.17g\ng1 = %.17g\n", f1, f2, g1);
		out << line;
		out.close();
		return out ? 0 : 1;
	}

	/// Driver role: the objectives come from runs of this executable in --simulate mode.
	int runDriver(const char* self)
	{
		std::error_code ec;
		const std::filesystem::path program = std::filesystem::absolute(self, ec);
		if (ec || !std::filesystem::exists(program)) {
			std::cerr << "start the example with a path, for example ./exampleExternalSimulator\n";
			return 1;
		}

		ExternalSimulatorSpec spec;
		spec.executable = program.string();
		spec.arguments = { "--simulate" };
		spec.inputTemplate = "x0 = {{x0}}\nx1 = {{x1}}\n";
		spec.objectiveKeys = { "f1", "f2" };
		spec.constraintKeys = { "g1" };
		spec.timeout = std::chrono::seconds(10);

		Problem problem({ { 0.0, 2.0 }, { 0.0, 2.0 } },
		                { Sense::Minimize, Sense::Minimize }, 1, makeExternalFunction(spec));

		Explorer explorer(Explorer::Method::LatinHypercube, 30);
		Result result = optimize(problem, explorer);

		std::cout << "x0,x1,f1,f2,violation,pareto\n";
		std::vector<bool> onFront(result.x.size(), false);
		for (std::size_t i : result.pareto)
			onFront[i] = true;
		bool anyFailed = false;
		for (std::size_t i = 0; i < result.x.size(); ++i) {
			anyFailed = anyFailed || std::isnan(result.f[i][0]);
			std::cout << result.x[i][0] << ',' << result.x[i][1] << ','
			          << result.f[i][0] << ',' << result.f[i][1] << ','
			          << result.violation[i] << ',' << (onFront[i] ? 1 : 0) << '\n';
		}
		return anyFailed ? 1 : 0;
	}
}

int main(int argc, char** argv)
{
	if (argc > 1 && std::string(argv[1]) == "--simulate")
		return runSimulator();
	return runDriver(argv[0]);
}
