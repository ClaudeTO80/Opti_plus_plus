/**
 * @file External.cpp
 * @brief Implementation of makeExternalFunction() and the output parsers (see External.h).
 */
#include "External.h"

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <mutex>
#include <stop_token>
#include <stdexcept>
#include <thread>
#include <fstream>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <sstream>

#include "TK4CPP/JSON/Json.h"
#include "TK4CPP/Process.hpp"
#include "TK4CPP/Utility/TempDirectory.hpp"

namespace AnalysisGenerator
{
namespace
{
	/// Removes leading and trailing spaces, tabs and carriage returns from @p s. Other white space is kept.
	std::string trim(const std::string& s)
	{
		const auto b = s.find_first_not_of(" \t\r");
		if (b == std::string::npos) return "";
		const auto e = s.find_last_not_of(" \t\r");
		return s.substr(b, e - b + 1);
	}

	/// Replaces every occurrence of @p what in @p text by @p with.
	/// The search resumes after the inserted text, so a replacement is never matched again.
	void replaceAll(std::string& text, const std::string& what, const std::string& with)
	{
		for (std::size_t pos = 0; (pos = text.find(what, pos)) != std::string::npos; pos += with.size())
			text.replace(pos, what.size(), with);
	}

	/// Formats @p v with "%.17g", which reads back as the same double.
	std::string formatReal(double v)
	{
		char buf[32];
		std::snprintf(buf, sizeof buf, "%.17g", v);
		return buf;
	}

	/// Converts @p s to a finite double. On failure sets @p error, naming @p key, and returns false.
	/// Leading white space is accepted (strtod skips it); trailing characters, values out of range (ERANGE),
	/// infinities and NaN are rejected.
	bool parseFiniteNumber(const std::string& s, const std::string& key, double& out, std::string& error)
	{
		errno = 0;
		char* end = nullptr;
		const double v = std::strtod(s.c_str(), &end);
		if (end == s.c_str() || *end != '\0' || errno == ERANGE || !std::isfinite(v)) {
			error = "value of " + key + " is not a finite number: " + s;
			return false;
		}
		out = v;
		return true;
	}

	/// Splits one CSV line at each ',' and trims every field. Quotes are not interpreted:
	/// parseCsvText rejects them before this call.
	std::vector<std::string> splitCsvLine(const std::string& line)
	{
		std::vector<std::string> fields;
		std::size_t start = 0;
		for (;;) {
			const auto comma = line.find(',', start);
			fields.push_back(trim(line.substr(start, comma == std::string::npos ? std::string::npos : comma - start)));
			if (comma == std::string::npos) break;
			start = comma + 1;
		}
		return fields;
	}

	/// Evaluation of a sample that failed: objectives and constraints are NaN and failed is set.
	/// The reason is not stored here; the caller passes it to ExternalSimulatorSpec::onFailure.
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
		// Blank and comment lines are skipped. Keys not requested by the caller are read but not used.
		if (t.empty() || t[0] == '#') continue;
		// The key ends at the first '='; the value is everything after it, so it may contain '='.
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
		double v = 0;
		if (!parseFiniteNumber(it->second, k, v, error)) return false;
		values.push_back(v);
	}
	return true;
}

bool parseCsvText(const std::string& text, const std::vector<std::string>& keys,
                  std::vector<double>& values, std::string& error)
{
	std::vector<std::string> lines;
	std::istringstream in(text);
	std::string line;
	while (std::getline(in, line)) {
		const std::string t = trim(line);
		if (!t.empty()) lines.push_back(t);
	}
	// Only non-blank lines are counted: exactly two must remain, the header line and the data line.
	if (lines.size() != 2) {
		error = "expected one header line and one data line, found " + std::to_string(lines.size()) + " non-blank lines";
		return false;
	}
	if (lines[0].find('"') != std::string::npos || lines[1].find('"') != std::string::npos) {
		error = "quoted CSV fields are not supported";
		return false;
	}
	const std::vector<std::string> names = splitCsvLine(lines[0]);
	const std::vector<std::string> fields = splitCsvLine(lines[1]);
	if (fields.size() != names.size()) {
		error = "data line has " + std::to_string(fields.size()) + " fields, header has " + std::to_string(names.size());
		return false;
	}
	std::set<std::string> seen;
	for (const auto& n : names)
		if (!seen.insert(n).second) { error = "duplicate column: " + n; return false; }
	values.clear();
	for (const auto& k : keys) {
		const auto it = std::find(names.begin(), names.end(), k);
		if (it == names.end()) { error = "missing column: " + k; return false; }
		double v = 0;
		if (!parseFiniteNumber(fields[static_cast<std::size_t>(it - names.begin())], k, v, error)) return false;
		values.push_back(v);
	}
	return true;
}

bool parseJsonText(const std::string& text, const std::vector<std::string>& keys,
                   std::vector<double>& values, std::string& error)
{
	const auto parsed = TK4CPP::JSON::parse(text);
	if (!parsed) { error = "invalid JSON: " + parsed.error().message; return false; }
	const auto object = parsed->asObject();
	if (!object) { error = "JSON output is not an object"; return false; }
	const TK4CPP::JSON::Value::Object& members = object->get();
	values.clear();
	for (const auto& k : keys) {
		const auto it = members.find(k);
		if (it == members.end()) { error = "missing member: " + k; return false; }
		// A member must be a JSON number whose double value is finite; any other type is an error.
		if (!it->second.isNumber()) { error = "member " + k + " is not a number"; return false; }
		const auto d = it->second.asDouble();
		if (!d || !std::isfinite(*d)) { error = "value of " + k + " is not a finite number"; return false; }
		values.push_back(*d);
	}
	return true;
}

namespace
{
	/// Parses the output file according to its format; the single entry point used by the evaluation.
	/// A value outside the OutputFormat enumeration is reported as an error.
	bool parseOutput(OutputFormat format, const std::string& text, const std::vector<std::string>& keys,
	                 std::vector<double>& values, std::string& error)
	{
		switch (format) {
		case OutputFormat::KeyValue: return parseKeyValueText(text, keys, values, error);
		case OutputFormat::Csv:      return parseCsvText(text, keys, values, error);
		case OutputFormat::Json:     return parseJsonText(text, keys, values, error);
		}
		error = "unknown output format";
		return false;
	}
}

namespace
{
	/// FNV-1a, 64 bit, as "fnv1a64:" followed by 16 hexadecimal digits. Not a cryptographic hash.
	std::string fnv1aHex(const std::string& bytes)
	{
		std::uint64_t h = 14695981039346656037ULL;
		for (const unsigned char c : bytes) {
			h ^= c;
			h *= 1099511628211ULL;
		}
		char buf[32];
		std::snprintf(buf, sizeof buf, "fnv1a64:%016llx", static_cast<unsigned long long>(h));
		return buf;
	}

	/// Path of a copied file as the evaluation will see it: relative paths are taken from the current directory.
	/// The result is absolute. If it cannot be computed, @p p is returned unchanged.
	std::filesystem::path resolvedSource(const std::filesystem::path& p)
	{
		std::error_code ec;
		const auto abs = std::filesystem::absolute(p, ec);
		return ec ? p : abs;
	}

	/// Digest of the content of @p file, or "unreadable" when it cannot be opened.
	std::string contentDigest(const std::filesystem::path& file)
	{
		std::ifstream in(file, std::ios::binary);
		if (!in) return "unreadable";
		std::stringstream buf;
		buf << in.rdbuf();
		return fnv1aHex(buf.str());
	}

	/// Replaces every "{{x&lt;i&gt;}}" in @p text by the i-th value of @p x, formatted as %.17g.
	/// A placeholder whose index is not below x.size() is left in the text.
	std::string fillTemplate(std::string text, const std::vector<double>& x)
	{
		for (std::size_t i = 0; i < x.size(); ++i)
			replaceAll(text, "{{x" + std::to_string(i) + "}}", formatReal(x[i]));
		return text;
	}

	/// Outcome of one case: values (objectives then constraints) or the reason of the failure.
	struct CaseOutcome
	{
		bool ok = false;
		bool cancelled = false;   ///< Stopped because another case failed.
		FailureKind kind = FailureKind::ExitStatus; ///< Meaningful only when the case failed (not cancelled).
		std::vector<double> values;
		std::string error;
	};

	/// Runs the program once in @p caseDir with input built from @p inputTemplate and @p x.
	/// Failures are reported in the returned CaseOutcome.
	CaseOutcome runCase(const ExternalSimulatorSpec& spec, const std::filesystem::path& caseDir,
	                    const std::string& inputTemplate, const std::vector<double>& x,
	                    const std::vector<std::string>& keys, std::stop_token stop)
	{
		CaseOutcome out;
		// 1. Input file from the template. Opening and closing are both checked: a flush error shows at close.
		{
			std::ofstream in(caseDir / spec.inputName, std::ios::binary);
			in << fillTemplate(inputTemplate, x);
			in.close();
			if (!in) {
				out.kind = FailureKind::WriteInput;
				out.error = "cannot write " + spec.inputName;
				return out;
			}
		}

		// 1b. Copied files: read from the host, placeholders filled, written into the case directory.
		// The source is read again for every case, so a change of its content applies from the next evaluation.
		// Copies are written after the input: a target named like inputName overwrites the input, unchecked.
		for (const CopiedFile& c : spec.copiedFiles) {
			std::ifstream src(c.source, std::ios::binary);
			if (!src) {
				out.kind = FailureKind::ReadSource;
				out.error = "cannot read " + c.source.string();
				return out;
			}
			std::stringstream text;
			text << src.rdbuf();
			std::ofstream dst(caseDir / c.target, std::ios::binary);
			dst << fillTemplate(text.str(), x);
			dst.close();
			if (!dst) {
				out.kind = FailureKind::WriteCopy;
				out.error = "cannot write " + c.target;
				return out;
			}
		}

		// 2. Program run in the case directory, output redirected to files there. A stop request kills the program.
		// The program is started with its argument list and no shell. Only {workdir} is substituted, and only in
		// the arguments. The run is limited by spec.timeout. stdout and stderr go to stdout.log and stderr.log.
		// A run stopped by the stop request is not a failure of its own; the sibling that failed is reported.
		std::vector<std::string> args = spec.arguments;
		const std::string workdir = caseDir.string();
		for (auto& a : args) replaceAll(a, "{workdir}", workdir);
		TK4CPP::Process::Options opt;
		opt.working_directory = workdir;
		opt.stdout_filepath = (caseDir / "stdout.log").string();
		opt.stderr_filepath = (caseDir / "stderr.log").string();
		opt.cancel = stop;
		const auto run = TK4CPP::Process::Process::run_sync(spec.executable, args, spec.timeout, opt);
		if (!run) {
			out.kind = FailureKind::StartProgram;
			out.error = "cannot start program: " + run.error().message;
			return out;
		}
		if (run->cancelled) { out.cancelled = true; out.error = "cancelled"; return out; }
		if (run->timed_out) { out.kind = FailureKind::Timeout; out.error = "timeout"; return out; }
		if (!run->success()) {
			out.kind = FailureKind::ExitStatus;
			out.error = "program did not exit with status 0";
			return out;
		}

		// 3. Results from the output file. A file that cannot be opened is MissingOutput; a parse error is ParseOutput.
		std::ifstream in(caseDir / spec.outputName, std::ios::binary);
		if (!in) {
			out.kind = FailureKind::MissingOutput;
			out.error = "missing output " + spec.outputName;
			return out;
		}
		std::stringstream buf;
		buf << in.rdbuf();
		if (!parseOutput(spec.outputFormat, buf.str(), keys, out.values, out.error)) {
			out.kind = FailureKind::ParseOutput;
			return out;
		}
		out.ok = true;
		return out;
	}

	/// Whether the directory of a sample must survive the call. @p failure is empty for a successful sample.
	/// A successful sample keeps it only for Retention::Always. A failed one uses its keepForFailure entry if
	/// there is one, and otherwise keeps it unless Retention::Never.
	bool shouldKeep(const ExternalSimulatorSpec& spec, std::optional<FailureKind> failure)
	{
		if (!failure) return spec.retention == Retention::Always;
		if (const auto it = spec.keepForFailure.find(*failure); it != spec.keepForFailure.end())
			return it->second;
		return spec.retention != Retention::Never;
	}

	/// Appends @p s to @p canon as "<length>:<bytes>;", so that different lists never give the same text.
	void appendField(std::string& canon, const std::string& s)
	{
		canon += std::to_string(s.size());
		canon += ':';
		canon += s;
		canon += ';';
	}

	/// Combines the objectives of the cases (Aggregation) and the constraints (Max) into one Evaluation.
	/// Each entry of perCase holds the nObj objectives followed by the nCon constraints. Mean divides the sum by
	/// the number of cases; Max starts from negative infinity.
	Evaluation combine(const std::vector<std::vector<double>>& perCase, std::size_t nObj, std::size_t nCon,
	                   Aggregation how)
	{
		Evaluation e;
		const double n = static_cast<double>(perCase.size());
		for (std::size_t j = 0; j < nObj; ++j) {
			double acc = how == Aggregation::Max ? -std::numeric_limits<double>::infinity() : 0.0;
			for (const auto& v : perCase) {
				if (how == Aggregation::Max) acc = std::max(acc, v[j]);
				else acc += v[j];
			}
			e.objectives.push_back(how == Aggregation::Mean ? acc / n : acc);
		}
		for (std::size_t j = 0; j < nCon; ++j) {
			double acc = -std::numeric_limits<double>::infinity();
			for (const auto& v : perCase) acc = std::max(acc, v[nObj + j]);
			e.constraints.push_back(acc);
		}
		return e;
	}
}

std::string simulatorFingerprint(const ExternalSimulatorSpec& spec)
{
	// Every field is length-prefixed by appendField, and every list is preceded by its count, so different
	// specifications cannot give the same text. A copied file contributes its target, its resolved source
	// path and the digest of its content.
	std::string canon;
	appendField(canon, spec.executable);
	appendField(canon, std::to_string(spec.arguments.size()));
	for (const auto& a : spec.arguments) appendField(canon, a);
	appendField(canon, spec.inputTemplate);
	appendField(canon, std::to_string(spec.caseTemplates.size()));
	for (const auto& t : spec.caseTemplates) appendField(canon, t);
	appendField(canon, std::to_string(spec.copiedFiles.size()));
	for (const auto& c : spec.copiedFiles) {
		appendField(canon, c.target);
		const auto source = resolvedSource(c.source);
		appendField(canon, source.string());
		appendField(canon, contentDigest(source));
	}
	appendField(canon, spec.inputName);
	appendField(canon, spec.outputName);
	appendField(canon, std::to_string(static_cast<int>(spec.outputFormat)));
	appendField(canon, std::to_string(static_cast<int>(spec.aggregation)));
	appendField(canon, std::to_string(spec.objectiveKeys.size()));
	for (const auto& k : spec.objectiveKeys) appendField(canon, k);
	appendField(canon, std::to_string(spec.constraintKeys.size()));
	for (const auto& k : spec.constraintKeys) appendField(canon, k);

	return fnv1aHex(canon);
}

void requireSimulator(const std::map<std::string, std::string>& sessionParameters, const ExternalSimulatorSpec& spec)
{
	const auto it = sessionParameters.find(kSimulatorFingerprintKey);
	if (it == sessionParameters.end())
		throw std::runtime_error("session has no simulator fingerprint (parameter " + std::string(kSimulatorFingerprintKey) + ")");
	// Computed now: this reads every copied source file.
	const std::string given = simulatorFingerprint(spec);
	if (it->second != given)
		throw std::runtime_error("session was created with another simulator: stored " + it->second +
		                         ", given " + given);
}

Problem::Function makeExternalFunction(ExternalSimulatorSpec spec)
{
	// Checked here, at construction: a bad target throws std::invalid_argument before any evaluation.
	// Relative sources are resolved now, against the current directory.
	for (CopiedFile& c : spec.copiedFiles) {
		const std::filesystem::path target(c.target);
		if (c.target.empty() || target.is_absolute() || target.has_root_name() || target.has_root_directory())
			throw std::invalid_argument("copied file target must be a relative name: '" + c.target + "'");
		for (const auto& part : target)
			if (part == "..")
				throw std::invalid_argument("copied file target must not contain '..': '" + c.target + "'");
		c.source = resolvedSource(c.source);
	}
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

		// Keys in output order: objectives first, then constraints. combine() relies on this order.
		std::vector<std::string> keys = spec.objectiveKeys;
		keys.insert(keys.end(), spec.constraintKeys.begin(), spec.constraintKeys.end());

		// One job per case; without caseTemplates, a single job runs in the sample directory itself.
		const std::size_t nCases = spec.caseTemplates.empty() ? 1 : spec.caseTemplates.size();
		std::vector<std::filesystem::path> caseDirs(nCases, dir.path());
		if (!spec.caseTemplates.empty()) {
			for (std::size_t k = 0; k < nCases; ++k) {
				caseDirs[k] = dir.path() / ("case" + std::to_string(k));
				std::error_code ec;
				std::filesystem::create_directories(caseDirs[k], ec);
				if (ec) {
					if (shouldKeep(spec, FailureKind::CreateDirectory)) dir.keep();
					return fail("cannot create case directory: " + ec.message(), workdir);
				}
			}
		}
		// Input template of case k; without caseTemplates, the single inputTemplate.
		auto templateOf = [&](std::size_t k) -> const std::string& {
			return spec.caseTemplates.empty() ? spec.inputTemplate : spec.caseTemplates[k];
		};

		// Cases run concurrently. The first failure requests a stop, which kills the programs still running.
		// Only the first failure is recorded; cancelled cases do not set it.
		std::stop_source stopAll;
		std::mutex mtx;
		std::string firstError;
		FailureKind firstKind = FailureKind::ExitStatus;
		std::vector<CaseOutcome> outcomes(nCases);
		{
			std::vector<std::jthread> threads;
			threads.reserve(nCases);
			for (std::size_t k = 0; k < nCases; ++k) {
				threads.emplace_back([&, k] {
					outcomes[k] = runCase(spec, caseDirs[k], templateOf(k), x, keys, stopAll.get_token());
					if (!outcomes[k].ok && !outcomes[k].cancelled) {
						std::lock_guard lock(mtx);
						if (firstError.empty()) {
							firstError = outcomes[k].error;
							firstKind = outcomes[k].kind;
						}
						stopAll.request_stop();
					}
				});
			}
		} // jthreads join here

		// The sample fails with the first error. Its directory is kept only if the policy for firstKind says so.
		if (!firstError.empty()) {
			if (shouldKeep(spec, firstKind)) dir.keep();
			return fail(firstError, workdir);
		}
		if (shouldKeep(spec, std::nullopt)) dir.keep();
		std::vector<std::vector<double>> perCase;
		perCase.reserve(nCases);
		for (auto& o : outcomes) perCase.push_back(std::move(o.values));
		return combine(perCase, nObj, nCon, spec.aggregation); // the directory is removed here, unless kept above
	};
}

} // namespace AnalysisGenerator
