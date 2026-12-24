#include "DistributedExecution.h"

#include <charconv>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string_view>

namespace AnalysisGenerator
{
	namespace
	{
		// ---------------------------------------------------------------- writing

		void appendNumber(std::string& out, double v)
		{
			if (std::isnan(v))
			{
				out += "\"nan\"";
				return;
			}
			if (std::isinf(v))
			{
				out += v > 0 ? "\"inf\"" : "\"-inf\"";
				return;
			}
			char buf[32];
			auto res = std::to_chars(buf, buf + sizeof buf, v, std::chars_format::general, 17);
			out.append(buf, res.ptr);
		}

		void appendNumberArray(std::string& out, const std::vector<double>& v)
		{
			out += '[';
			for (std::size_t i = 0; i < v.size(); ++i)
			{
				if (i)
					out += ',';
				appendNumber(out, v[i]);
			}
			out += ']';
		}

		// ---------------------------------------------------------------- reading

		/// Minimal JSON document model: enough for the wire schema (no unicode escapes beyond ASCII).
		struct Json
		{
			enum class Type { Null, Bool, Number, String, Array, Object };
			Type type = Type::Null;
			bool boolean = false;
			double number = 0.0;
			std::string str;
			std::vector<Json> items;        ///< Array elements.
			std::vector<std::string> keys;  ///< Object keys, parallel to values.
			std::vector<Json> values;       ///< Object values, parallel to keys.
		};

		class JsonParser
		{
		public:
			explicit JsonParser(std::string_view text) : s_(text) {}

			Json parseDocument()
			{
				Json v = parseValue(0);
				skipWs();
				if (pos_ != s_.size())
					fail("trailing characters");
				return v;
			}

		private:
			[[noreturn]] void fail(const std::string& what) const
			{
				throw std::runtime_error("optipp wire: " + what + " at offset " + std::to_string(pos_));
			}

			void skipWs()
			{
				while (pos_ < s_.size() && (s_[pos_] == ' ' || s_[pos_] == '\n' || s_[pos_] == '\r' || s_[pos_] == '\t'))
					++pos_;
			}

			char peek()
			{
				skipWs();
				if (pos_ >= s_.size())
					fail("unexpected end of input");
				return s_[pos_];
			}

			void expect(char c)
			{
				if (peek() != c)
					fail(std::string("expected '") + c + "'");
				++pos_;
			}

			Json parseValue(int depth)
			{
				if (depth > 32)
					fail("nesting too deep");
				char c = peek();
				if (c == '{')
					return parseObject(depth);
				if (c == '[')
					return parseArray(depth);
				if (c == '"')
				{
					Json j;
					j.type = Json::Type::String;
					j.str = parseString();
					return j;
				}
				if (c == 't' || c == 'f' || c == 'n')
					return parseLiteral();
				return parseNumber();
			}

			Json parseObject(int depth)
			{
				Json j;
				j.type = Json::Type::Object;
				expect('{');
				if (peek() == '}')
				{
					++pos_;
					return j;
				}
				for (;;)
				{
					if (peek() != '"')
						fail("expected object key");
					std::string key = parseString();
					expect(':');
					j.keys.push_back(std::move(key));
					j.values.push_back(parseValue(depth + 1));
					char c = peek();
					++pos_;
					if (c == '}')
						break;
					if (c != ',')
						fail("expected ',' or '}'");
				}
				return j;
			}

			Json parseArray(int depth)
			{
				Json j;
				j.type = Json::Type::Array;
				expect('[');
				if (peek() == ']')
				{
					++pos_;
					return j;
				}
				for (;;)
				{
					j.items.push_back(parseValue(depth + 1));
					char c = peek();
					++pos_;
					if (c == ']')
						break;
					if (c != ',')
						fail("expected ',' or ']'");
				}
				return j;
			}

			std::string parseString()
			{
				expect('"');
				std::string out;
				for (;;)
				{
					if (pos_ >= s_.size())
						fail("unterminated string");
					char c = s_[pos_++];
					if (c == '"')
						return out;
					if (c != '\\')
					{
						out += c;
						continue;
					}
					if (pos_ >= s_.size())
						fail("unterminated escape");
					char e = s_[pos_++];
					switch (e)
					{
					case '"': out += '"'; break;
					case '\\': out += '\\'; break;
					case '/': out += '/'; break;
					case 'n': out += '\n'; break;
					case 't': out += '\t'; break;
					case 'r': out += '\r'; break;
					case 'b': out += '\b'; break;
					case 'f': out += '\f'; break;
					default: fail("unsupported escape sequence");
					}
				}
			}

			Json parseLiteral()
			{
				Json j;
				auto matches = [this](std::string_view word)
				{
					return s_.substr(pos_, word.size()) == word;
				};
				if (matches("true"))
				{
					pos_ += 4;
					j.type = Json::Type::Bool;
					j.boolean = true;
				}
				else if (matches("false"))
				{
					pos_ += 5;
					j.type = Json::Type::Bool;
				}
				else if (matches("null"))
				{
					pos_ += 4;
				}
				else
				{
					fail("unknown literal");
				}
				return j;
			}

			Json parseNumber()
			{
				char c = s_[pos_];  // peek() guarantees pos_ < size
				if (c != '-' && !(c >= '0' && c <= '9'))
					fail("expected a value");
				double v = 0.0;
				const char* first = s_.data() + pos_;
				const char* last = s_.data() + s_.size();
				auto res = std::from_chars(first, last, v);
				if (res.ec != std::errc() || res.ptr == first)
					fail("malformed number");
				pos_ += static_cast<std::size_t>(res.ptr - first);
				Json j;
				j.type = Json::Type::Number;
				j.number = v;
				return j;
			}

			std::string_view s_;
			std::size_t pos_ = 0;
		};

		const Json& field(const Json& obj, std::string_view key)
		{
			if (obj.type != Json::Type::Object)
				throw std::runtime_error("optipp wire: expected an object");
			for (std::size_t i = 0; i < obj.keys.size(); ++i)
				if (obj.keys[i] == key)
					return obj.values[i];
			throw std::runtime_error("optipp wire: missing field '" + std::string(key) + "'");
		}

		const std::vector<Json>& arrayOf(const Json& j)
		{
			if (j.type != Json::Type::Array)
				throw std::runtime_error("optipp wire: expected an array");
			return j.items;
		}

		double numberOf(const Json& j)
		{
			if (j.type == Json::Type::Number)
				return j.number;
			if (j.type == Json::Type::String)
			{
				if (j.str == "nan")
					return std::numeric_limits<double>::quiet_NaN();
				if (j.str == "inf")
					return std::numeric_limits<double>::infinity();
				if (j.str == "-inf")
					return -std::numeric_limits<double>::infinity();
			}
			throw std::runtime_error("optipp wire: expected a number");
		}

		std::vector<double> numberArray(const Json& j)
		{
			std::vector<double> out;
			for (const Json& item : arrayOf(j))
				out.push_back(numberOf(item));
			return out;
		}

		void requireFormat(const Json& doc, std::string_view format)
		{
			if (field(doc, "format").str != format)
				throw std::runtime_error("optipp wire: not a '" + std::string(format) + "' document");
			if (numberOf(field(doc, "version")) != 1.0)
				throw std::runtime_error("optipp wire: unsupported version");
		}

		std::string readFile(const std::filesystem::path& path)
		{
			std::ifstream in(path, std::ios::binary);
			if (!in)
				throw std::runtime_error("cannot open " + path.string());
			std::ostringstream buf;
			buf << in.rdbuf();
			return buf.str();
		}

		void writeFile(const std::filesystem::path& path, const std::string& text)
		{
			std::ofstream out(path, std::ios::binary | std::ios::trunc);
			if (!out)
				throw std::runtime_error("cannot write " + path.string());
			out << text;
			out.flush();
			if (!out)
				throw std::runtime_error("write failed for " + path.string());
		}
	}

	namespace Wire
	{
		std::string encodeJob(const Problem& problem, const std::vector<std::vector<double>>& samples)
		{
			std::string out = "{\"format\":\"optipp-job\",\"version\":1";
			out += ",\"numVariables\":" + std::to_string(problem.numVariables());
			out += ",\"numObjectives\":" + std::to_string(problem.numObjectives());
			out += ",\"numConstraints\":" + std::to_string(problem.numConstraints());

			out += ",\"bounds\":[";
			for (std::size_t i = 0; i < problem.bounds().size(); ++i)
			{
				if (i)
					out += ',';
				appendNumberArray(out, { problem.bounds()[i].first, problem.bounds()[i].second });
			}
			out += "],\"senses\":[";
			for (std::size_t k = 0; k < problem.senses().size(); ++k)
			{
				if (k)
					out += ',';
				out += problem.senses()[k] == Sense::Minimize ? "\"min\"" : "\"max\"";
			}
			out += "],\"samples\":[";
			for (std::size_t i = 0; i < samples.size(); ++i)
			{
				if (samples[i].size() != problem.numVariables())
					throw std::invalid_argument("Wire::encodeJob: sample " + std::to_string(i) + " has the wrong dimension");
				if (i)
					out += ',';
				appendNumberArray(out, samples[i]);
			}
			out += "]}";
			return out;
		}

		std::vector<std::vector<double>> decodeJob(const std::string& text, const Problem& problem)
		{
			Json doc = JsonParser(text).parseDocument();
			requireFormat(doc, "optipp-job");

			if (numberOf(field(doc, "numVariables")) != static_cast<double>(problem.numVariables()) ||
			    numberOf(field(doc, "numObjectives")) != static_cast<double>(problem.numObjectives()) ||
			    numberOf(field(doc, "numConstraints")) != static_cast<double>(problem.numConstraints()))
				throw std::runtime_error("optipp wire: job describes a different problem (dimensions)");

			const auto& bounds = arrayOf(field(doc, "bounds"));
			if (bounds.size() != problem.bounds().size())
				throw std::runtime_error("optipp wire: job describes a different problem (bounds)");
			for (std::size_t i = 0; i < bounds.size(); ++i)
			{
				std::vector<double> b = numberArray(bounds[i]);
				if (b.size() != 2 || b[0] != problem.bounds()[i].first || b[1] != problem.bounds()[i].second)
					throw std::runtime_error("optipp wire: job describes a different problem (bounds)");
			}

			const auto& senses = arrayOf(field(doc, "senses"));
			if (senses.size() != problem.senses().size())
				throw std::runtime_error("optipp wire: job describes a different problem (senses)");
			for (std::size_t k = 0; k < senses.size(); ++k)
			{
				const std::string& s = senses[k].str;
				bool minimise = problem.senses()[k] == Sense::Minimize;
				if (!((s == "min" && minimise) || (s == "max" && !minimise)))
					throw std::runtime_error("optipp wire: job describes a different problem (senses)");
			}

			std::vector<std::vector<double>> samples;
			for (const Json& row : arrayOf(field(doc, "samples")))
			{
				samples.push_back(numberArray(row));
				if (samples.back().size() != problem.numVariables())
					throw std::runtime_error("optipp wire: sample has the wrong dimension");
			}
			return samples;
		}

		std::string encodeResults(const std::vector<Evaluation>& evaluations)
		{
			std::string out = "{\"format\":\"optipp-results\",\"version\":1";
			out += ",\"count\":" + std::to_string(evaluations.size());
			out += ",\"results\":[";
			for (std::size_t i = 0; i < evaluations.size(); ++i)
			{
				const Evaluation& e = evaluations[i];
				if (i)
					out += ',';
				out += "{\"failed\":";
				out += e.failed ? "true" : "false";
				out += ",\"objectives\":";
				appendNumberArray(out, e.objectives);
				out += ",\"constraints\":";
				appendNumberArray(out, e.constraints);
				out += '}';
			}
			out += "]}";
			return out;
		}

		std::vector<Evaluation> decodeResults(const std::string& text, const Problem& problem, std::size_t expectedCount)
		{
			Json doc = JsonParser(text).parseDocument();
			requireFormat(doc, "optipp-results");
			if (numberOf(field(doc, "count")) != static_cast<double>(expectedCount))
				throw std::runtime_error("optipp wire: result count does not match the job");

			const auto& rows = arrayOf(field(doc, "results"));
			if (rows.size() != expectedCount)
				throw std::runtime_error("optipp wire: result count does not match the job");

			std::vector<Evaluation> out;
			out.reserve(rows.size());
			for (const Json& row : rows)
			{
				Evaluation e;
				const Json& failed = field(row, "failed");
				if (failed.type != Json::Type::Bool)
					throw std::runtime_error("optipp wire: 'failed' must be a boolean");
				e.failed = failed.boolean;
				e.objectives = numberArray(field(row, "objectives"));
				e.constraints = numberArray(field(row, "constraints"));
				if (e.objectives.size() != problem.numObjectives() || e.constraints.size() != problem.numConstraints())
					throw std::runtime_error("optipp wire: result shape does not match the problem");
				out.push_back(std::move(e));
			}
			return out;
		}
	}

	int runWorkerIfRequested(int argc, char* argv[], const Problem& problem)
	{
		if (argc != 4 || std::string_view(argv[1]) != Wire::kWorkerFlag)
			return -1;
		try
		{
			std::vector<std::vector<double>> samples = Wire::decodeJob(readFile(argv[2]), problem);
			std::vector<Evaluation> evaluations;
			evaluations.reserve(samples.size());
			for (const auto& x : samples)
				evaluations.push_back(evaluateOrFail(problem, x));
			writeFile(argv[3], Wire::encodeResults(evaluations));
			return 0;
		}
		catch (const std::exception& e)
		{
			std::cerr << "optipp worker: " << e.what() << '\n';
			return 3;
		}
	}
}
