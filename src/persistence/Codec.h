/**
 * @file Codec.h
 * @brief Text codecs shared by the JSON and XML stores: reals, senses and whole-file I/O.
 */
#pragma once
#include "Persistence.h"
#include <string>
#include <string_view>

namespace AnalysisGenerator::Persistence::detail
{
	/**
	 * @brief Text form of a double that reads back with the same bits (shortest round-trip form).
	 * @details Non-finite values are written as "nan", "inf" and "-inf"; -0.0 is written as "-0".
	 */
	std::string formatReal(double value);

	/**
	 * @brief Inverse of formatReal().
	 * @details Besides the forms above, any spelling that std::from_chars accepts is read, for example "NaN",
	 *          "INF" or "infinity".
	 * @throws std::runtime_error if @p text is not a number in one of those forms.
	 */
	double parseReal(std::string_view text);

	/// Sense name used by the text formats: "minimize" or "maximize".
	std::string senseName(Sense sense);

	/// Inverse of senseName().
	Sense parseSense(std::string_view name);

	/// Reads a whole file. @throws std::runtime_error if it cannot be opened.
	std::string readFile(const std::string& path);

	/// Writes a whole file, replacing it. @throws std::runtime_error if it cannot be written.
	void writeFile(const std::string& path, const std::string& content);

	/// Throws std::runtime_error with @p message when @p condition is false.
	void require(bool condition, const std::string& message);
}
