#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace AnalysisGenerator
{
	/**
	 * @brief Goal the design is meant to serve. Used by recommend() to rank the strategies.
	 */
	enum class Goal
	{
		Screening,  ///< Find the factors with the largest main effects, with few runs.
		Linear,     ///< Estimate main effects and first-order interactions.
		Quadratic   ///< Fit a response surface with curvature (second-order model).
	};

	/**
	 * @brief Description of the experiment a strategy has to design for.
	 * @details Only continuous factors are supported in this phase. Every strategy is stateless: all the
	 *          variation between one design and another lives here.
	 */
	struct DesignSpec
	{
		std::vector<std::pair<double, double>> bounds;  ///< Lower and upper bound of each factor.
		Goal goal = Goal::Screening;                    ///< Used by recommend() only.
		std::size_t maxRuns = 0;                        ///< Run budget. 0 means no limit.
		std::size_t centrePoints = 0;                   ///< Centre runs appended to the design.
		bool extremeCornersAllowed = true;              ///< False excludes designs that set every factor to a bound at once.

		std::size_t numFactors() const { return bounds.size(); }
	};

	/**
	 * @brief Design in coded units. Every entry lies in [-1, 1]: -1 is the lower bound, +1 the upper bound.
	 */
	struct DesignMatrix
	{
		std::vector<std::vector<double>> coded;  ///< One row per run, one column per factor.
		std::size_t resolution = 0;              ///< Resolution of a fractional design (0 when not applicable).

		std::size_t runs() const { return coded.size(); }
	};

	/**
	 * @brief Interface of a design strategy.
	 * @details generate() checks the specification first, so a strategy never returns a design for a
	 *          specification it cannot satisfy. Subclasses implement build() only.
	 */
	class DesignStrategy
	{
	public:
		virtual ~DesignStrategy() = default;

		/// Short identifier, also the key of byName().
		virtual std::string name() const = 0;

		/**
		 * @brief Why the strategy cannot design for @p spec.
		 * @return Empty string when the strategy is applicable; otherwise a message naming the violated rule.
		 */
		virtual std::string incompatibility(const DesignSpec& spec) const = 0;

		/**
		 * @brief Coded design for @p spec.
		 * @throws std::invalid_argument with the message of incompatibility() if @p spec is not applicable.
		 */
		DesignMatrix generate(const DesignSpec& spec) const;

	protected:
		/// Builds the design. Called only when incompatibility() returned an empty string.
		virtual DesignMatrix build(const DesignSpec& spec) const = 0;
	};

	/**
	 * @brief Two-level fractional factorial 2^{k-p}, with p generators.
	 * @details Base factors are the first m = k - p letters (A, B, ...). Each generator defines the next factor
	 *          as the product of a set of base letters, e.g. "D=ABC". With no generators it is the full
	 *          two-level factorial 2^k. The resolution is the length of the shortest defining word.
	 */
	class FractionalFactorial : public DesignStrategy
	{
	public:
		/**
		 * @param baseFactors Number m of base factors.
		 * @param generators  One string per extra factor, in order, e.g. {"D=AB", "E=AC"}. The target letter must be
		 *                    the next free letter, and the right-hand side may use only base letters.
		 * @throws std::invalid_argument if a generator is malformed or inconsistent with baseFactors.
		 */
		FractionalFactorial(std::size_t baseFactors, std::vector<std::string> generators);

		std::string name() const override;
		std::string incompatibility(const DesignSpec& spec) const override;

		/// Number of factors k = m + p this strategy designs for.
		std::size_t numFactors() const { return baseFactors_ + masks_.size(); }
		/// Resolution of the design (0 for a full factorial, which has no defining word).
		std::size_t resolution() const;

	protected:
		DesignMatrix build(const DesignSpec& spec) const override;

	private:
		std::size_t baseFactors_;
		std::vector<std::uint64_t> masks_;  ///< Full defining word of each generator (bits over k factors).
		std::vector<std::string> generators_;
	};

	/**
	 * @brief Face-centred central composite design (CCF): 2^k cube, 2k face-centre star points, centre runs.
	 * @details Star points sit at +-1 in coded units, so no run leaves the bounds. The cube includes the corners.
	 */
	class CentralCompositeFaced : public DesignStrategy
	{
	public:
		std::string name() const override { return "central-composite-faced"; }
		std::string incompatibility(const DesignSpec& spec) const override;

	protected:
		DesignMatrix build(const DesignSpec& spec) const override;
	};

	/**
	 * @brief Box-Behnken design: for every pair of factors, a 2^2 factorial with the other factors at the centre.
	 * @details It has no run with every factor at a bound, so it fits problems where the corners are costly or
	 *          infeasible. Needs at least three factors.
	 */
	class BoxBehnken : public DesignStrategy
	{
	public:
		std::string name() const override { return "box-behnken"; }
		std::string incompatibility(const DesignSpec& spec) const override;

	protected:
		DesignMatrix build(const DesignSpec& spec) const override;
	};

	/**
	 * @brief Maps a coded design onto the physical bounds: x = centre + halfRange * coded.
	 * @throws std::invalid_argument if the number of factors differs from the bounds, or a coded value lies
	 *         outside [-1, 1] (that point would leave the admissible box).
	 */
	std::vector<std::vector<double>> toPhysical(const DesignMatrix& design,
	                                            const std::vector<std::pair<double, double>>& bounds);

	/**
	 * @brief One candidate returned by recommend().
	 */
	struct Recommendation
	{
		std::shared_ptr<const DesignStrategy> strategy;  ///< Ready to use with Explorer or generate().
		std::size_t runs = 0;                             ///< Runs of the design, centre points included.
		std::string reason;                               ///< Why this candidate fits the specification.
	};

	/**
	 * @brief Lists the applicable strategies for @p spec, best first, within the run budget.
	 * @details Screening and Linear goals get a fractional factorial: the largest 2^m that fits the budget, with
	 *          generators chosen to maximise the resolution, by exhaustive search over the base words when the
	 *          number of combinations is at most 2e6, and greedily otherwise.
	 *          Quadratic goals get CCF and Box-Behnken; when extremeCornersAllowed is false only Box-Behnken is listed.
	 *          An empty list means that no strategy fits.
	 */
	std::vector<Recommendation> recommend(const DesignSpec& spec);

	/**
	 * @brief Strategy with a fixed name: "central-composite-faced" or "box-behnken".
	 * @throws std::invalid_argument for any other name. Fractional designs need explicit generators.
	 */
	std::shared_ptr<const DesignStrategy> byName(const std::string& name);
}
