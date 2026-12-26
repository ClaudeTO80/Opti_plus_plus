#pragma once
/**
 * @file External.h
 * @brief Objective functions that run an external program per sample (Fase 10 of doc/status/TODO.md).
 * @details makeExternalFunction() builds a Problem::Function that, for each decision vector:
 *          1. creates a private directory for the sample (TK4CPP::Utility::TempDirectory);
 *          2. writes an input file from a text template, replacing {{x<i>}} by the i-th variable;
 *          3. runs the program with TK4CPP::Process in that directory, with a timeout and no shell;
 *          4. reads the output file (format chosen by OutputFormat) and takes the requested objectives and constraints.
 *          Every failure (cannot write, launch error, non-zero exit, timeout, missing or non-finite value) marks
 *          the sample as failed; nothing is thrown to the caller. A failed directory is kept for diagnosis when
 *          keepFailedDirectories is set.
 *
 *          Thread safety: each call uses its own directory, so the returned function may be evaluated
 *          concurrently (thread pool) and in worker processes (ProcessPoolExecutor). The hook onFailure, if set,
 *          may be called from several threads at once.
 * @note Requires OPTIPP_WITH_EXTERNAL (library OptiExternal, TK4CPP::Process and TK4CPP::Utility).
 */
#include <chrono>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "Problem.h"

namespace AnalysisGenerator
{
	/// Layout of the output file written by the program.
	enum class OutputFormat
	{
		KeyValue, ///< "key = value" lines, one per key (see parseKeyValueText).
		Csv,      ///< One header line with the column names, then exactly one data line. No quoting (see parseCsvText).
		Json      ///< One JSON object whose members are finite numbers (see parseJsonText).
	};

	/// How the objectives of several cases of one sample are combined (constraints always use Max).
	enum class Aggregation
	{
		Mean, ///< Arithmetic mean over the cases.
		Sum,  ///< Sum over the cases.
		Max   ///< Largest value over the cases.
	};

	/// Description of the external program that evaluates one sample.
	struct ExternalSimulatorSpec
	{
		std::string executable;                  ///< Program to run, without a shell. Relative names follow TK4CPP::Process rules.
		std::vector<std::string> arguments;      ///< Arguments; "{workdir}" is replaced by the case directory.
		std::string inputTemplate;               ///< Text written to inputName; "{{x<i>}}" (i from 0) is replaced by variable i, as %.17g.
		/// Input templates of parallel cases of the same program (e.g. load cases). Empty (default): one run in the
		/// sample directory, using inputTemplate. Otherwise each entry is a template as above, and case k runs in the
		/// subdirectory "case<k>" with its own input, output and logs. Cases run concurrently; the first failure stops
		/// the others (their programs are killed) and marks the sample as failed. inputTemplate is then not used.
		std::vector<std::string> caseTemplates;
		Aggregation aggregation = Aggregation::Mean; ///< How objectives are combined over the cases.
		std::string inputName = "input.txt";     ///< Input file name inside the sample directory.
		std::string outputName = "output.txt";   ///< File written by the program, inside the sample directory.
		OutputFormat outputFormat = OutputFormat::KeyValue; ///< How outputName is parsed.
		std::vector<std::string> objectiveKeys;  ///< Keys read from the output as objectives, in order.
		std::vector<std::string> constraintKeys; ///< Keys read from the output as constraints (<= 0 is satisfied), in order.
		std::chrono::milliseconds timeout{60000};///< Maximum run time of the program; afterwards the program tree is killed.
		bool keepFailedDirectories = true;       ///< Keep the directory of a failed sample (inputs, output, stdout.log, stderr.log).
		std::function<void(const std::string&)> onFailure; ///< Optional diagnostic hook: sample directory and reason.
	};

	/**
	 * @brief Parses "key = value" lines (blank lines and lines starting with '#' are ignored).
	 * @param text    Content of the output file.
	 * @param keys    Keys to extract, in the order wanted.
	 * @param[out] values  One value per key, same order, when the function returns true.
	 * @param[out] error   Reason, when the function returns false: missing key, duplicate key, bad or non-finite number.
	 * @return true if every key is present exactly once with a finite value.
	 */
	bool parseKeyValueText(const std::string& text, const std::vector<std::string>& keys,
	                       std::vector<double>& values, std::string& error);

	/**
	 * @brief Parses CSV text with one header line and one data line (blank lines are ignored).
	 * @details Fields are separated by ','. Surrounding spaces are trimmed. Quoted fields are not supported:
	 *          a '"' is an error, as are a field count different from the header and a duplicate column.
	 * @param text    Content of the output file.
	 * @param keys    Column names to extract, in the order wanted.
	 * @param[out] values  One value per key, same order, when the function returns true.
	 * @param[out] error   Reason, when the function returns false.
	 * @return true if the file has exactly one header and one data line, every key is a column and every value is finite.
	 */
	bool parseCsvText(const std::string& text, const std::vector<std::string>& keys,
	                  std::vector<double>& values, std::string& error);

	/**
	 * @brief Parses a JSON object whose members are numbers (TK4CPP::JSON).
	 * @param text    Content of the output file; it must hold exactly one JSON value, an object.
	 * @param keys    Member names to extract, in the order wanted.
	 * @param[out] values  One value per key, same order, when the function returns true.
	 * @param[out] error   Reason, when the function returns false: invalid JSON, not an object, missing or non-number member, non-finite value.
	 * @return true if every key is a member holding a finite number.
	 */
	bool parseJsonText(const std::string& text, const std::vector<std::string>& keys,
	                   std::vector<double>& values, std::string& error);

	/**
	 * @brief Builds the evaluation function for an external program.
	 * @param spec Program, template and output description. Copied into the returned function.
	 * @return A Problem::Function suitable for Problem's constructor.
	 */
	Problem::Function makeExternalFunction(ExternalSimulatorSpec spec);
}
