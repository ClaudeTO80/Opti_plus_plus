#pragma once
#include <exception>

class Optipp_MissingOptionException : public std::exception
{
public:
	Optipp_MissingOptionException(std::string msg)
	{
		msg_ = "Optipp_MissingOptionException: " + msg;
	}

	const char * what() const throw () 
	{
		return msg_.c_str();
	}

private:
	std::string msg_;
};