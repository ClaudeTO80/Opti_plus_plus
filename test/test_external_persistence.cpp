/**
 * @file test_external_persistence.cpp
 * @brief External-program objectives stored in a SQLite session, interrupted and resumed (TODO 123).
 * @details Checks:
 *          1. a session evaluated in two calls gives the same Dataset as one uninterrupted call, bit for bit;
 *          2. a process killed in the middle of a batch leaves the committed batches only, and the session resumed
 *             from there gives the same Dataset as the uninterrupted run;
 *          3. a session is refused when it is resumed with another simulator; a different timeout or retention is
 *             not another simulator.
 *          Failed samples (program exit status 3) are stored as failed and never appear on the Pareto front.
 *          Needs /bin/sh and awk on the host.
 */
#include <sys/wait.h>
#include <unistd.h>

#include <bit>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

#include "External.h"
#include "Persistence.h"
#include "Problem.h"

using namespace std;
using namespace AnalysisGenerator;
namespace fs = std::filesystem;
namespace P = AnalysisGenerator::Persistence;

static int failures = 0;
#define CHECK(cond)                                                                  \
	do {                                                                             \
		if (!(cond)) {                                                               \
			++failures;                                                              \
			cerr << __FILE__ << ":" << __LINE__ << ": CHECK failed: " #cond << endl; \
		}                                                                            \
	} while (0)

namespace
{
	constexpr std::size_t kSamples = 24;
	constexpr std::size_t kBatch = 4;
	constexpr std::size_t kCrashAtCall = 6; ///< Inside the second batch: points 4 and 5 are computed, not committed.
	constexpr int kCrashExit = 7;           ///< Exit status of the killed child.

	/// Program: f1 = x0^2 + x1^2, f2 = (x0-2)^2 + (x1-2)^2, g1 = x0 + x1 - 1; x0 > 0.9 makes it exit with status 3.
	ExternalSimulatorSpec makeSpec()
	{
		ExternalSimulatorSpec s;
		s.executable = "/bin/sh";
		s.arguments = {"-c",
		               "awk -F= '{v[$1]=$2} END{ if (v[\"x0\"]+0 > 0.9) exit 3; "
		               "printf \"f1=%.17g\\nf2=%.17g\\ng1=%.17g\\n\", "
		               "v[\"x0\"]^2+v[\"x1\"]^2, (v[\"x0\"]-2)^2+(v[\"x1\"]-2)^2, v[\"x0\"]+v[\"x1\"]-1}' "
		               "input.txt > output.txt"};
		s.inputTemplate = "x0={{x0}}\nx1={{x1}}\n";
		s.objectiveKeys = {"f1", "f2"};
		s.constraintKeys = {"g1"};
		s.timeout = std::chrono::seconds(20);
		return s;
	}

	Problem makeProblem(const ExternalSimulatorSpec& spec)
	{
		return Problem({{0.0, 1.0}, {0.0, 1.0}}, {Sense::Minimize, Sense::Minimize}, 1, makeExternalFunction(spec));
	}

	/// Fixed pseudo-random points in [0,1]^2 (64-bit LCG), so the test does not depend on the platform RNG.
	std::vector<std::vector<double>> makeSamples()
	{
		std::uint64_t state = 20261226;
		auto unit = [&state] {
			state = state * 6364136223846793005ULL + 1442695040888963407ULL;
			return static_cast<double>(state >> 11) / 9007199254740992.0;
		};
		std::vector<std::vector<double>> s;
		for (std::size_t i = 0; i < kSamples; ++i) {
			const double a = unit();
			const double b = unit();
			s.push_back({a, b});
		}
		s.front() = {0.95, 0.5}; // failing sample: x0 > 0.9
		s.back() = {0.2, 0.3};   // analytic values checked in main()
		return s;
	}

	std::map<std::string, std::string> paramsOf(const ExternalSimulatorSpec& spec)
	{
		return {{kSimulatorFingerprintKey, simulatorFingerprint(spec)}};
	}

	/// Equal bits, except that all NaNs are equal (the stores keep NaN as a quiet NaN).
	bool sameDouble(double a, double b)
	{
		if (std::isnan(a) || std::isnan(b)) return std::isnan(a) && std::isnan(b);
		return std::bit_cast<std::uint64_t>(a) == std::bit_cast<std::uint64_t>(b);
	}

	bool sameVector(const std::vector<double>& a, const std::vector<double>& b)
	{
		if (a.size() != b.size()) return false;
		for (std::size_t i = 0; i < a.size(); ++i)
			if (!sameDouble(a[i], b[i])) return false;
		return true;
	}

	bool sameDataset(const P::Dataset& a, const P::Dataset& b)
	{
		if (a.bounds != b.bounds || a.senses != b.senses || a.numConstraints != b.numConstraints) return false;
		if (a.samples.size() != b.samples.size() || a.evaluations.size() != b.evaluations.size()) return false;
		if (a.pareto != b.pareto) return false;
		for (std::size_t i = 0; i < a.samples.size(); ++i)
			if (!sameVector(a.samples[i], b.samples[i])) return false;
		for (std::size_t i = 0; i < a.evaluations.size(); ++i) {
			const Evaluation& x = a.evaluations[i];
			const Evaluation& y = b.evaluations[i];
			if (x.failed != y.failed || !sameVector(x.objectives, y.objectives) || !sameVector(x.constraints, y.constraints))
				return false;
		}
		return true;
	}

	bool accepts(const std::map<std::string, std::string>& params, const ExternalSimulatorSpec& spec)
	{
		try {
			requireSimulator(params, spec);
			return true;
		} catch (const std::runtime_error&) {
			return false;
		}
	}

	/// Checks of the Dataset that do not depend on how it was computed.
	void checkReference(const P::Dataset& d)
	{
		CHECK(d.samples.size() == kSamples && d.evaluations.size() == kSamples);
		if (d.evaluations.size() != kSamples) return;
		CHECK(d.evaluations.front().failed);                 // x0 = 0.95 exits with status 3
		CHECK(!d.evaluations.back().failed);
		if (!d.evaluations.back().failed && d.evaluations.back().objectives.size() == 2) {
			CHECK(std::fabs(d.evaluations.back().objectives[0] - 0.13) < 1e-12);  // 0.2^2 + 0.3^2
			CHECK(std::fabs(d.evaluations.back().objectives[1] - 6.13) < 1e-12);  // 1.8^2 + 1.7^2
			CHECK(std::fabs(d.evaluations.back().constraints[0] + 0.5) < 1e-12);  // 0.2 + 0.3 - 1
		}
		CHECK(!d.pareto.empty());
		for (std::size_t idx : d.pareto)
			CHECK(idx < d.evaluations.size() && !d.evaluations[idx].failed);
	}

	/// Reference: the session is evaluated in one call, with nothing interrupted.
	P::Dataset uninterrupted(const fs::path& dir, const ExternalSimulatorSpec& spec, const Problem& problem,
	                         const std::vector<std::vector<double>>& samples)
	{
		P::SqliteStore store((dir / "uninterrupted.db").string());
		const auto id = store.createSession("uninterrupted", problem, samples, paramsOf(spec));
		CHECK(store.evaluate(id, problem) == kSamples);
		return store.load(id);
	}

	/// Same session, evaluated in two calls on two store objects: the second call computes only what is pending.
	void checkTwoCalls(const fs::path& dir, const ExternalSimulatorSpec& spec, const Problem& problem,
	                   const std::vector<std::vector<double>>& samples, const P::Dataset& reference)
	{
		const std::string path = (dir / "two-calls.db").string();
		std::int64_t id = 0;
		{
			P::SqliteStore store(path);
			id = store.createSession("two-calls", problem, samples, paramsOf(spec));
			CHECK(store.evaluate(id, problem, 9) == 9);
		}
		P::Dataset d;
		{
			P::SqliteStore store(path);
			CHECK(store.evaluate(id, problem) == kSamples - 9);
			d = store.load(id);
		}
		CHECK(sameDataset(reference, d));
	}

	/// The child evaluates the session and is killed at call kCrashAtCall, in the middle of the second batch.
	/// The parent then resumes the session with the same simulator.
	void checkCrashAndResume(const fs::path& dir, const ExternalSimulatorSpec& spec, const Problem& problem,
	                         const std::vector<std::vector<double>>& samples, const P::Dataset& reference)
	{
		const std::string path = (dir / "crash.db").string();
		std::int64_t id = 0;
		{
			P::SqliteStore store(path);
			id = store.createSession("crash", problem, samples, paramsOf(spec));
		}

		std::cout << "fork: child evaluates until call " << kCrashAtCall << " and exits without committing\n";
		std::cout.flush();
		const pid_t pid = fork();
		if (pid < 0) {
			CHECK(false);
			return;
		}
		if (pid == 0) {
			std::size_t calls = 0;
			const auto inner = makeExternalFunction(spec);
			Problem crashing({{0.0, 1.0}, {0.0, 1.0}}, {Sense::Minimize, Sense::Minimize}, 1,
			                 [&calls, &inner](const std::vector<double>& x) {
				                 if (++calls == kCrashAtCall) _exit(kCrashExit);
				                 return inner(x);
			                 });
			P::SqliteStore store(path);
			store.evaluate(id, crashing, kSamples, kBatch);
			_exit(0); // not reached when the crash point is inside the run
		}
		int status = 0;
		waitpid(pid, &status, 0);
		CHECK(WIFEXITED(status) && WEXITSTATUS(status) == kCrashExit);

		// Only the first batch was committed: the points of the interrupted transaction are not in the database.
		{
			P::SqliteStore store(path);
			const auto info = store.sessions();
			CHECK(info.size() == 1);
			if (info.size() == 1) CHECK(info[0].evaluated == kBatch);
		}

		P::Dataset resumed;
		std::size_t computed = 0;
		{
			P::SqliteStore store(path);
			CHECK(accepts(store.parameters(id), spec));
			computed = store.evaluate(id, problem);
			resumed = store.load(id);
		}
		CHECK(computed == kSamples - kBatch);
		CHECK(sameDataset(reference, resumed));
	}

	/// Resuming with a different simulator is refused. A different timeout or retention is the same simulator.
	void checkSimulatorGuard(const fs::path& dir, const ExternalSimulatorSpec& spec, const Problem& problem,
	                         const std::vector<std::vector<double>>& samples)
	{
		std::map<std::string, std::string> stored;
		{
			P::SqliteStore store((dir / "guard.db").string());
			const auto id = store.createSession("guard", problem, samples, paramsOf(spec));
			stored = store.parameters(id);
		}
		CHECK(accepts(stored, spec));

		ExternalSimulatorSpec tuned = spec;
		tuned.timeout = std::chrono::seconds(5);
		tuned.retention = Retention::Always;
		CHECK(accepts(stored, tuned));

		ExternalSimulatorSpec swapped = spec;
		swapped.objectiveKeys = {"f2", "f1"};
		CHECK(!accepts(stored, swapped));

		ExternalSimulatorSpec other = spec;
		other.arguments = {"-c", "exit 0"};
		CHECK(!accepts(stored, other));

		// Field boundaries are part of the fingerprint: one argument with a space is not two arguments.
		ExternalSimulatorSpec two = spec, joined = spec;
		two.arguments = {"a", "b"};
		joined.arguments = {"a b"};
		CHECK(simulatorFingerprint(two) != simulatorFingerprint(joined));

		CHECK(!accepts({}, spec)); // a session without a fingerprint is never resumed
	}
}

int main()
{
	const fs::path dir = fs::temp_directory_path() / "optipp-test-external-persistence";
	fs::remove_all(dir);
	fs::create_directories(dir);

	const ExternalSimulatorSpec spec = makeSpec();
	const Problem problem = makeProblem(spec);
	const auto samples = makeSamples();

	const P::Dataset reference = uninterrupted(dir, spec, problem, samples);
	checkReference(reference);
	checkTwoCalls(dir, spec, problem, samples, reference);
	checkCrashAndResume(dir, spec, problem, samples, reference);
	checkSimulatorGuard(dir, spec, problem, samples);

	fs::remove_all(dir);
	cout << (failures ? "FAILED" : "OK") << ": " << failures << " failed checks" << endl;
	return failures ? 1 : 0;
}
