#pragma once
#include <exception>

/// @brief Exception thrown when a required option is missing.
class Optipp_MissingOptionException : public std::exception
{
public:
	/// Creates the exception with the message @p msg.
	Optipp_MissingOptionException(std::string msg)
	{
		msg_ = "Optipp_MissingOptionException: " + msg;
	}

	/// Returns the message of the exception.
	const char * what() const throw () 
	{
		return msg_.c_str();
	}

private:
	std::string msg_;
};