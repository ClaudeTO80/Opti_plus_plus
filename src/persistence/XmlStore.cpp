/**
 * @file XmlStore.cpp
 * @brief XML form of a Dataset: the layout, and the mapping of its fields to elements and attributes.
 */
// XML form of a Dataset, written and read with TK4CPP::XML (libxml2 backend).
//
// Layout of the document:
//   <optipp-dataset format="1">
//     <problem constraints="n">
//       <variable lower="..." upper="..."/>        one per variable
//       <objective sense="minimize"/>              one per objective
//     </problem>
//     <samples>
//       <sample><x>...</x>...</sample>             one <x> per variable
//     </samples>
//     <evaluations>
//       <evaluation failed="0"><objective>..</objective><constraint>..</constraint></evaluation>
//     </evaluations>
//     <pareto><index>..</index></pareto>
//   </optipp-dataset>
// Every real is written with detail::formatReal(), so it reads back with the same bits.
#include "Codec.h"
#include "Persistence.h"
#include <TK4CPP/XML/XmlLibxml2.h>
#include <charconv>
#include <memory>
#include <stdexcept>
#include <system_error>
#include <string>
#include <vector>

namespace AnalysisGenerator::Persistence
{
	namespace
	{
		using TK4CPP::XML::IXmlElement;

		/** @brief Appends one child element with the given tag for each value, with the text from detail::formatReal(). */
		void appendReals(const std::shared_ptr<IXmlElement>& parent, const char* tag, const std::vector<double>& values)
		{
			for (double v : values)
				parent->appendChild(tag)->setValue(detail::formatReal(v));
		}

		/** @brief Returns an attribute value. Throws if the element does not have that attribute. */
		std::string requiredAttribute(const IXmlElement& element, const char* name)
		{
			auto attribute = element.attribute(name);
			detail::require(attribute != nullptr, "<" + element.name() + "> has no attribute '" + name + "'");
			return attribute->value();
		}

		// Children of an element with the given name, in document order.
		std::vector<std::shared_ptr<IXmlElement>> childrenNamed(const IXmlElement& element, const char* name)
		{
			std::vector<std::shared_ptr<IXmlElement>> out;
			for (const auto& child : element.children())
				if (child->name() == name)
					out.push_back(child);
			return out;
		}

		/** @brief Returns the only child with the given name. Throws if there is not exactly one. */
		std::shared_ptr<IXmlElement> onlyChild(const IXmlElement& element, const char* name)
		{
			auto found = childrenNamed(element, name);
			detail::require(found.size() == 1, "<" + element.name() + "> must hold exactly one <" + name + ">");
			return found.front();
		}

		/** @brief Parses the whole text as a decimal index. Throws if it is not one. */
		std::size_t indexValue(const std::string& text)
		{
			std::size_t value = 0;
			auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), value);
			detail::require(ec == std::errc() && end == text.data() + text.size(),
			                "'" + text + "' is not an index");
			return value;
		}

		/** @brief Reads the text of every child with the given name as a real. Returns an empty vector if there is none. */
		std::vector<double> realsOf(const IXmlElement& element, const char* childName)
		{
			std::vector<double> out;
			for (const auto& child : childrenNamed(element, childName))
				out.push_back(detail::parseReal(child->value()));
			return out;
		}
	}

	// Layout: the root has format="1". problem has constraints, one variable element per bound with lower and upper
	// attributes, and one objective element per sense. samples, evaluations and pareto hold the elements shown above.
	// failed is written as "1" or "0". Reals use detail::formatReal(); indices are written in decimal.
	std::string toXml(const Dataset& data)
	{
		validate(data);

		auto doc = TK4CPP::XML::LibXml2Document::create("optipp-dataset");
		auto root = doc->root();
		root->setAttribute("format", "1");

		auto problem = root->appendChild("problem");
		problem->setAttribute("constraints", std::to_string(data.numConstraints));
		for (const auto& [lo, hi] : data.bounds)
		{
			auto variable = problem->appendChild("variable");
			variable->setAttribute("lower", detail::formatReal(lo));
			variable->setAttribute("upper", detail::formatReal(hi));
		}
		for (Sense s : data.senses)
			problem->appendChild("objective")->setAttribute("sense", detail::senseName(s));

		auto samples = root->appendChild("samples");
		for (const auto& x : data.samples)
			appendReals(samples->appendChild("sample"), "x", x);

		auto evaluations = root->appendChild("evaluations");
		for (const Evaluation& e : data.evaluations)
		{
			auto node = evaluations->appendChild("evaluation");
			node->setAttribute("failed", e.failed ? "1" : "0");
			appendReals(node, "objective", e.objectives);
			appendReals(node, "constraint", e.constraints);
		}

		auto pareto = root->appendChild("pareto");
		for (std::size_t idx : data.pareto)
			pareto->appendChild("index")->setValue(std::to_string(idx));

		return doc->saveToString();
	}

	// The root must be optipp-dataset with format="1". problem, samples, evaluations and pareto must each occur
	// exactly once. Required attributes are read with requiredAttribute(); failed must be "0" or "1". The problem
	// part is compared with problem (requireSameProblem) before the samples are read. validate() runs at the end.
	Dataset fromXml(const std::string& text, const Problem& problem)
	{
		auto doc = TK4CPP::XML::LibXml2Document::create();
		detail::require(doc->loadFromString(text), "invalid XML: " + doc->lastError());

		auto root = doc->root();
		detail::require(root && root->name() == "optipp-dataset", "not an optipp-dataset document");
		detail::require(requiredAttribute(*root, "format") == "1", "unsupported dataset format version");

		Dataset data;
		auto problemNode = onlyChild(*root, "problem");
		data.numConstraints = indexValue(requiredAttribute(*problemNode, "constraints"));
		for (const auto& variable : childrenNamed(*problemNode, "variable"))
			data.bounds.emplace_back(detail::parseReal(requiredAttribute(*variable, "lower")),
			                         detail::parseReal(requiredAttribute(*variable, "upper")));
		for (const auto& objective : childrenNamed(*problemNode, "objective"))
			data.senses.push_back(detail::parseSense(requiredAttribute(*objective, "sense")));
		requireSameProblem(data, problem);

		for (const auto& sample : childrenNamed(*onlyChild(*root, "samples"), "sample"))
			data.samples.push_back(realsOf(*sample, "x"));

		for (const auto& node : childrenNamed(*onlyChild(*root, "evaluations"), "evaluation"))
		{
			Evaluation e;
			const std::string failed = requiredAttribute(*node, "failed");
			detail::require(failed == "0" || failed == "1", "'failed' must be 0 or 1");
			e.failed = failed == "1";
			e.objectives = realsOf(*node, "objective");
			e.constraints = realsOf(*node, "constraint");
			data.evaluations.push_back(std::move(e));
		}

		for (const auto& index : childrenNamed(*onlyChild(*root, "pareto"), "index"))
			data.pareto.push_back(indexValue(index->value()));

		validate(data);
		return data;
	}

	void saveXml(const std::string& path, const Dataset& data)
	{
		detail::writeFile(path, toXml(data));
	}

	Dataset loadXml(const std::string& path, const Problem& problem)
	{
		return fromXml(detail::readFile(path), problem);
	}
}
