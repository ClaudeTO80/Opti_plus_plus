#pragma once
#include "AnalysisGenerator.h"
#include "AnalysisOptions.h"
#include <vector>

namespace AnalysisGenerator
{
	class RobustDesignOptions : public GeneratorOptions
	{
	public:
		RobustDesignOptions() {
			addOption("numSamples", 10);
			addOption("stdDeviations", 1);
		}
	};

	class RobustDesignGenerator : public Generator
	{
	public:
		RobustDesignGenerator(	const std::vector<double>& input,
								const std::vector<double>& stdDev,
								int samples) :
								basicSample_(input),
								stdDev_(stdDev),
								numSamples_(samples){}

		virtual bool generate() override;
		virtual void setOptions() override
		{
				
		}

	private:
		std::vector<std::vector<double>> basicSamples_;
		std::vector<double> basicSample_;
		//std::vector<std::vector<double>> output_;
		std::vector<double> stdDev_;
		int numSamples_;
	};
}
