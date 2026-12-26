#pragma once
#include "Problem.h"
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace AnalysisGenerator
{
	/**
	 * @brief Storage of samples, evaluations and Pareto fronts: JSON and XML files, and a SQLite3 database.
	 * @details The three formats hold the same Dataset. Every double reads back with the same bits, except that
	 *          a NaN reads back as a quiet NaN (its payload is not kept). The stores never change the problem
	 *          description: a Dataset loaded against a Problem must describe that same problem (bounds, senses,
	 *          number of constraints).
	 *
	 *          Errors are reported with std::runtime_error, with a message that names the file or the database.
	 *          Persistence is built only with OPTIPP_WITH_PERSISTENCE=ON; the stores are in the OptiPersistence library.
	 */
	namespace Persistence
	{
		/**
		 * @brief Samples of one run, their evaluations and the Pareto front, together with the problem description.
		 * @details evaluations is either empty or has one entry per sample. pareto holds indices into samples.
		 */
		struct Dataset
		{
			std::vector<std::pair<double, double>> bounds;  ///< Lower and upper bound of each variable.
			std::vector<Sense> senses;                      ///< Optimisation direction of each objective.
			std::size_t numConstraints = 0;                 ///< Number of constraints.
			std::vector<std::vector<double>> samples;       ///< Decision vectors, in evaluation order.
			std::vector<Evaluation> evaluations;            ///< One evaluation per sample, or empty.
			std::vector<std::size_t> pareto;                ///< Indices of the non-dominated feasible samples.
		};

		/**
		 * @brief Problem description of @p problem, with no samples.
		 */
		Dataset describe(const Problem& problem);

		/**
		 * @brief Checks the internal consistency of a Dataset (vector sizes and index ranges).
		 * @throws std::runtime_error describing the first inconsistency found.
		 */
		void validate(const Dataset& data);

		/**
		 * @brief Checks that @p data describes @p problem (bounds, senses, number of constraints).
		 * @throws std::runtime_error if they differ.
		 */
		void requireSameProblem(const Dataset& data, const Problem& problem);

		/**
		 * @brief Indices of the non-dominated feasible evaluations, computed as Algorithm::run() does.
		 * @details Failed evaluations are never on the front. Uses the senses and the total violation of @p problem.
		 */
		std::vector<std::size_t> paretoFront(const Problem& problem, const std::vector<Evaluation>& evaluations);

		// ---------------------------------------------------------------- JSON (TK4CPP::JSON)

		/// Serializes a Dataset to a JSON document. Non-finite values are written as the strings "nan", "inf" and "-inf".
		std::string toJson(const Dataset& data);

		/// Parses a JSON document written by toJson(), checking that it describes @p problem.
		Dataset fromJson(const std::string& text, const Problem& problem);

		/// Writes toJson(@p data) to @p path, replacing the file.
		void saveJson(const std::string& path, const Dataset& data);

		/// Reads @p path and parses it with fromJson().
		Dataset loadJson(const std::string& path, const Problem& problem);

		// ---------------------------------------------------------------- XML (TK4CPP::XML, libxml2)

		/// Serializes a Dataset to an XML document with root element <optipp-dataset>.
		std::string toXml(const Dataset& data);

		/// Parses an XML document written by toXml(), checking that it describes @p problem.
		Dataset fromXml(const std::string& text, const Problem& problem);

		/// Writes toXml(@p data) to @p path, replacing the file.
		void saveXml(const std::string& path, const Dataset& data);

		/// Reads @p path and parses it with fromXml().
		Dataset loadXml(const std::string& path, const Problem& problem);

		// ---------------------------------------------------------------- SQLite3 (TK4CPP::DB)

		/**
		 * @brief A database of optimisation sessions, with resumable evaluation.
		 * @details A session stores the problem description, the parameters of the run (free-form key/value
		 *          strings), the samples and, once they are evaluated, their evaluations and the Pareto front.
		 *          Samples are created unevaluated; evaluate() works through the pending ones and can stop after
		 *          a given number of points, so an interrupted run continues from where it stopped when the
		 *          database is opened again. Each batch of results is committed in one transaction.
		 *
		 *          Values are stored in REAL columns, so the database can be queried with SQL directly (for
		 *          example: SELECT COUNT(*) FROM sample_objectives WHERE value < 1). NaN is stored as NULL and -0.0
		 *          as an 8-byte BLOB, because SQLite may not keep the sign of a REAL -0.0.
		 */
		class SqliteStore
		{
		public:
			/// Summary of one session, for listing and progress reports.
			struct SessionInfo
			{
				std::int64_t id = 0;         ///< Session identifier.
				std::string name;            ///< Name given at creation.
				std::size_t samples = 0;     ///< Number of samples.
				std::size_t evaluated = 0;   ///< Number of samples already evaluated.
				std::size_t feasible = 0;    ///< Number of evaluated samples with no violation and no failure.
				std::size_t pareto = 0;      ///< Size of the Pareto front (0 until the session is complete).
			};

			/// Opens (or creates) the database file @p path and makes sure its schema exists.
			explicit SqliteStore(const std::string& path);
			~SqliteStore();

			SqliteStore(const SqliteStore&) = delete;
			SqliteStore& operator=(const SqliteStore&) = delete;

			/**
			 * @brief Creates a session with its samples, all still to be evaluated.
			 * @param name       Name of the session (not necessarily unique).
			 * @param problem    Problem the samples belong to; its description is stored with the session.
			 * @param samples    Decision vectors. Each must have problem.numVariables() entries.
			 * @param parameters Parameters of the run, stored as strings (for example algorithm name and seed).
			 * @return Identifier of the new session.
			 */
			std::int64_t createSession(const std::string& name, const Problem& problem,
			                           const std::vector<std::vector<double>>& samples,
			                           const std::map<std::string, std::string>& parameters = {});

			/// All sessions, in creation order.
			std::vector<SessionInfo> sessions() const;

			/// Parameters stored with session @p id.
			std::map<std::string, std::string> parameters(std::int64_t id) const;

			/**
			 * @brief Evaluates the pending samples of session @p id with @p problem.
			 * @details Points are evaluated with evaluateOrFail(), so a point that throws is stored as failed.
			 *          Whenever no sample is pending at the end of the call, the Pareto front is recomputed and stored.
			 * @param id Session to evaluate.
			 * @param problem Problem of the session: it must be the one stored with it.
			 * @param maxPoints Upper bound on the number of samples evaluated by this call.
			 * @param batchSize Number of samples per transaction.
			 * @return Number of samples evaluated by this call.
			 * @throws std::runtime_error if the session does not exist or @p problem is not the one of the session.
			 */
			std::size_t evaluate(std::int64_t id, const Problem& problem,
			                     std::size_t maxPoints = std::numeric_limits<std::size_t>::max(),
			                     std::size_t batchSize = 64);

			/**
			 * @brief Loads a complete session.
			 * @throws std::runtime_error if the session does not exist or still has pending samples.
			 */
			Dataset load(std::int64_t id) const;

		private:
			struct Impl;
			std::unique_ptr<Impl> impl_;
		};
	}
}
