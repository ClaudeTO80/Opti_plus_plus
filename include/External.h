#pragma once
/**
 * @file External.h
 * @brief Objective functions that run an external program per sample (Fase 10 of doc/status/TODO.md).
 * @details makeExternalFunction() builds a Problem::Function that, for each decision vector:
 *          1. creates a private directory for the sample (TK4CPP::Utility::TempDirectory);
 *          2. writes an input file from a text template, replacing {{x&lt;i&gt;}} by the i-th variable, and writes
 *             the copiedFiles the same way;
 *          3. runs the program with TK4CPP::Process in that directory, with a timeout and no shell;
 *          4. reads the output file (format chosen by OutputFormat) and takes the requested objectives and constraints.
 *          Every failure (cannot write, launch error, non-zero exit, timeout, missing or non-finite value) marks
 *          the sample as failed; nothing is thrown to the caller. Which sample directories survive the call is
 *          set by Retention, optionally overridden per FailureKind (see ExternalSimulatorSpec::keepForFailure).
 *
 *          Thread safety: each call uses its own directory, so the returned function may be evaluated
 *          concurrently (thread pool) and in worker processes (ProcessPoolExecutor). The hook onFailure, if set,
 *          may be called from several threads at once.
 *
 *          Cancellation: the external program is not cooperative by nature, so it is never waited for without a
 *          limit. A case that fails stops its sibling cases by killing their program trees (the whole tree, also
 *          when the program ignores SIGTERM), and every program is bounded by timeout. Objective functions written
 *          in C++ are not interrupted by the library (see TODO item 130): they must return on their own.
 * @note Requires OPTIPP_WITH_EXTERNAL (library OptiExternal, TK4CPP::Process and TK4CPP::Utility).
 */
#include <chrono>
#include <filesystem>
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

	/// Why a sample failed. Used to choose which failed directories are kept.
	enum class FailureKind
	{
		CreateDirectory, ///< The sample directory or a case directory could not be created.
		WriteInput,      ///< The input file could not be written.
		StartProgram,    ///< The program could not be started.
		ExitStatus,      ///< The program exited with a status other than 0.
		Timeout,         ///< The program exceeded its timeout.
		MissingOutput,   ///< The output file does not exist or cannot be read.
		ParseOutput,     ///< The output file does not hold the requested values (see the parsers).
		ReadSource,      ///< A file listed in copiedFiles could not be read from the host.
		WriteCopy        ///< A copied file could not be written into the sample directory.
	};

	/// A file of the host that is copied into each case directory, with the same placeholders as the input.
	struct CopiedFile
	{
		std::filesystem::path source; ///< File to read. A relative path is resolved against the current directory
		                              ///< when makeExternalFunction() is called, not at each evaluation.
		std::string target;           ///< Name inside the case directory. Must be relative, without "..".
	};

	/// Which sample directories are kept after the evaluation.
	enum class Retention
	{
		Never,     ///< Every directory is removed, failed samples included (unless keepForFailure says otherwise).
		OnFailure, ///< Failed samples keep their directory for diagnosis; successful samples remove it. Default.
		Always     ///< Every directory is kept, successful samples included.
	};

	/// Description of the external program that evaluates one sample.
	struct ExternalSimulatorSpec
	{
		std::string executable;                  ///< Program to run, without a shell. Relative names follow TK4CPP::Process rules.
		std::vector<std::string> arguments;      ///< Arguments; "{workdir}" is replaced by the case directory.
		std::string inputTemplate;               ///< Text written to inputName; "{{x&lt;i&gt;}}" (i from 0) is replaced by variable i, as %.17g.
		/// Input templates of parallel cases of the same program (e.g. load cases). Empty (default): one run in the
		/// sample directory, using inputTemplate. Otherwise each entry is a template as above, and case k runs in the
		/// subdirectory "case<k>" with its own input, output and logs. Cases run concurrently; the first failure stops
		/// the others (their programs are killed) and marks the sample as failed. inputTemplate is then not used.
		std::vector<std::string> caseTemplates;
		Aggregation aggregation = Aggregation::Mean; ///< How objectives are combined over the cases.
		/// Existing host files copied into every case directory before the run. Each is read as text and its
		/// "{{x<i>}}" placeholders are replaced like the input's, so a parameter file of the simulator can be
		/// produced from its own template. Read errors and write errors mark the sample as failed. Empty by default.
		/// Content must be text: the placeholders are replaced in the bytes read, and the copy is written back unchanged otherwise.
		std::vector<CopiedFile> copiedFiles;
		std::string inputName = "input.txt";     ///< Input file name inside the sample directory.
		std::string outputName = "output.txt";   ///< File written by the program, inside the sample directory.
		OutputFormat outputFormat = OutputFormat::KeyValue; ///< How outputName is parsed.
		std::vector<std::string> objectiveKeys;  ///< Keys read from the output as objectives, in order.
		std::vector<std::string> constraintKeys; ///< Keys read from the output as constraints (<= 0 is satisfied), in order.
		std::chrono::milliseconds timeout{60000};///< Maximum run time of the program; afterwards the program tree is killed.
		Retention retention = Retention::OnFailure; ///< Which sample directories are kept (inputs, output, logs).
		/// Per failure kind, overrides retention for a failed sample: true keeps its directory, false removes it.
		/// Kinds not listed follow retention. Has no effect on successful samples.
		std::map<FailureKind, bool> keepForFailure;
		std::function<void(const std::string&)> onFailure; ///< Optional diagnostic hook: sample directory and reason.
	};

	/// Session parameter under which a persisted session stores the fingerprint of its simulator.
	inline constexpr const char* kSimulatorFingerprintKey = "external.fingerprint";

	/**
	 * @brief Fingerprint of the parts of @p spec that determine the results.
	 * @details Covers the program, its arguments, the input templates, the copied files (target name and the
	 *          content of the source file as it is now), the input and output names, the output format, the keys
	 *          and the aggregation. A source file that cannot be read is recorded as such, so the fingerprint still
	 *          changes when it appears. Does not cover timeout, retention or onFailure, which do not change the
	 *          values of successful samples. The fingerprint is an FNV-1a hash: it detects a changed simulator by
	 *          accident, it is not a security measure.
	 * @return A string "fnv1a64:" followed by 16 hexadecimal digits.
	 */
	std::string simulatorFingerprint(const ExternalSimulatorSpec& spec);

	/**
	 * @brief Checks that a stored session was created with the simulator described by @p spec.
	 * @details Resuming a session with a different program would mix results from two simulators without any error,
	 *          so this must be called before the session is evaluated again.
	 * @param sessionParameters Parameters of the session (SqliteStore::parameters).
	 * @param spec Simulator the session must have been created with.
	 * @throws std::runtime_error if the session has no fingerprint, or its fingerprint differs from @p spec.
	 */
	void requireSimulator(const std::map<std::string, std::string>& sessionParameters, const ExternalSimulatorSpec& spec);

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
