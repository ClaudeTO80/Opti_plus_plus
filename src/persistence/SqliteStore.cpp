/**
 * @file SqliteStore.cpp
 * @brief Implementation of SqliteStore: SQLite3 store of optimisation sessions, on top of TK4CPP::DB (SOCI backend).
 * @details Schema (all REAL columns hold IEEE doubles; NaN is stored as NULL):
 * @code
 *   sessions(id, name, num_constraints, created_at)
 *   session_parameters(session_id, key, value)
 *   variables(session_id, idx, lower, upper)          bounds of each variable
 *   objectives(session_id, idx, sense)                "minimize" or "maximize"
 *   samples(session_id, idx, evaluated, failed)       one row per sample
 *   sample_variables(session_id, idx, var, value)     decision vector of each sample
 *   sample_objectives(session_id, idx, k, value)      objectives of each evaluated sample
 *   sample_constraints(session_id, idx, k, value)     constraints of each evaluated sample
 *   pareto(session_id, idx)                           Pareto front, once the session is complete
 * @endcode
 * Values of the REAL columns: NaN is NULL, -0.0 is an 8-byte BLOB, any other double is a REAL (see dbReal).
 */
#include "Codec.h"
#include "Persistence.h"
#include <TK4CPP/DB/DB.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <functional>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace AnalysisGenerator::Persistence
{
	namespace
	{
		using DbValue = TK4CPP::DB::Value;
		using DbParams = TK4CPP::DB::Params;
		using DbConnection = TK4CPP::DB::IConnection;

		/// DDL statements run by the constructor. Every statement uses IF NOT EXISTS, so opening an existing file
		/// leaves its tables unchanged.
		const char* const kSchema[] = {
			"CREATE TABLE IF NOT EXISTS sessions ("
			"  id INTEGER PRIMARY KEY AUTOINCREMENT,"
			"  name TEXT NOT NULL,"
			"  num_constraints INTEGER NOT NULL,"
			"  created_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP)",
			"CREATE TABLE IF NOT EXISTS session_parameters ("
			"  session_id INTEGER NOT NULL, key TEXT NOT NULL, value TEXT NOT NULL,"
			"  PRIMARY KEY (session_id, key))",
			"CREATE TABLE IF NOT EXISTS variables ("
			"  session_id INTEGER NOT NULL, idx INTEGER NOT NULL, lower REAL, upper REAL,"
			"  PRIMARY KEY (session_id, idx))",
			"CREATE TABLE IF NOT EXISTS objectives ("
			"  session_id INTEGER NOT NULL, idx INTEGER NOT NULL,"
			"  sense TEXT NOT NULL CHECK (sense IN ('minimize', 'maximize')),"
			"  PRIMARY KEY (session_id, idx))",
			"CREATE TABLE IF NOT EXISTS samples ("
			"  session_id INTEGER NOT NULL, idx INTEGER NOT NULL,"
			"  evaluated INTEGER NOT NULL DEFAULT 0, failed INTEGER NOT NULL DEFAULT 0,"
			"  PRIMARY KEY (session_id, idx))",
			// Index for the pending-sample query (evaluated = 0, ordered by idx).
			"CREATE INDEX IF NOT EXISTS samples_pending ON samples (session_id, evaluated, idx)",
			"CREATE TABLE IF NOT EXISTS sample_variables ("
			"  session_id INTEGER NOT NULL, idx INTEGER NOT NULL, var INTEGER NOT NULL, value REAL,"
			"  PRIMARY KEY (session_id, idx, var))",
			"CREATE TABLE IF NOT EXISTS sample_objectives ("
			"  session_id INTEGER NOT NULL, idx INTEGER NOT NULL, k INTEGER NOT NULL, value REAL,"
			"  PRIMARY KEY (session_id, idx, k))",
			"CREATE TABLE IF NOT EXISTS sample_constraints ("
			"  session_id INTEGER NOT NULL, idx INTEGER NOT NULL, k INTEGER NOT NULL, value REAL,"
			"  PRIMARY KEY (session_id, idx, k))",
			"CREATE TABLE IF NOT EXISTS pareto ("
			"  session_id INTEGER NOT NULL, idx INTEGER NOT NULL,"
			"  PRIMARY KEY (session_id, idx))",
		};

		/// Unwraps a TK4CPP::DB result, turning its error into std::runtime_error.
		/// @p what names the failed operation in the message. For a void result only the error is checked.
		template <class T>
		T take(TK4CPP::DB::Result<T>&& r, const char* what)
		{
			if (!r)
				throw std::runtime_error(std::string("persistence: database ") + what + " failed: " + r.error().message);
			if constexpr (!std::is_void_v<T>)
				return std::move(*r);
		}

		/// Value of a REAL column or parameter. SQLite stores NaN as NULL, which is read back as a NaN.
		/// A -0.0 is stored as the 8 bytes of its representation: SQLite 3.45 may keep a REAL -0.0 as the integer 0,
		/// and the sign is lost. A BLOB is stored as it is, and the value is read back with the same bits.
		DbValue dbReal(double v)
		{
			if (std::isnan(v))
				return DbValue{};
			if (v == 0.0 && std::signbit(v))
			{
				TK4CPP::DB::Blob bits(sizeof(double));
				std::memcpy(bits.data(), &v, sizeof(double));
				return DbValue{ std::move(bits) };
			}
			return DbValue{ v };
		}

		/// Value of an INTEGER column or parameter (identifiers, indices, counts).
		DbValue dbInt(std::int64_t v)
		{
			return DbValue{ v };
		}

		/// Value of a TEXT column or parameter.
		DbValue dbText(const std::string& s)
		{
			return DbValue{ s };
		}

		/// Reads a REAL column. NULL gives NaN, an INTEGER is converted, and a BLOB is read as the 8 bytes of a double.
		/// @throws std::runtime_error for any other type, or for a BLOB that is not 8 bytes long.
		double realFrom(const DbValue& v)
		{
			if (std::holds_alternative<std::monostate>(v))
				return std::numeric_limits<double>::quiet_NaN();
			if (std::holds_alternative<double>(v))
				return std::get<double>(v);
			if (std::holds_alternative<std::int64_t>(v))
				return static_cast<double>(std::get<std::int64_t>(v));
			if (std::holds_alternative<TK4CPP::DB::Blob>(v))
			{
				const auto& bits = std::get<TK4CPP::DB::Blob>(v);
				detail::require(bits.size() == sizeof(double), "a signed zero must be stored as 8 bytes");
				double value = 0.0;
				std::memcpy(&value, bits.data(), sizeof(double));
				return value;
			}
			throw std::runtime_error("persistence: a REAL column holds a value of another type");
		}

		/// Reads an INTEGER column. @throws std::runtime_error if the value has another type.
		std::int64_t intFrom(const DbValue& v)
		{
			detail::require(std::holds_alternative<std::int64_t>(v), "an INTEGER column holds another type");
			return std::get<std::int64_t>(v);
		}

		/// Reads a TEXT column. @throws std::runtime_error if the value has another type.
		std::string textFrom(const DbValue& v)
		{
			detail::require(std::holds_alternative<std::string>(v), "a TEXT column holds another type");
			return std::get<std::string>(v);
		}

		/// Runs work inside one transaction: committed when work returns, rolled back when it throws.
		/// Only exceptions from work trigger the rollback; a failed commit is reported without one.
		void inTransaction(DbConnection& conn, const std::function<void()>& work)
		{
			take(conn.beginTransaction(), "begin");
			try
			{
				work();
			}
			catch (...)
			{
				conn.rollback();
				throw;
			}
			take(conn.commit(), "commit");
		}

		/// Runs a query and returns all of its rows.
		TK4CPP::DB::ResultSet queryRows(DbConnection& conn, const char* sql, const DbParams& params = {})
		{
			return take(conn.query(sql, params), "query");
		}

		/// Runs a statement that returns no rows.
		void run(DbConnection& conn, const char* sql, const DbParams& params = {})
		{
			take(conn.execute(sql, params), "statement");
		}

		/// Runs a query that must return exactly one row with one column, and reads it as an INTEGER.
		/// @throws std::runtime_error otherwise.
		std::int64_t scalar(DbConnection& conn, const char* sql, const DbParams& params = {})
		{
			auto rs = queryRows(conn, sql, params);
			detail::require(rs.rows.size() == 1 && rs.rows[0].size() == 1, "a scalar query returned no single value");
			return intFrom(rs.rows[0][0]);
		}

		/// Stored evaluation of one sample; evaluated is false while the sample is still pending.
		/// A pending sample has no objectives or constraints.
		struct Stored
		{
			bool evaluated = false;
			Evaluation evaluation;
		};
	}

	/// Connection of a SqliteStore and the queries shared by its members.
	struct SqliteStore::Impl
	{
		std::unique_ptr<DbConnection> conn;

		/// @throws std::runtime_error if no session has identifier @p id.
		void requireSession(std::int64_t id) const
		{
			detail::require(scalar(*conn, "SELECT COUNT(*) FROM sessions WHERE id = :id", { { "id", dbInt(id) } }) == 1,
			                "no session with id " + std::to_string(id));
		}

		/// Bounds, senses and number of constraints of session @p id, without samples.
		Dataset describeSession(std::int64_t id) const
		{
			requireSession(id);
			Dataset data;
			data.numConstraints = static_cast<std::size_t>(
				scalar(*conn, "SELECT num_constraints FROM sessions WHERE id = :id", { { "id", dbInt(id) } }));

			auto vars = queryRows(*conn, "SELECT lower, upper FROM variables WHERE session_id = :id ORDER BY idx",
			                   { { "id", dbInt(id) } });
			for (const auto& row : vars.rows)
				data.bounds.emplace_back(realFrom(row[0]), realFrom(row[1]));

			auto objs = queryRows(*conn, "SELECT sense FROM objectives WHERE session_id = :id ORDER BY idx",
			                   { { "id", dbInt(id) } });
			for (const auto& row : objs.rows)
				data.senses.push_back(detail::parseSense(textFrom(row[0])));
			return data;
		}

		/// Number of samples of session @p id that are not evaluated yet.
		std::size_t pendingCount(std::int64_t id) const
		{
			return static_cast<std::size_t>(scalar(*conn,
				"SELECT COUNT(*) FROM samples WHERE session_id = :id AND evaluated = 0", { { "id", dbInt(id) } }));
		}

		/// Indices of at most @p limit pending samples of session @p id, in increasing order.
		std::vector<std::int64_t> pendingIndices(std::int64_t id, std::size_t limit) const
		{
			auto rs = queryRows(*conn,
				"SELECT idx FROM samples WHERE session_id = :id AND evaluated = 0 ORDER BY idx LIMIT :n",
				{ { "id", dbInt(id) }, { "n", dbInt(static_cast<std::int64_t>(limit)) } });
			std::vector<std::int64_t> out;
			for (const auto& row : rs.rows)
				out.push_back(intFrom(row[0]));
			return out;
		}

		/// Decision vector of sample @p idx of session @p id, in variable order.
		/// @throws std::runtime_error if the sample does not have @p dims values.
		std::vector<double> sampleX(std::int64_t id, std::int64_t idx, std::size_t dims) const
		{
			auto rs = queryRows(*conn,
				"SELECT value FROM sample_variables WHERE session_id = :id AND idx = :idx ORDER BY var",
				{ { "id", dbInt(id) }, { "idx", dbInt(idx) } });
			detail::require(rs.rows.size() == dims, "sample " + std::to_string(idx) + " is incomplete");
			std::vector<double> x;
			x.reserve(dims);
			for (const auto& row : rs.rows)
				x.push_back(realFrom(row[0]));
			return x;
		}

		/// Stored evaluations of all samples of session @p id, indexed by sample.
		/// The failed flag is read for every sample; objectives and constraints only exist for evaluated samples,
		/// in k order.
		std::vector<Stored> readEvaluations(std::int64_t id) const
		{
			std::vector<Stored> out;
			auto samples = queryRows(*conn, "SELECT idx, evaluated, failed FROM samples WHERE session_id = :id ORDER BY idx",
			                      { { "id", dbInt(id) } });
			out.resize(samples.rows.size());
			for (const auto& row : samples.rows)
			{
				auto idx = static_cast<std::size_t>(intFrom(row[0]));
				detail::require(idx < out.size(), "sample indices are not contiguous");
				out[idx].evaluated = intFrom(row[1]) != 0;
				out[idx].evaluation.failed = intFrom(row[2]) != 0;
			}

			auto objectives = queryRows(*conn,
				"SELECT idx, k, value FROM sample_objectives WHERE session_id = :id ORDER BY idx, k",
				{ { "id", dbInt(id) } });
			for (const auto& row : objectives.rows)
				out.at(static_cast<std::size_t>(intFrom(row[0]))).evaluation.objectives.push_back(realFrom(row[2]));

			auto constraints = queryRows(*conn,
				"SELECT idx, k, value FROM sample_constraints WHERE session_id = :id ORDER BY idx, k",
				{ { "id", dbInt(id) } });
			for (const auto& row : constraints.rows)
				out.at(static_cast<std::size_t>(intFrom(row[0]))).evaluation.constraints.push_back(realFrom(row[2]));
			return out;
		}
	};

	SqliteStore::SqliteStore(const std::string& path) : impl_(std::make_unique<Impl>())
	{
		// The file is opened or created by TK4CPP::DB with the sqlite3 backend; a failure names the path.
		TK4CPP::DB::ConnectionSettings settings{ "sqlite3", "db=" + path };
		auto conn = TK4CPP::DB::connect(settings);
		if (!conn)
			throw std::runtime_error("persistence: cannot open database '" + path + "': " + conn.error().message);
		impl_->conn = std::move(*conn);
		// No explicit transaction wraps the schema statements.
		for (const char* sql : kSchema)
			run(*impl_->conn, sql);
	}

	SqliteStore::~SqliteStore() = default;

	std::int64_t SqliteStore::createSession(const std::string& name, const Problem& problem,
	                                        const std::vector<std::vector<double>>& samples,
	                                        const std::map<std::string, std::string>& parameters)
	{
		Dataset description = describe(problem);
		for (std::size_t i = 0; i < samples.size(); ++i)
			detail::require(samples[i].size() == problem.numVariables(),
			                "sample " + std::to_string(i) + " does not have " +
			                std::to_string(problem.numVariables()) + " variables");

		DbConnection& conn = *impl_->conn;
		std::int64_t id = 0;
		// The checks above run before any write. The session row, parameters, bounds, senses and samples are
		// inserted in one transaction, so a failure leaves no partial session.
		inTransaction(conn, [&] {
			run(conn, "INSERT INTO sessions (name, num_constraints) VALUES (:name, :nc)",
			    { { "name", dbText(name) }, { "nc", dbInt(static_cast<std::int64_t>(problem.numConstraints())) } });
			id = scalar(conn, "SELECT last_insert_rowid()");

			for (const auto& [key, value] : parameters)
				run(conn, "INSERT INTO session_parameters (session_id, key, value) VALUES (:id, :k, :v)",
				    { { "id", dbInt(id) }, { "k", dbText(key) }, { "v", dbText(value) } });

			for (std::size_t v = 0; v < description.bounds.size(); ++v)
				run(conn, "INSERT INTO variables (session_id, idx, lower, upper) VALUES (:id, :i, :lo, :hi)",
				    { { "id", dbInt(id) }, { "i", dbInt(static_cast<std::int64_t>(v)) },
				      { "lo", dbReal(description.bounds[v].first) }, { "hi", dbReal(description.bounds[v].second) } });

			for (std::size_t k = 0; k < description.senses.size(); ++k)
				run(conn, "INSERT INTO objectives (session_id, idx, sense) VALUES (:id, :i, :s)",
				    { { "id", dbInt(id) }, { "i", dbInt(static_cast<std::int64_t>(k)) },
				      { "s", dbText(detail::senseName(description.senses[k])) } });

			for (std::size_t i = 0; i < samples.size(); ++i)
			{
				const auto idx = dbInt(static_cast<std::int64_t>(i));
				run(conn, "INSERT INTO samples (session_id, idx, evaluated, failed) VALUES (:id, :i, 0, 0)",
				    { { "id", dbInt(id) }, { "i", idx } });
				for (std::size_t v = 0; v < samples[i].size(); ++v)
					run(conn, "INSERT INTO sample_variables (session_id, idx, var, value) VALUES (:id, :i, :v, :x)",
					    { { "id", dbInt(id) }, { "i", idx },
					      { "v", dbInt(static_cast<std::int64_t>(v)) }, { "x", dbReal(samples[i][v]) } });
			}
		});
		return id;
	}

	std::vector<SqliteStore::SessionInfo> SqliteStore::sessions() const
	{
		DbConnection& conn = *impl_->conn;
		auto rs = queryRows(conn, "SELECT id, name FROM sessions ORDER BY id");
		std::vector<SessionInfo> out;
		for (const auto& row : rs.rows)
		{
			SessionInfo info;
			info.id = intFrom(row[0]);
			info.name = textFrom(row[1]);
			// Every stored evaluation of the session is read to count the evaluated and feasible samples.
			auto evaluations = impl_->readEvaluations(info.id);
			info.samples = evaluations.size();
			for (const Stored& s : evaluations)
			{
				if (!s.evaluated)
					continue;
				++info.evaluated;
				// Feasible: evaluated, not failed, and total violation 0.
				if (!s.evaluation.failed && violationOf(s.evaluation) == 0.0)
					++info.feasible;
			}
			info.pareto = static_cast<std::size_t>(
				scalar(conn, "SELECT COUNT(*) FROM pareto WHERE session_id = :id", { { "id", dbInt(info.id) } }));
			out.push_back(std::move(info));
		}
		return out;
	}

	std::map<std::string, std::string> SqliteStore::parameters(std::int64_t id) const
	{
		impl_->requireSession(id);
		auto rs = queryRows(*impl_->conn, "SELECT key, value FROM session_parameters WHERE session_id = :id ORDER BY key",
		                 { { "id", dbInt(id) } });
		std::map<std::string, std::string> out;
		for (const auto& row : rs.rows)
			out.emplace(textFrom(row[0]), textFrom(row[1]));
		return out;
	}

	std::size_t SqliteStore::evaluate(std::int64_t id, const Problem& problem, std::size_t maxPoints, std::size_t batchSize)
	{
		detail::require(batchSize > 0, "batchSize must be positive");
		// Throws if the session does not exist or describes another problem; nothing is evaluated before that.
		requireSameProblem(impl_->describeSession(id), problem);

		DbConnection& conn = *impl_->conn;
		const std::size_t dims = problem.numVariables();
		std::size_t done = 0;

		while (done < maxPoints)
		{
			const std::size_t want = std::min(batchSize, maxPoints - done);
			// Each batch is evaluated without a transaction, then its results and evaluated flags are stored together.
			// If the process stops mid-batch, its samples stay pending and are evaluated again by the next call.
			auto pending = impl_->pendingIndices(id, want);
			if (pending.empty())
				break;

			std::vector<Evaluation> results;
			results.reserve(pending.size());
			for (std::int64_t idx : pending)
				results.push_back(evaluateOrFail(problem, impl_->sampleX(id, idx, dims)));

			inTransaction(conn, [&] {
				for (std::size_t i = 0; i < pending.size(); ++i)
				{
					const Evaluation& e = results[i];
					const auto idx = dbInt(pending[i]);
					run(conn, "UPDATE samples SET evaluated = 1, failed = :f WHERE session_id = :id AND idx = :i",
					    { { "f", dbInt(e.failed ? 1 : 0) }, { "id", dbInt(id) }, { "i", idx } });
					for (std::size_t k = 0; k < e.objectives.size(); ++k)
						run(conn, "INSERT INTO sample_objectives (session_id, idx, k, value) VALUES (:id, :i, :k, :v)",
						    { { "id", dbInt(id) }, { "i", idx }, { "k", dbInt(static_cast<std::int64_t>(k)) },
						      { "v", dbReal(e.objectives[k]) } });
					for (std::size_t k = 0; k < e.constraints.size(); ++k)
						run(conn, "INSERT INTO sample_constraints (session_id, idx, k, value) VALUES (:id, :i, :k, :v)",
						    { { "id", dbInt(id) }, { "i", idx }, { "k", dbInt(static_cast<std::int64_t>(k)) },
						      { "v", dbReal(e.constraints[k]) } });
				}
			});
			done += pending.size();
		}

		// Once every sample is evaluated, the front is computed from the stored evaluations and kept in the database.
		// This also happens when this call evaluated nothing.
		if (impl_->pendingCount(id) == 0)
		{
			auto stored = impl_->readEvaluations(id);
			std::vector<Evaluation> evaluations;
			evaluations.reserve(stored.size());
			for (auto& s : stored)
				evaluations.push_back(std::move(s.evaluation));
			const auto front = paretoFront(problem, evaluations);

			inTransaction(conn, [&] {
				run(conn, "DELETE FROM pareto WHERE session_id = :id", { { "id", dbInt(id) } });
				for (std::size_t idx : front)
					run(conn, "INSERT INTO pareto (session_id, idx) VALUES (:id, :i)",
					    { { "id", dbInt(id) }, { "i", dbInt(static_cast<std::int64_t>(idx)) } });
			});
		}
		return done;
	}

	Dataset SqliteStore::load(std::int64_t id) const
	{
		Dataset data = impl_->describeSession(id);
		// Evaluations and front are incomplete while samples are pending, so such a session is rejected.
		const std::size_t pending = impl_->pendingCount(id);
		detail::require(pending == 0, "session " + std::to_string(id) + " has " + std::to_string(pending) +
		                              " samples still to evaluate; call evaluate() first");

		DbConnection& conn = *impl_->conn;
		auto stored = impl_->readEvaluations(id);
		data.samples.assign(stored.size(), {});
		auto vars = queryRows(conn, "SELECT idx, value FROM sample_variables WHERE session_id = :id ORDER BY idx, var",
		                   { { "id", dbInt(id) } });
		for (const auto& row : vars.rows)
			data.samples.at(static_cast<std::size_t>(intFrom(row[0]))).push_back(realFrom(row[1]));

		data.evaluations.reserve(stored.size());
		for (auto& s : stored)
			data.evaluations.push_back(std::move(s.evaluation));

		auto front = queryRows(conn, "SELECT idx FROM pareto WHERE session_id = :id ORDER BY idx", { { "id", dbInt(id) } });
		for (const auto& row : front.rows)
			data.pareto.push_back(static_cast<std::size_t>(intFrom(row[0])));

		// Checks the sizes and index ranges of what was read; throws on the first inconsistency.
		validate(data);
		return data;
	}
}
