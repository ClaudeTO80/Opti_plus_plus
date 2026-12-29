/**
 * @file Dataset.cpp
 * @brief Problem description, validation, Pareto front and the text codec of Dataset.
 */
#include "Persistence.h"
#include "Codec.h"
#include "Algorithm.h"
#include "Pareto.h"
#include <charconv>
#include <cmath>
#include <fstream>
#include <iterator>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <system_error>

namespace AnalysisGenerator::Persistence
{
	Dataset describe(const Problem& problem)
	{
		Dataset data;
		data.bounds = problem.bounds();
		data.senses = problem.senses();
		data.numConstraints = problem.numConstraints();
		return data;
	}

	void validate(const Dataset& data)
	{
		for (std::size_t i = 0; i < data.samples.size(); ++i)
			detail::require(data.samples[i].size() == data.bounds.size(),
			                "sample " + std::to_string(i) + " has " + std::to_string(data.samples[i].size()) +
			                " variables, the problem has " + std::to_string(data.bounds.size()));

		detail::require(data.evaluations.empty() || data.evaluations.size() == data.samples.size(),
		                "there are " + std::to_string(data.evaluations.size()) + " evaluations for " +
		                std::to_string(data.samples.size()) + " samples");

		for (std::size_t i = 0; i < data.evaluations.size(); ++i)
		{
			const Evaluation& e = data.evaluations[i];
			detail::require(e.objectives.size() == data.senses.size(),
			                "evaluation " + std::to_string(i) + " has " + std::to_string(e.objectives.size()) +
			                " objectives, the problem has " + std::to_string(data.senses.size()));
			detail::require(e.constraints.size() == data.numConstraints,
			                "evaluation " + std::to_string(i) + " has " + std::to_string(e.constraints.size()) +
			                " constraints, the problem has " + std::to_string(data.numConstraints));
		}

		for (std::size_t idx : data.pareto)
			detail::require(idx < data.samples.size(),
			                "Pareto index " + std::to_string(idx) + " is out of range");
	}

	void requireSameProblem(const Dataset& data, const Problem& problem)
	{
		detail::require(data.bounds == problem.bounds(),
		                "the stored variable bounds differ from the problem's bounds");
		detail::require(data.senses == problem.senses(),
		                "the stored objective senses differ from the problem's senses");
		detail::require(data.numConstraints == problem.numConstraints(),
		                "the stored number of constraints (" + std::to_string(data.numConstraints) +
		                ") differs from the problem's (" + std::to_string(problem.numConstraints()) + ")");
	}

	std::vector<std::size_t> paretoFront(const Problem& problem, const std::vector<Evaluation>& evaluations)
	{
		std::vector<std::size_t> front;
		if (evaluations.empty())
			return front;

		std::vector<std::vector<double>> fMin;
		std::vector<double> violation;
		fMin.reserve(evaluations.size());
		violation.reserve(evaluations.size());
		for (const Evaluation& e : evaluations)
		{
			fMin.push_back(Algorithm::toMinimisation(problem, e.objectives));
			violation.push_back(violationOf(e));
		}

		auto fronts = Pareto::nonDominatedSort(fMin, violation);
		if (fronts.empty())
			return front;
		for (std::size_t idx : fronts.front())
			if (!evaluations[idx].failed && violation[idx] == 0.0)
				front.push_back(idx);
		return front;
	}

	namespace detail
	{
		void require(bool condition, const std::string& message)
		{
			if (!condition)
				throw std::runtime_error("persistence: " + message);
		}

		std::string formatReal(double value)
		{
			if (std::isnan(value))
				return "nan";
			if (std::isinf(value))
				return value > 0 ? "inf" : "-inf";

			// to_chars without a precision gives the shortest form that reads back to the same value.
			char buffer[64];
			auto [end, ec] = std::to_chars(buffer, buffer + sizeof(buffer), value);
			if (ec != std::errc())
				throw std::runtime_error("persistence: cannot format a double");
			return std::string(buffer, end);
		}

		double parseReal(std::string_view text)
		{
			// The three non-finite spellings are matched first. Otherwise from_chars reads the text, and all of it must be used.
			if (text == "nan")
				return std::numeric_limits<double>::quiet_NaN();
			if (text == "inf")
				return std::numeric_limits<double>::infinity();
			if (text == "-inf")
				return -std::numeric_limits<double>::infinity();

			double value = 0.0;
			auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), value);
			require(ec == std::errc() && end == text.data() + text.size(),
			        "'" + std::string(text) + "' is not a number");
			return value;
		}

		std::string senseName(Sense sense)
		{
			return sense == Sense::Minimize ? "minimize" : "maximize";
		}

		Sense parseSense(std::string_view name)
		{
			if (name == "minimize")
				return Sense::Minimize;
			if (name == "maximize")
				return Sense::Maximize;
			require(false, "unknown objective sense '" + std::string(name) + "'");
			return Sense::Minimize;
		}

		std::string readFile(const std::string& path)
		{
			std::ifstream in(path, std::ios::binary);
			if (!in)
				throw std::runtime_error("persistence: cannot open '" + path + "' for reading");
			return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
		}

		void writeFile(const std::string& path, const std::string& content)
		{
			std::ofstream out(path, std::ios::binary | std::ios::trunc);
			if (!out)
				throw std::runtime_error("persistence: cannot open '" + path + "' for writing");
			out << content;
			out.close();
			if (!out)
				throw std::runtime_error("persistence: cannot write '" + path + "'");
		}
	}
}
