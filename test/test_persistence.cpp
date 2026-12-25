// Tests of the persistence stores (JSON, XML, SQLite3) in OptiPersistence.
// Plain executable: returns 0 when every check passes.
#include "Persistence.h"
#include "Explorer.h"
#include "Optimize.h"
#include <TK4CPP/DB/DB.h>
#include <bit>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <map>
#include <stdexcept>
#include <string>
#include <variant>
#include <vector>

using namespace std;
using namespace AnalysisGenerator;
namespace P = AnalysisGenerator::Persistence;

static int failures = 0;
#define CHECK(cond)                                                                 \
	do {                                                                            \
		if (!(cond)) {                                                              \
			++failures;                                                             \
			cerr << __FILE__ << ":" << __LINE__ << ": CHECK failed: " #cond << endl; \
		}                                                                           \
	} while (0)

// Throws the expected exception type with a message containing @p fragment.
#define CHECK_THROWS_WITH(stmt, fragment)                                           \
	do {                                                                            \
		bool thrown = false;                                                        \
		try { stmt; } catch (const std::runtime_error& ex) {                        \
			thrown = string(ex.what()).find(fragment) != string::npos;              \
		}                                                                           \
		if (!thrown) {                                                              \
			++failures;                                                             \
			cerr << __FILE__ << ":" << __LINE__ << ": expected error '" fragment "'" << endl; \
		}                                                                           \
	} while (0)

static bool sameReal(double a, double b)
{
	if (std::isnan(a) || std::isnan(b))
		return std::isnan(a) && std::isnan(b);
	return std::bit_cast<std::uint64_t>(a) == std::bit_cast<std::uint64_t>(b);
}

static bool sameVector(const vector<double>& a, const vector<double>& b)
{
	if (a.size() != b.size())
		return false;
	for (std::size_t i = 0; i < a.size(); ++i)
		if (!sameReal(a[i], b[i]))
			return false;
	return true;
}

static bool sameDataset(const P::Dataset& a, const P::Dataset& b)
{
	if (a.bounds.size() != b.bounds.size() || a.senses != b.senses ||
	    a.numConstraints != b.numConstraints || a.samples.size() != b.samples.size() ||
	    a.evaluations.size() != b.evaluations.size() || a.pareto != b.pareto)
		return false;
	for (std::size_t i = 0; i < a.bounds.size(); ++i)
		if (!sameReal(a.bounds[i].first, b.bounds[i].first) || !sameReal(a.bounds[i].second, b.bounds[i].second))
			return false;
	for (std::size_t i = 0; i < a.samples.size(); ++i)
		if (!sameVector(a.samples[i], b.samples[i]))
			return false;
	for (std::size_t i = 0; i < a.evaluations.size(); ++i)
	{
		const Evaluation& x = a.evaluations[i];
		const Evaluation& y = b.evaluations[i];
		if (x.failed != y.failed || !sameVector(x.objectives, y.objectives) || !sameVector(x.constraints, y.constraints))
			return false;
	}
	return true;
}

// Two variables, two objectives, one constraint. Points with x0 > 0.9 throw, which makes them failed.
static Problem makeProblem()
{
	return Problem({ { -1.0, 1.0 }, { 0.0, 2.0 } },
	               { Sense::Minimize, Sense::Maximize }, 1,
	               [](const vector<double>& x) {
		               if (x[0] > 0.9)
			               throw runtime_error("outside the modelled region");
		               Evaluation e;
		               e.objectives = { x[0] * x[0] + x[1], x[1] - x[0] };
		               e.constraints = { x[0] + x[1] - 2.5 };
		               return e;
	               });
}

// Same shape as makeProblem(), different upper bound on x1: must not be accepted as the same problem.
static Problem makeOtherProblem()
{
	return Problem({ { -1.0, 1.0 }, { 0.0, 3.0 } },
	               { Sense::Minimize, Sense::Maximize }, 1,
	               [](const vector<double>&) { return Evaluation{ { 0.0, 0.0 }, { 0.0 }, false }; });
}

// Samples: an algorithm's points, plus edge values that must survive every format bit for bit.
static vector<vector<double>> makeSamples(const Problem& problem)
{
	Explorer explorer(Explorer::Method::LatinHypercube, 40);
	vector<vector<double>> xs = optimize(problem, explorer).x;
	xs.push_back({ -0.0, 0.0 });
	xs.push_back({ 5e-324, 1.0 / 3.0 });
	xs.push_back({ numeric_limits<double>::max(), 9007199254740992.0 });  // largest finite, 2^53
	xs.push_back({ -numeric_limits<double>::min(), -1e15 });
	xs.push_back({ 0.95, 1.0 });                                  // throws: failed evaluation
	xs.push_back({ numeric_limits<double>::quiet_NaN(), 0.5 });  // not within bounds: failed evaluation
	return xs;
}

static P::Dataset makeDataset(const Problem& problem, const vector<vector<double>>& xs)
{
	P::Dataset data = P::describe(problem);
	data.samples = xs;
	for (const auto& x : xs)
		data.evaluations.push_back(evaluateOrFail(problem, x));
	data.pareto = P::paretoFront(problem, data.evaluations);
	return data;
}

static void testEvaluationsKeepSpecialValues()
{
	// Non-finite objectives, NaN constraint and -0.0 must come back unchanged from every format.
	Problem problem({ { 0.0, 1.0 } }, { Sense::Minimize, Sense::Minimize }, 2,
	                [](const vector<double>&) { return Evaluation{ { -0.0, numeric_limits<double>::infinity() },
	                                                              { numeric_limits<double>::quiet_NaN(), -1.0 }, false }; });
	P::Dataset data = P::describe(problem);
	data.samples = { { 0.5 } };
	data.evaluations = { problem.evaluate({ 0.5 }) };
	data.evaluations.push_back(Evaluation{ { -numeric_limits<double>::infinity(), 1e-310 }, { 0.0, 0.0 }, true });
	data.samples.push_back({ 0.25 });

	CHECK(P::fromJson(P::toJson(data), problem).evaluations.size() == 2);
	CHECK(sameDataset(P::fromJson(P::toJson(data), problem), data));
	CHECK(sameDataset(P::fromXml(P::toXml(data), problem), data));
}

static void testJsonRoundTrip(const Problem& problem, const P::Dataset& data)
{
	const string text = P::toJson(data);
	P::Dataset back = P::fromJson(text, problem);
	CHECK(sameDataset(back, data));
	CHECK(P::toJson(back) == text);

	const string path = "persistence_test.json";
	P::saveJson(path, data);
	CHECK(sameDataset(P::loadJson(path, problem), data));
	std::filesystem::remove(path);
}

static void testXmlRoundTrip(const Problem& problem, const P::Dataset& data)
{
	const string text = P::toXml(data);
	P::Dataset back = P::fromXml(text, problem);
	CHECK(sameDataset(back, data));
	CHECK(P::toXml(back) == text);

	const string path = "persistence_test.xml";
	P::saveXml(path, data);
	CHECK(sameDataset(P::loadXml(path, problem), data));
	std::filesystem::remove(path);
}

static void testFormatsRejectWrongProblemAndBadInput(const Problem& problem, const P::Dataset& data)
{
	Problem other = makeOtherProblem();
	CHECK_THROWS_WITH(P::fromJson(P::toJson(data), other), "bounds");
	CHECK_THROWS_WITH(P::fromXml(P::toXml(data), other), "bounds");

	CHECK_THROWS_WITH(P::fromJson("{ \"format\": \"something-else\" }", problem), "optipp-dataset");
	CHECK_THROWS_WITH(P::fromJson("{ \"format\": \"optipp-dataset\", \"version\": 1", problem), "invalid JSON");
	CHECK_THROWS_WITH(P::fromXml("<optipp-dataset format=\"1\"><problem", problem), "invalid XML");
	CHECK_THROWS_WITH(P::loadJson("no-such-file.json", problem), "cannot open");
}

static void testDatasetValidation(const Problem& problem, const P::Dataset& data)
{
	P::Dataset bad = data;
	bad.evaluations.pop_back();
	CHECK_THROWS_WITH(P::validate(bad), "evaluations");

	bad = data;
	bad.pareto.push_back(bad.samples.size());
	CHECK_THROWS_WITH(P::validate(bad), "out of range");

	bad = data;
	bad.samples[0].push_back(0.0);
	CHECK_THROWS_WITH(P::validate(bad), "variables");

	CHECK(sameDataset(P::fromJson(P::toJson(data), problem), data));
}

static void testSqliteResumableEvaluation(const Problem& problem, const vector<vector<double>>& xs)
{
	const std::filesystem::path dir = std::filesystem::temp_directory_path() / "optipp_persistence_test";
	std::filesystem::create_directories(dir);
	const string full = (dir / "full.db").string();
	const string split = (dir / "split.db").string();
	std::filesystem::remove(full);
	std::filesystem::remove(split);

	const map<string, string> parameters = { { "algorithm", "explorer-lhs" }, { "seed", "7" } };

	// Reference: one uninterrupted run.
	std::int64_t fullId = 0;
	{
		P::SqliteStore store(full);
		fullId = store.createSession("reference", problem, xs, parameters);
		CHECK(store.evaluate(fullId, problem) == xs.size());
	}
	P::SqliteStore reference(full);
	P::Dataset expected = reference.load(fullId);
	CHECK(sameDataset(expected, makeDataset(problem, xs)));  // the database keeps the bits of the in-memory run

	// Interrupted run: stop after a part of the samples, close the database, reopen it and resume.
	std::int64_t splitId = 0;
	const std::size_t firstPart = xs.size() / 3;
	{
		P::SqliteStore store(split);
		splitId = store.createSession("interrupted", problem, xs, parameters);
		CHECK(store.evaluate(splitId, problem, firstPart, 5) == firstPart);

		auto info = store.sessions();
		CHECK(info.size() == 1);
		CHECK(info[0].samples == xs.size());
		CHECK(info[0].evaluated == firstPart);
		CHECK(info[0].pareto == 0);
		CHECK_THROWS_WITH(store.load(splitId), "still to evaluate");
	}
	{
		P::SqliteStore store(split);
		CHECK(store.parameters(splitId) == parameters);
		CHECK_THROWS_WITH(store.evaluate(splitId, makeOtherProblem()), "bounds");
		CHECK(store.evaluate(splitId, problem, std::numeric_limits<std::size_t>::max(), 7) == xs.size() - firstPart);
		CHECK(store.evaluate(splitId, problem) == 0);

		P::Dataset resumed = store.load(splitId);
		CHECK(sameDataset(resumed, expected));

		auto info = store.sessions();
		CHECK(info[0].evaluated == xs.size());
		CHECK(info[0].pareto == expected.pareto.size());
		std::size_t feasible = 0;
		for (const auto& e : expected.evaluations)
			if (!e.failed && violationOf(e) == 0.0)
				++feasible;
		CHECK(info[0].feasible == feasible);
	}

	// SQL can query the stored values directly.
	{
		TK4CPP::DB::ConnectionSettings settings{ "sqlite3", "db=" + split };
		auto conn = TK4CPP::DB::connect(settings);
		CHECK(conn.has_value());
		auto rows = (*conn)->query("SELECT COUNT(*) FROM samples WHERE failed = 1");
		CHECK(rows.has_value());
		std::size_t failedExpected = 0;
		for (const auto& e : expected.evaluations)
			if (e.failed)
				++failedExpected;
		CHECK(rows.has_value() && std::get<std::int64_t>(rows->rows[0][0]) == static_cast<std::int64_t>(failedExpected));
	}

	CHECK_THROWS_WITH(P::SqliteStore(split).load(12345), "no session");
	std::filesystem::remove(full);
	std::filesystem::remove(split);
	std::filesystem::remove(dir);
}

int main()
{
	Problem problem = makeProblem();
	const auto xs = makeSamples(problem);
	const P::Dataset data = makeDataset(problem, xs);

	CHECK(data.samples.size() == xs.size());
	CHECK(data.evaluations.size() == xs.size());
	CHECK(!data.pareto.empty());

	testEvaluationsKeepSpecialValues();
	testDatasetValidation(problem, data);
	testJsonRoundTrip(problem, data);
	testXmlRoundTrip(problem, data);
	testFormatsRejectWrongProblemAndBadInput(problem, data);
	testSqliteResumableEvaluation(problem, xs);

	if (failures == 0)
		cout << "persistence: all checks passed\n";
	else
		cerr << "persistence: " << failures << " check(s) failed\n";
	return failures == 0 ? 0 : 1;
}
