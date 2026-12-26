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
	 * @brief Terms of the regression model an optimal design is built for.
	 */
	enum class ModelTerms
	{
		Linear,               ///< Intercept and main effects.
		LinearInteractions,   ///< Intercept, main effects and all two-factor interactions.
		Quadratic             ///< Intercept, main effects, two-factor interactions and pure quadratic terms.
	};

	/**
	 * @brief Description of the experiment a strategy has to design for.
	 * @details Every strategy is stateless: all the variation between one design and another lives here.
	 *          Fixed-structure designs (fractional factorial, CCF, Box-Behnken, Plackett-Burman, definitive
	 *          screening) need continuous factors. Optimal designs also accept discrete factors through levels.
	 */
	struct DesignSpec
	{
		std::vector<std::pair<double, double>> bounds;  ///< Lower and upper bound of each factor.
		Goal goal = Goal::Screening;                    ///< Used by recommend() only.
		std::size_t maxRuns = 0;                        ///< Run budget. 0 means no limit.
		std::size_t centrePoints = 0;                   ///< Centre runs appended to the design.
		bool extremeCornersAllowed = true;              ///< False excludes designs that set every factor to a bound at once.
		ModelTerms terms = ModelTerms::Linear;          ///< Model the optimal designs are built for.
		/// Coded levels of the candidate set used by optimal designs, one vector per factor.
		/// An empty vector means the factor is continuous and takes candidateLevels.
		std::vector<std::vector<double>> levels;
		/// Coded levels of every continuous factor in the candidate set of optimal designs.
		std::vector<double> candidateLevels{ -1.0, 0.0, 1.0 };

		/// Number of factors, that is the number of entries of bounds.
		std::size_t numFactors() const { return bounds.size(); }
	};

	/**
	 * @brief Design in coded units. Every entry lies in [-1, 1]: -1 is the lower bound, +1 the upper bound.
	 */
	struct DesignMatrix
	{
		std::vector<std::vector<double>> coded;  ///< One row per run, one column per factor.
		std::size_t resolution = 0;              ///< Resolution of a fractional design (0 when not applicable).
		/// Group of each run: the index of its block in a blocked design, or the index of its whole plot in a
		/// split-plot design (whole plots numbered from 0 in run order). Empty when the design has no grouping.
		std::vector<std::size_t> group;

		/// Number of runs, that is the number of rows of coded.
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
	 * @brief Plackett-Burman two-level screening design with N runs for up to N-1 factors.
	 * @details Built from the cyclic generator rows of the Plackett-Burman tables for N = 8, 12, 20 and 24.
	 *          Every column is balanced and the columns are mutually orthogonal, so main effects are estimated
	 *          free of one another, but each is partially aliased with two-factor interactions. Every run sets
	 *          all factors to a bound, so it is incompatible with extremeCornersAllowed = false.
	 */
	class PlackettBurman : public DesignStrategy
	{
	public:
		std::string name() const override { return "plackett-burman"; }
		std::string incompatibility(const DesignSpec& spec) const override;

		/// Smallest tabulated N with N-1 >= k, or 0 when no tabulated design has enough columns.
		static std::size_t runsFor(std::size_t k);

	protected:
		DesignMatrix build(const DesignSpec& spec) const override;
	};

	/**
	 * @brief Definitive screening design (Jones and Nachtsheim): 2k+1 runs, three levels per factor.
	 * @details Rows are C, -C and a centre run, where C is a conference matrix of order k. The construction uses the
	 *          Paley I conference matrix, which exists when k = q+1 for a prime q with q = 1 (mod 4). Other orders
	 *          (for example k = 8 or 10) need other constructions and are reported as incompatible.
	 *          No run sets every factor to a bound, so it is compatible with extremeCornersAllowed = false.
	 */
	class DefinitiveScreening : public DesignStrategy
	{
	public:
		std::string name() const override { return "definitive-screening"; }
		std::string incompatibility(const DesignSpec& spec) const override;

		/// True when the Paley I construction gives a conference matrix of order @p k.
		static bool supports(std::size_t k);

	protected:
		DesignMatrix build(const DesignSpec& spec) const override;
	};

	/**
	 * @brief Latin hypercube with a fixed number of runs, chosen to maximise the minimum distance between runs.
	 * @details Each column is a random permutation of the strata with a uniform jitter inside each stratum. Several
	 *          random starts are improved by swapping two entries of one column, which keeps the Latin property,
	 *          and a swap is kept when it does not decrease the minimum distance. Deterministic for a given seed.
	 */
	class MaximinLatinHypercube : public DesignStrategy
	{
	public:
		/// Space-filling criterion the local search optimises.
		enum class Criterion
		{
			MaxMin,  ///< Maximise the minimum distance between runs.
			PhiP     ///< Minimise the Morris-Mitchell phi_p criterion (see phiP()).
		};

		/**
		 * @param runs         Runs of the Latin hypercube, centre points excluded. Must be at least 2.
		 * @param seed         Seed of the random generator.
		 * @param restarts     Number of random starts, at least 1.
		 * @param criterion    Criterion of the local search. MaxMin is the default.
		 * @param phiExponent  Exponent p of phi_p, used only by Criterion::PhiP. Must be positive and finite.
		 *                     Large values (for example 50) approximate the max-min criterion.
		 * @throws std::invalid_argument if runs < 2, restarts == 0, or phiExponent is not positive and finite.
		 */
		MaximinLatinHypercube(std::size_t runs, std::uint32_t seed = 1, std::size_t restarts = 20,
		                      Criterion criterion = Criterion::MaxMin, double phiExponent = 50.0);

		std::string name() const override { return "maximin-latin-hypercube"; }
		std::string incompatibility(const DesignSpec& spec) const override;

		/// Minimum Euclidean distance between two runs of @p rows (coded units). Zero for fewer than two rows.
		static double minimumDistance(const std::vector<std::vector<double>>& rows);

		/**
		 * @brief Morris-Mitchell criterion phi_p = (sum over pairs of d_ij^(-p))^(1/p), lower is better.
		 * @details Computed as dmin^-1 * (sum (dmin / d_ij)^p)^(1/p) to avoid overflow for large p.
		 *          Returns +infinity when two runs coincide. Zero for fewer than two rows.
		 */
		static double phiP(const std::vector<std::vector<double>>& rows, double p);

	protected:
		DesignMatrix build(const DesignSpec& spec) const override;

	private:
		std::size_t runs_;
		std::uint32_t seed_;
		std::size_t restarts_;
		Criterion criterion_;
		double phiExponent_;
	};

	/**
	 * @brief Space-filling design from the first points of a Sobol low-discrepancy sequence.
	 * @details The points come from TK4CPP::Sampling::Sobol (Joe and Kuo direction numbers, up to 11 factors) and
	 *          are mapped from [0, 1) to the coded range [-1, 1). The first point of the sequence is the origin,
	 *          a corner of the box for every factor, so it is skipped. The design is deterministic: it has no seed.
	 * @note The sequence is not a Latin hypercube: a stratum of one factor may hold several runs and another none.
	 *       Use MaximinLatinHypercube when every factor must be stratified.
	 */
	class SobolSequence : public DesignStrategy
	{
	public:
		/**
		 * @param runs  Runs of the sequence, centre points excluded. Must be at least 1.
		 * @throws std::invalid_argument if runs == 0.
		 */
		explicit SobolSequence(std::size_t runs);

		std::string name() const override { return "sobol"; }
		std::string incompatibility(const DesignSpec& spec) const override;

	protected:
		DesignMatrix build(const DesignSpec& spec) const override;

	private:
		std::size_t runs_;
	};

	/**
	 * @brief Orthogonal arrays of Taguchi: L8 (2 levels, up to 7 factors), L9 (3 levels, up to 4 factors) and
	 *        L12 (2 levels, up to 11 factors).
	 * @details Each array is an orthogonal array of strength 2: for every pair of columns every level pair appears
	 *          equally often. The arrays are built from explicit constructions, not copied from a table:
	 *          L8 from the Walsh functions on 3 bits, L9 from the projective points of Z_3^2, L12 from the
	 *          Plackett-Burman N = 12 rows. Their row order and column labelling can differ from the printed
	 *          Taguchi catalogue; the orthogonality is verified by the tests.
	 *          Two-level arrays set every factor to a bound in each run, so they need extremeCornersAllowed = true.
	 *          Three-level factors take coded values -1, 0, +1 (lower bound, centre, upper bound).
	 */
	class TaguchiArray : public DesignStrategy
	{
	public:
		/// Table of the array.
		enum class Table
		{
			L8,
			L9,
			L12
		};

		/// Builds the standard orthogonal array selected by @p table.
		explicit TaguchiArray(Table table);

		std::string name() const override;
		std::string incompatibility(const DesignSpec& spec) const override;

		/// Runs of the array, centre points excluded.
		std::size_t runs() const;
		/// Columns available, that is the largest number of factors the array can hold.
		std::size_t columns() const;
		/// Levels per column: 2 or 3.
		std::size_t levels() const;

		/**
		 * @brief Column that carries the interaction of columns @p i and @p j (both 0-based), for L8.
		 * @details In L8 the product of two columns is the column whose 1-based index is the XOR of the two
		 *          1-based indices, so the interaction is aliased with that column. Only L8 has this rule.
		 * @throws std::logic_error for L9 and L12, where no such column table is given here.
		 * @throws std::out_of_range if i or j is not a column of the array, or i == j.
		 */
		std::size_t interactionColumn(std::size_t i, std::size_t j) const;

	protected:
		DesignMatrix build(const DesignSpec& spec) const override;

	private:
		Table table_;
	};

	/**
	 * @brief Blocked two-level full factorial: 2^k runs split into 2^b blocks by b block generators.
	 * @details Each block word is a product of base letters (A, B, ...), like the generators of FractionalFactorial,
	 *          for example {"ABC"}. The block of a run is the vector of signs of the block words, read as a binary
	 *          number. Every nonempty product of block words is confounded with the block, so it must have at
	 *          least three letters: a main effect or a two-factor interaction confounded with blocks would make
	 *          it impossible to estimate them. Dependent block words are rejected for the same reason.
	 *          Centre points, if any, are distributed over the blocks in turn, so block sizes can differ by one.
	 */
	class BlockedFactorial : public DesignStrategy
	{
	public:
		/**
		 * @param factors     Number k of factors, between 1 and 20.
		 * @param blockWords  Block generators, one per block bit. Possibly empty (a single block).
		 * @throws std::invalid_argument if a word is malformed (letters outside the factors, repeated letters, empty).
		 *         Confounding with main effects or two-factor interactions, and dependent words, are reported by
		 *         incompatibility(), since they depend on the factor count checked there.
		 */
		BlockedFactorial(std::size_t factors, std::vector<std::string> blockWords);

		std::string name() const override { return "blocked-factorial"; }
		std::string incompatibility(const DesignSpec& spec) const override;

		/// Number of blocks, 2^b.
		std::size_t blocks() const { return std::size_t(1) << masks_.size(); }

	protected:
		DesignMatrix build(const DesignSpec& spec) const override;

	private:
		std::size_t factors_;
		std::vector<std::uint64_t> masks_;  ///< Letters of each block word, bit j is letter 'A' + j.
		std::vector<std::string> words_;
	};

	/**
	 * @brief Split-plot full factorial with hard-to-change factors.
	 * @details The first @p hardFactors factors are set once per whole plot; the remaining @p easyFactors are reset
	 *          for every run inside a whole plot. The design is 2^h whole plots, each holding the full 2^e subplot
	 *          factorial, so it has 2^(h+e) runs. Whole plots and the runs inside each are shuffled with a seed,
	 *          and the output lists the runs in that order, contiguous per whole plot (group = whole plot).
	 *          Centre points are not supported: a centre run would belong to one whole plot only. The design only
	 *          describes the runs: analysing it needs a mixed model with whole-plot and subplot error terms, which
	 *          DesignAnalysis (plain OLS) does not provide.
	 */
	class SplitPlotFactorial : public DesignStrategy
	{
	public:
		/**
		 * @param hardFactors  Hard-to-change factors h, at least 1.
		 * @param easyFactors  Easy-to-change factors e, at least 1.
		 * @param seed         Seed of the run randomisation.
		 * @throws std::invalid_argument if h == 0, e == 0, or h + e > 20.
		 */
		SplitPlotFactorial(std::size_t hardFactors, std::size_t easyFactors, std::uint32_t seed = 1);

		std::string name() const override { return "split-plot-factorial"; }
		std::string incompatibility(const DesignSpec& spec) const override;

		/// Number of whole plots, 2^h.
		std::size_t wholePlots() const { return std::size_t(1) << hardFactors_; }

	protected:
		DesignMatrix build(const DesignSpec& spec) const override;

	private:
		std::size_t hardFactors_;
		std::size_t easyFactors_;
		std::uint32_t seed_;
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
	 *          The Plackett-Burman, definitive screening and optimal designs are not listed here: request them by
	 *          name with byName() or construct them directly.
	 *          An empty list means that no strategy fits.
	 */
	std::vector<Recommendation> recommend(const DesignSpec& spec);

	/**
	 * @brief Strategy with a fixed name: "central-composite-faced", "box-behnken", "plackett-burman",
	 *        "definitive-screening", "taguchi-l8", "taguchi-l9", "taguchi-l12", "d-optimal" or "i-optimal".
	 * @throws std::invalid_argument for any other name. Fractional and blocked designs need explicit generators,
	 *         maximin Latin hypercubes need a run count, and split-plot designs need the factor split (use the
	 *         constructors).
	 */
	std::shared_ptr<const DesignStrategy> byName(const std::string& name);
}
