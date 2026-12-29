#pragma once
#include "AnGenUtils.h"
#include <map>
#include <string>
#include <vector>
#include <memory>
#include <type_traits>
#include <iostream>
#include <sstream>



namespace AnalysisGenerator
{
	/// @brief A single named option of a generator. Its value is stored as text and converted when read.
	class GeneratorOption
	{
	public:
		/// Sets the value from a string.
		void value(std::string value);
		template<
			typename T, //real type
			typename = typename std::enable_if_t<std::is_arithmetic_v<T>> >
		/// Sets the value from an arithmetic type.
		void value(T value) { value_ = Utils::Stringify(value); }
		template<
			typename T, //real type
			typename = typename std::enable_if_t<std::is_arithmetic_v<T>> >
		/// Sets the value from a vector of arithmetic values.
		void value(std::vector<T> value) { value_ = Utils::Stringify(value); }
		/// Returns the value as text.
		std::string asString();
		

		template<
			typename T,
			typename = typename std::enable_if_t<std::is_arithmetic_v<T>>>
		/// Returns the value converted to T.
		T value() 
		{ 
			std::stringstream ss(value_);
			T t;
			ss >> t;
			return t;

			/*if (std::is_same_v<T, double>)
				return std::stod(value_);
		
			if (std::is_same_v<T, float>)
				return std::stof(value_);

			if (std::is_same_v<T, int>)
				return std::stoi(value_);*/

			//if (std::is_same_v<T, std::string>)
			//	return value_;
		};

		//template<
		//	typename T, //real type
		//	typename = typename std::enable_if_t<std::is_arithmetic_v<T>>>
		//	T value()
		//{
		//	if (std::is_same_v<T, double>)
		//		return std::stod(value_);

		//	if (std::is_same_v<T, float>)
		//		return std::stof(value_);

		//	if (std::is_same_v<T, int>)
		//		return std::stoi(value_);

		//	/*if (std::is_same_v<T, std::string>)
		//		return value_;*/
		//};
		
	private:
		friend class GeneratorOptions;

		GeneratorOption(std::string name, const std::string& def);
		GeneratorOption(std::string name);
		GeneratorOption(const std::shared_ptr<GeneratorOption>& src)
		{
			if (src.get())
			{
				name_ = src->name_;
				value_ = src->asString();
			}
		}
		std::string value_;
		std::string name_;

	};

	/// @brief Set of named options of a generator.
	class GeneratorOptions
	{
	public:


		GeneratorOptions();

		/// Adds a string option and returns it.
		const std::shared_ptr <GeneratorOption>& addOption(std::string name, std::string value);
		/// Adds an integer option and returns it.
		const std::shared_ptr <GeneratorOption>& addOption(std::string name, int value);
		/// Adds a floating point option and returns it.
		const std::shared_ptr <GeneratorOption>& addOption(std::string name, double value);
		/// Adds a float option and returns it.
		const std::shared_ptr <GeneratorOption>& addOption(std::string name, float value);
		/// True when an option named @p name exists.
		bool hasOption(std::string name);
		/// Returns the option named @p name. Throws Optipp_MissingOptionException if it does not exist.
		const std::shared_ptr <GeneratorOption>& getOption(std::string name);
		/// Sets the value of an existing option. Returns false if there is no option named @p name.
		bool setOption(std::string name, std::string value)
		{
			auto temp = opts_.find(name);
			if (temp == opts_.end())
				return false;

			temp->second->value(value);
			return true;
		}

	//private:
		/// Options, by name.
		std::map<std::string, std::shared_ptr<GeneratorOption>> opts_;
		/// Option names, in insertion order.
		std::vector<std::string> names_;
	};
}