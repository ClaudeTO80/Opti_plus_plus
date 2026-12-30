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
	 *          Fixed-structure designs (fractional factorial, three-level fractional factorial, CCF, CentralComposite,
	 *          Box-Behnken, Plackett-Burman, definitive screening) need continuous factors. Optimal designs also accept
	 *          discrete factors through levels.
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
	 * @brief Central composite design with a chosen axial distance: rotatable or orthogonal (Khuri-Cornell).
	 * @details In the standard coding the cube is at +-1 and the axial points at +-alpha. This class uses the coding
	 *          in which the axial points sit at the bounds, +-1, and the cube at +-1/alpha, so that no run leaves the
	 *          bounds: the physical bounds are the axial limits of each factor. With alpha = 1 the design is the
	 *          face-centred CCF. Rows: the 2^k cube points, the 2k axial points, then the centre points.
	 *          The cube is a full 2^k factorial and includes the corners, which are not at the bounds for alpha > 1.
	 *          Use rotatableAlpha() or orthogonalAlpha() for the usual choices of alpha.
	 */
	class CentralComposite : public DesignStrategy
	{
	public:
		/**
		 * @param alpha Axial distance in the standard coding, at least 1.
		 * @throws std::invalid_argument if alpha is not finite or is below 1.
		 */
		explicit CentralComposite(double alpha);

		std::string name() const override { return "central-composite"; }
		std::string incompatibility(const DesignSpec& spec) const override;

		/// Axial distance of the design.
		double alpha() const { return alpha_; }

		/**
		 * @brief Axial distance of a rotatable design: alpha = F^(1/4), with F the number of cube runs.
		 * @details The variance of the prediction then depends only on the distance from the centre, not on the
		 *          direction. The formula is the standard one for a full factorial cube (Box and Hunter).
		 */
		static double rotatableAlpha(std::size_t cubeRuns);

		/**
		 * @brief Axial distance of an orthogonal design (Khuri and Cornell): the positive root of
		 *        (F + 2 alpha^2)^2 = F N, with F cube runs and N total runs.
		 * @details With one run per cube and axial point, the quadratic columns, centred, are orthogonal to each
		 *          other and to the first-order and interaction columns. The total N includes the centre runs.
		 * @throws std::invalid_argument if cubeRuns is zero or totalRuns is not larger than cubeRuns.
		 */
		static double orthogonalAlpha(std::size_t cubeRuns, std::size_t totalRuns);

	protected:
		DesignMatrix build(const DesignSpec& spec) const override;

	private:
		double alpha_;
	};

	/**
	 * @brief Three-level fractional factorial 3^(k-p) with coded levels -1, 0 and +1.
	 * @details The m base factors (A, B, ...) form the full 3^m factorial, the first factor varying fastest. Each
	 *          generator defines the next factor as a combination modulo 3 of base factors, written with signs, for
	 *          example "C=A+B" or "D=A-B": the level of D is (a - b) mod 3, where the levels 0, 1, 2 stand for the coded
	 *          -1, 0, +1. The array {"C=A+B", "D=A-B"} on two base factors is the Taguchi L9 (3^(4-2)).
	 *          Limits: the resolution is not computed (DesignMatrix::resolution stays 0), and the generators are not
	 *          checked for independence, so two generators that give equal columns are accepted.
	 */
	class ThreeLevelFractionalFactorial : public DesignStrategy
	{
	public:
		/**
		 * @param baseFactors Number m of base factors, between 1 and 10.
		 * @param generators  One string per extra factor, in order, e.g. {"C=A+B", "D=A-B"}. The target must be the
		 *                    next free letter, and the right-hand side a list of base letters, each with a sign
		 *                    (a leading sign means +), each letter used once.
		 * @throws std::invalid_argument if a generator is malformed or uses letters that are not base factors.
		 */
		ThreeLevelFractionalFactorial(std::size_t baseFactors, std::vector<std::string> generators);

		std::string name() const override { return "three-level-fractional-factorial"; }
		std::string incompatibility(const DesignSpec& spec) const override;

		/// Number of factors k = m + p this strategy designs for.
		std::size_t numFactors() const { return baseFactors_ + generators_.size(); }

	protected:
		DesignMatrix build(const DesignSpec& spec) const override;

	private:
		/// One letter of a generator: the base factor index and its sign, +1 or -1.
		struct Term
		{
			std::size_t factor;
			int sign;
		};

		/// Runs of the fraction without centre points, in coded units.
		std::vector<std::vector<double>> fraction() const;

		std::size_t baseFactors_;
		std::vector<std::string> generators_;
		std::vector<std::vector<Term>> terms_;  ///< Right-hand side of each generator.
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
	 *          and a swap is kept when it does not decrease the criterion (the minimum distance, or minus phi_p for
	 *          Criterion::PhiP). Deterministic for a given seed.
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
	 * @details An orthogonal array of strength 2 is a matrix with N rows (runs) and k columns (factors), with s
	 *          levels per column, in which every pair of columns shows each of the s*s level pairs the same number
	 *          of times. Because of that balance, the main effects of all the columns are estimated independently
	 *          of each other in a linear model. The arrays of this class are the standard ones of the Taguchi
	 *          catalogue, but they are generated by explicit constructions instead of being copied from a table:
	 *          - **L8** (2^{7-4}, resolution III): the entry of run r (0..7) in column c (1..7) is
	 *            (-1)^popcount(c & r), the Walsh functions on 3 bits.
	 *          - **L9** (3^4, nine runs, three levels): the runs are the pairs (a, b) of Z_3^2, and the four columns are
	 *            the projective points (u, v) = (1,0), (0,1), (1,1), (1,2), with entry (u*a + v*b) mod 3.
	 *          - **L12** (Plackett-Burman N = 12): eleven cyclic shifts of the 11-entry generator row of the
	 *            Plackett-Burman table, plus a final run with every factor at -1.
	 *
	 *          The row order and the column labelling can differ from the printed catalogue, and the catalogue
	 *          itself may label the columns in a different way. What the class guarantees, and the tests verify,
	 *          is orthogonality and balance. The L8 table, as generated for seven factors (+ is +1, - is -1):
	 *          @code
	 *          run  1 2 3 4 5 6 7
	 *           1   + + + + + + +
	 *           2   - + - + - + -
	 *           3   + - - + + - -
	 *           4   - - + + - - +
	 *           5   + + + - - - -
	 *           6   - + - - + - +
	 *           7   + - - - - + +
	 *           8   - - + - + + -
	 *          @endcode
	 *
	 *          Level coding follows the rest of the library. Two-level columns take -1 and +1, that is the lower and
	 *          the upper bound. Three-level columns take -1, 0 and +1, that is the lower bound, the centre and the
	 *          upper bound. Every run of a two-level array sets all of its factors to a bound, so these arrays need
	 *          extremeCornersAllowed = true. L8 and L12 have resolution III (DesignMatrix::resolution = 3): a main
	 *          effect is aliased with two-factor interactions, so they suit screening with interactions assumed
	 *          negligible. L9 is not a two-level design, so DesignMatrix::resolution stays at 0.
	 *
	 *          Interactions of L8: the product of two +-1 columns is the third column of the pair's XOR, so for
	 *          example columns 1 and 2 carry their interaction in column 3. interactionColumn() returns this
	 *          mapping. L9 and L12 have no such table here.
	 *
	 *          Using an array with fewer factors than its columns is allowed: the first k columns are used.
	 *          Centre points are appended after the array runs, as in the other strategies.
	 *
	 * @note The arrays are fixed-size: L8 has 8 runs, L9 has 9 and L12 has 12. A 16-run or 18-run array, which
	 *       are also standard, is not implemented.
	 * @see BlockedFactorial, FractionalFactorial, PlackettBurman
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
		Table table_;  ///< Array selected at construction; every query and build() dispatches on it.
	};

	/**
	 * @brief Blocked two-level full factorial: 2^k runs split into 2^b blocks by b block generators.
	 * @details Blocking puts the runs into groups (blocks) that are run under the same conditions, for example the
	 *          same day or the same batch of material, so that a nuisance source of variation does not bias the
	 *          comparison of the factors. Each block word is a product of base letters (A, B, ...), written like
	 *          the generators of FractionalFactorial, for example {"ABC"}.
	 *
	 *          **Block index.** Block word i contributes bit i of the block index: the bit is 1 when the product of
	 *          the coded values (-1 or +1) of its letters is -1. With the single word ABC, the blocks are
	 *          - block 0: the runs with ABC = +1;
	 *          - block 1: the runs with ABC = -1.
	 *
	 *          **Confounding.** The block effect is confounded with every nonempty product of block words, and
	 *          such a product cannot be estimated separately from the blocks. If a product had one letter (a main
	 *          effect) or two letters (a two-factor interaction), that effect would be lost, so every product must
	 *          have at least three letters. Products of three or more letters are acceptable: the higher-order
	 *          interactions they name are usually assumed negligible. Words that are dependent (a nonempty product
	 *          of them equals the identity) would confound the block index with itself, so they are rejected too.
	 *
	 *          Example, 2^3 in two blocks of four with the word ABC. The orthogonal contrasts are A, B, C, AB, AC and
	 *          BC; ABC is the confounded one:
	 *          @code
	 *          BlockedFactorial bf(3, { "ABC" });
	 *          // run   A   B   C   block
	 *          //  0    -   -   -     1
	 *          //  1    +   -   -     0
	 *          //  2    -   +   -     0
	 *          //  3    +   +   -     1
	 *          //  4    -   -   +     0
	 *          //  5    +   -   +     1
	 *          //  6    -   +   +     1
	 *          //  7    +   +   +     0
	 *          @endcode
	 *
	 *          Rules checked by incompatibility(), in this order: the factors must be continuous; the specification
	 *          must have the same number of factors as the constructor; extremeCornersAllowed must be true, because
	 *          every run of a full factorial sets all factors to a bound; no nonempty product of block words may
	 *          have fewer than three letters, and none may be the identity; and the run budget must hold.
	 *
	 *          Centre points, if any, are appended after the factorial runs and dealt over the blocks in turn, so the
	 *          block sizes can differ by one.
	 * @see TaguchiArray, SplitPlotFactorial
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
		std::size_t factors_;                ///< Number of factors k the design is built for.
		std::vector<std::uint64_t> masks_;   ///< Letters of each block word; bit j is letter 'A' + j.
	};

	/**
	 * @brief Split-plot full factorial with hard-to-change factors.
	 * @details In many experiments some factors are expensive or slow to change (an oven temperature, a machine
	 *          setup). Randomising every run would mean changing those factors again and again. A split-plot design
	 *          avoids this with a restricted randomisation in two stages:
	 *          1. the hard-to-change factors are set once per **whole plot**; the whole plots are visited in a random order;
	 *          2. inside each whole plot, the easy-to-change factors are reset for every run (the **subplots**), in a
	 *             random order.
	 *
	 *          The first @p hardFactors columns of the design are the hard factors and the remaining @p easyFactors
	 *          columns are the easy ones. The design has 2^h whole plots, each holding the full 2^e subplot
	 *          factorial, so it has 2^(h+e) runs. The output lists the runs grouped by whole plot, and
	 *          DesignMatrix::group holds the whole-plot index of each run, numbered from 0 in visiting order.
	 *
	 *          Example, h = 1 and e = 2, seed 1 (factors A hard; B and C easy). Coded values, + is +1:
	 *          @code
	 *          // run   A   B   C   whole plot
	 *          //  0    +   +   +       0
	 *          //  1    +   +   -       0
	 *          //  2    +   -   +       0
	 *          //  3    +   -   -       0
	 *          //  4    -   +   +       1
	 *          //  5    -   +   -       1
	 *          //  6    -   -   -       1
	 *          //  7    -   -   +       1
	 *          @endcode
	 *          Inside each whole plot, the order of the subplots is random, so the easy factors do not follow the
	 *          standard order of the factorial.
	 *
	 *          **Randomisation.** The seed drives a std::mt19937 generator used by std::shuffle. The same seed gives
	 *          the same order with the same standard library, but the C++ standard does not fix how std::shuffle
	 *          uses the generator, so the order may differ between library implementations.
	 *
	 *          **Limits.**
	 *          - Centre points are not supported: a centre run would belong to a single whole plot, and the
	 *            subplot factorial would no longer be complete in each whole plot.
	 *          - The design only lists the runs. Analysing it needs a mixed model with a whole-plot error term and
	 *            a subplot error term. DesignAnalysis fits plain OLS and does not provide that model.
	 *          - With 2^h whole plots, the effects of the hard factors rest on only 2^h whole-plot means, so this
	 *            design has few whole-plot degrees of freedom when h is small.
	 * @see BlockedFactorial, DesignMatrix::group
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
		std::size_t hardFactors_;  ///< h: factors set once per whole plot. They are the first h columns of the design.
		std::size_t easyFactors_;  ///< e: factors reset in every run. They follow the hard ones in the columns.
		std::uint32_t seed_;       ///< Seed of the run randomisation (whole-plot and subplot order).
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
	 *          name with byName(). The three-level fractional factorial and CentralComposite designs are not listed
	 *          either, and byName() does not know them: construct them directly.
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
