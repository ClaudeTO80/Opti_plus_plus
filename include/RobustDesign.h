#pragma once
#include "AnalysisGenerator.h"
#include "AnalysisOptions.h"
#include <vector>

namespace AnalysisGenerator
{
	/// @brief Options of the robust design generator.
	class RobustDesignOptions : public GeneratorOptions
	{
	public:
		RobustDesignOptions() {
			addOption("numSamples", 10);
			addOption("stdDeviations", 1);
		}
	};

	/// @brief Robust design generator: builds perturbed samples around a nominal point.
	class RobustDesignGenerator : public Generator
	{
	public:
		/// Creates a generator around the nominal point @p input, with standard deviations @p stdDev
		/// and @p samples perturbations.
		RobustDesignGenerator(	const std::vector<double>& input,
								const std::vector<double>& stdDev,
								int samples) :
								basicSample_(input),
								stdDev_(stdDev),
								numSamples_(samples){}

		/// Generates the perturbed samples. Returns false on failure.
		virtual bool generate() override;
		/// Sets the default options. This generator has none to set.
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
