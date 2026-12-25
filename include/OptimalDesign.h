#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "DesignStrategy.h"

namespace AnalysisGenerator
{
	/**
	 * @brief Optimality criterion of an optimal design.
	 */
	enum class OptimalityCriterion
	{
		D,  ///< Maximise det(X'X): minimises the volume of the confidence ellipsoid of the coefficients.
		I   ///< Minimise the average prediction variance over the candidate set.
	};

	/**
	 * @brief Log of det(X'X) of the model matrix of @p coded for @p terms; -infinity when it is singular.
	 */
	double logDeterminant(const std::vector<std::vector<double>>& coded, ModelTerms terms);

	/**
	 * @brief Average prediction variance (in units of sigma^2) of the design @p coded over @p candidates:
	 *        trace((X'X)^-1 M), with M the mean of f(x) f(x)' over the candidates. +infinity when X'X is singular.
	 */
	double averagePredictionVariance(const std::vector<std::vector<double>>& coded,
	                                 const std::vector<std::vector<double>>& candidates,
	                                 ModelTerms terms);

	/**
	 * @brief D- or I-optimal design by coordinate exchange, for a regression model and a candidate set.
	 * @details The number of runs is spec.maxRuns - spec.centrePoints; the centre runs are appended as in the other
	 *          strategies. The candidate set is the product of the factor levels (DesignSpec::levels, or
	 *          DesignSpec::candidateLevels for continuous factors). With extremeCornersAllowed = false, candidates
	 *          that set every factor to a bound are dropped. The search starts from random designs drawn with
	 *          the seed and, from each, replaces one run at a time by the best candidate until no run changes.
	 *          It is a local search: the design it returns is the best over the restarts, not a proof of optimality.
	 */
	class OptimalDesign : public DesignStrategy
	{
	public:
		/**
		 * @param criterion Criterion to optimise.
		 * @param seed      Seed of the random starts.
		 * @param restarts  Number of random starts, at least 1.
		 * @throws std::invalid_argument if restarts == 0.
		 */
		explicit OptimalDesign(OptimalityCriterion criterion, std::uint32_t seed = 1, std::size_t restarts = 10);

		std::string name() const override;
		std::string incompatibility(const DesignSpec& spec) const override;

		/// Criterion this strategy optimises.
		OptimalityCriterion criterion() const { return criterion_; }

		/// Candidate set of @p spec in coded units: the product of the factor levels, first factor varying fastest.
		static std::vector<std::vector<double>> candidateSet(const DesignSpec& spec);

		/// Largest candidate set this strategy accepts. Larger sets are reported as incompatible.
		static constexpr std::size_t maxCandidates = 200000;

	protected:
		DesignMatrix build(const DesignSpec& spec) const override;

	private:
		OptimalityCriterion criterion_;
		std::uint32_t seed_;
		std::size_t restarts_;
	};
}
