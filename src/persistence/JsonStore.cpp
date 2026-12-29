/**
 * @file JsonStore.cpp
 * @brief JSON form of a Dataset: the layout, and the mapping of its fields to JSON values.
 */
// JSON form of a Dataset, written and read with TK4CPP::JSON.
//
// Layout of the document:
//   {
//     "format": "optipp-dataset", "version": 1,
//     "problem":      { "bounds": [[lo, hi], ...], "senses": ["minimize", ...], "constraints": n },
//     "samples":      [[x0, x1, ...], ...],
//     "evaluations":  [{ "failed": false, "objectives": [...], "constraints": [...] }, ...],
//     "pareto":       [index, ...]
//   }
// Reals are JSON numbers; the non-finite values, which JSON cannot hold, are the strings "nan", "inf" and "-inf"
// (detail::formatReal). The TK4CPP::JSON backends keep the sign of -0.0 and the bits of finite doubles.
#include "Codec.h"
#include "Persistence.h"
#include <TK4CPP/JSON/Json.h>
#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <string>

namespace AnalysisGenerator::Persistence
{
	namespace
	{
		using TK4CPP::JSON::Value;

		/** @brief Wraps a real as a JSON number, or as the string from detail::formatReal() when it is not finite. */
		Value realValue(double v)
		{
			if (std::isfinite(v))
				return Value(v);
			return Value(detail::formatReal(v));
		}

		/** @brief Reads a real from a JSON number, or from a string accepted by detail::parseReal(). Throws for other types. */
		double realOf(const Value& v)
		{
			if (v.isNumber())
			{
				auto d = v.asDouble();
				detail::require(d.has_value(), "a number is not readable as a double");
				return *d;
			}
			detail::require(v.isString(), "a real must be a number or one of the strings nan, inf, -inf");
			auto s = v.asString();
			detail::require(s.has_value(), "a string is not readable");
			return detail::parseReal(*s);
		}

		/** @brief Returns the value of an object member. Throws if the key is missing. */
		const Value& member(const Value& object, std::string_view key)
		{
			auto r = object.get(key);
			detail::require(r.has_value(), "missing field '" + std::string(key) + "'");
			return r->get();
		}

		/** @brief Returns the elements of an array. Throws, naming @p what, if the value is not an array. */
		const Value::Array& arrayOf(const Value& v, std::string_view what)
		{
			auto r = v.asArray();
			detail::require(r.has_value(), std::string(what) + " must be an array");
			return r->get();
		}

		/** @brief Reads a non-negative integer. Throws if the value is not an integer or is negative. */
		std::size_t indexOf(const Value& v)
		{
			auto i = v.asInt64();
			detail::require(i.has_value() && *i >= 0, "an index must be a non-negative integer");
			return static_cast<std::size_t>(*i);
		}

		/** @brief Converts a vector of reals to a JSON array, one element at a time with realValue(). */
		Value realArray(const std::vector<double>& xs)
		{
			Value::Array out;
			out.reserve(xs.size());
			for (double x : xs)
				out.push_back(realValue(x));
			return Value(std::move(out));
		}

		/** @brief Reads a JSON array of reals with realOf(). Throws, naming @p what, if the value is not an array. */
		std::vector<double> realsOf(const Value& v, std::string_view what)
		{
			const auto& array = arrayOf(v, what);
			std::vector<double> out;
			out.reserve(array.size());
			for (const Value& item : array)
				out.push_back(realOf(item));
			return out;
		}
	}

	// Mapping: bounds are [lo, hi] pairs, senses are "minimize" or "maximize", and constraints is an integer.
	// Samples, objectives and constraints are arrays of reals; failed is a boolean; pareto holds integer indices.
	// The Dataset is validated first, so an inconsistent one is not written.
	std::string toJson(const Dataset& data)
	{
		validate(data);

		Value::Array bounds;
		for (const auto& [lo, hi] : data.bounds)
			bounds.push_back(realArray({ lo, hi }));

		Value::Array senses;
		for (Sense s : data.senses)
			senses.push_back(Value(detail::senseName(s)));

		Value problem{ Value::Object{
			{ "bounds", Value(std::move(bounds)) },
			{ "senses", Value(std::move(senses)) },
			{ "constraints", Value(static_cast<std::int64_t>(data.numConstraints)) },
		} };

		Value::Array samples;
		for (const auto& x : data.samples)
			samples.push_back(realArray(x));

		Value::Array evaluations;
		for (const Evaluation& e : data.evaluations)
		{
			evaluations.push_back(Value(Value::Object{
				{ "failed", Value(e.failed) },
				{ "objectives", realArray(e.objectives) },
				{ "constraints", realArray(e.constraints) },
			}));
		}

		Value::Array pareto;
		for (std::size_t idx : data.pareto)
			pareto.push_back(Value(static_cast<std::int64_t>(idx)));

		Value root{ Value::Object{
			{ "format", Value("optipp-dataset") },
			{ "version", Value(std::int64_t{ 1 }) },
			{ "problem", std::move(problem) },
			{ "samples", Value(std::move(samples)) },
			{ "evaluations", Value(std::move(evaluations)) },
			{ "pareto", Value(std::move(pareto)) },
		} };

		return TK4CPP::JSON::serialize(root, { .pretty = true });
	}

	// Checks the format tag and version 1, then reads the problem part and requires it to match problem
	// (requireSameProblem) before any sample is read. validate() runs at the end. A JSON syntax error is
	// reported with the message of the parser.
	Dataset fromJson(const std::string& text, const Problem& problem)
	{
		auto parsed = TK4CPP::JSON::parse(text);
		if (!parsed)
			throw std::runtime_error("persistence: invalid JSON: " + parsed.error().message);
		const Value& root = *parsed;

		auto format = member(root, "format").asString();
		detail::require(format.has_value() && *format == "optipp-dataset", "not an optipp-dataset document");
		auto version = member(root, "version").asInt64();
		detail::require(version.has_value() && *version == 1, "unsupported dataset version");

		Dataset data;
		const Value& prob = member(root, "problem");
		for (const Value& pair : arrayOf(member(prob, "bounds"), "bounds"))
		{
			auto lh = realsOf(pair, "a bound");
			detail::require(lh.size() == 2, "a bound must hold a lower and an upper value");
			data.bounds.emplace_back(lh[0], lh[1]);
		}
		for (const Value& s : arrayOf(member(prob, "senses"), "senses"))
		{
			auto name = s.asString();
			detail::require(name.has_value(), "a sense must be a string");
			data.senses.push_back(detail::parseSense(*name));
		}
		data.numConstraints = indexOf(member(prob, "constraints"));
		requireSameProblem(data, problem);

		for (const Value& x : arrayOf(member(root, "samples"), "samples"))
			data.samples.push_back(realsOf(x, "a sample"));

		for (const Value& item : arrayOf(member(root, "evaluations"), "evaluations"))
		{
			Evaluation e;
			auto failed = member(item, "failed").asBool();
			detail::require(failed.has_value(), "'failed' must be a boolean");
			e.failed = *failed;
			e.objectives = realsOf(member(item, "objectives"), "objectives");
			e.constraints = realsOf(member(item, "constraints"), "constraints");
			data.evaluations.push_back(std::move(e));
		}

		for (const Value& idx : arrayOf(member(root, "pareto"), "pareto"))
			data.pareto.push_back(indexOf(idx));

		validate(data);
		return data;
	}

	void saveJson(const std::string& path, const Dataset& data)
	{
		detail::writeFile(path, toJson(data));
	}

	Dataset loadJson(const std::string& path, const Problem& problem)
	{
		return fromJson(detail::readFile(path), problem);
	}
}
