/**
 * @file External.cpp
 * @brief Implementation of makeExternalFunction() and parseKeyValueText() (see External.h).
 */
#include "External.h"

#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <fstream>
#include <limits>
#include <optional>
#include <set>
#include <sstream>

#include "TK4CPP/Process.hpp"
#include "TK4CPP/Utility/TempDirectory.hpp"

namespace AnalysisGenerator
{
namespace
{
	std::string trim(const std::string& s)
	{
		const auto b = s.find_first_not_of(" \t\r");
		if (b == std::string::npos) return "";
		const auto e = s.find_last_not_of(" \t\r");
		return s.substr(b, e - b + 1);
	}

	/// Replaces every occurrence of @p what in @p text by @p with.
	void replaceAll(std::string& text, const std::string& what, const std::string& with)
	{
		for (std::size_t pos = 0; (pos = text.find(what, pos)) != std::string::npos; pos += with.size())
			text.replace(pos, what.size(), with);
	}

	std::string formatReal(double v)
	{
		char buf[32];
		std::snprintf(buf, sizeof buf, "%.17g", v);
		return buf;
	}

	/// Result of one run, reported to the caller as a failed Evaluation with the given reason.
	Evaluation failed(std::size_t nObj, std::size_t nCon)
	{
		Evaluation e;
		e.objectives.assign(nObj, std::numeric_limits<double>::quiet_NaN());
		e.constraints.assign(nCon, std::numeric_limits<double>::quiet_NaN());
		e.failed = true;
		return e;
	}
}

bool parseKeyValueText(const std::string& text, const std::vector<std::string>& keys,
                       std::vector<double>& values, std::string& error)
{
	std::map<std::string, std::string> found;
	std::istringstream in(text);
	std::string line;
	while (std::getline(in, line)) {
		const std::string t = trim(line);
		if (t.empty() || t[0] == '#') continue;
		const auto eq = t.find('=');
		if (eq == std::string::npos) { error = "line without '=': " + t; return false; }
		const std::string key = trim(t.substr(0, eq));
		if (found.contains(key)) { error = "duplicate key: " + key; return false; }
		found[key] = trim(t.substr(eq + 1));
	}
	values.clear();
	for (const auto& k : keys) {
		const auto it = found.find(k);
		if (it == found.end()) { error = "missing key: " + k; return false; }
		errno = 0;
		char* end = nullptr;
		const double v = std::strtod(it->second.c_str(), &end);
		if (end == it->second.c_str() || *end != '\0' || errno == ERANGE || !std::isfinite(v)) {
			error = "value of " + k + " is not a finite number: " + it->second;
			return false;
		}
		values.push_back(v);
	}
	return true;
}

Problem::Function makeExternalFunction(ExternalSimulatorSpec spec)
{
	const std::size_t nObj = spec.objectiveKeys.size();
	const std::size_t nCon = spec.constraintKeys.size();
	return [spec, nObj, nCon](const std::vector<double>& x) -> Evaluation {
		// Hook message: "<sample directory>: <reason>", or the reason alone when no directory exists yet.
		auto fail = [&](const std::string& why, const std::string& dir) {
			if (spec.onFailure) spec.onFailure(dir.empty() ? why : dir + ": " + why);
			return failed(nObj, nCon);
		};

		// The directory is created here, so a creation error is a failed sample and not an exception.
		std::optional<TK4CPP::Utility::TempDirectory> sample;
		try {
			sample.emplace("optipp-sample-");
		} catch (const std::exception& ex) {
			return fail(std::string("cannot create sample directory: ") + ex.what(), "");
		}
		TK4CPP::Utility::TempDirectory& dir = *sample;
		const std::string workdir = dir.path().string();
		const bool keep = spec.keepFailedDirectories;

		// 1. Input file from the template. Opening and closing are both checked: a flush error shows at close.
		std::string input = spec.inputTemplate;
		for (std::size_t i = 0; i < x.size(); ++i)
			replaceAll(input, "{{x" + std::to_string(i) + "}}", formatReal(x[i]));
		{
			std::ofstream out(dir.path() / spec.inputName, std::ios::binary);
			out << input;
			out.close();
			if (!out) { if (keep) dir.keep(); return fail("cannot write " + spec.inputName, workdir); }
		}

		// 2. Program run in the sample directory, with its output redirected to files there.
		std::vector<std::string> args = spec.arguments;
		for (auto& a : args) replaceAll(a, "{workdir}", workdir);
		TK4CPP::Process::Options opt;
		opt.working_directory = workdir;
		opt.stdout_filepath = (dir.path() / "stdout.log").string();
		opt.stderr_filepath = (dir.path() / "stderr.log").string();
		const auto run = TK4CPP::Process::Process::run_sync(spec.executable, args, spec.timeout, opt);
		if (!run) {
			if (keep) dir.keep();
			return fail("cannot start program: " + run.error().message, workdir);
		}
		if (run->timed_out) {
			if (keep) dir.keep();
			return fail("timeout", workdir);
		}
		if (!run->success()) {
			if (keep) dir.keep();
			return fail("program did not exit with status 0", workdir);
		}

		// 3. Results from the output file.
		std::ifstream in(dir.path() / spec.outputName, std::ios::binary);
		if (!in) {
			if (keep) dir.keep();
			return fail("missing output " + spec.outputName, workdir);
		}
		std::stringstream buf;
		buf << in.rdbuf();
		std::vector<std::string> keys = spec.objectiveKeys;
		keys.insert(keys.end(), spec.constraintKeys.begin(), spec.constraintKeys.end());
		std::vector<double> values;
		std::string error;
		if (!parseKeyValueText(buf.str(), keys, values, error)) {
			if (keep) dir.keep();
			return fail(error, workdir);
		}
		Evaluation e;
		e.objectives.assign(values.begin(), values.begin() + static_cast<std::ptrdiff_t>(nObj));
		e.constraints.assign(values.begin() + static_cast<std::ptrdiff_t>(nObj), values.end());
		return e;   // the directory is removed here, unless it was kept above
	};
}

} // namespace AnalysisGenerator
