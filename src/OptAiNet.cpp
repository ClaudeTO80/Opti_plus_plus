/** @file OptAiNet.cpp  @brief opt-aiNet: OptAiNet::execute with clonal local search, suppression and newcomers. */
#include "OptAiNet.h"
#include "ArchiveSupport.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <random>

namespace AnalysisGenerator
{
	namespace
	{
		using Bounds = std::vector<std::pair<double, double>>;
		using Point = Detail::EvaluatedPoint;
		/// Initial bound of the min and max search in normalisedFitness().
		const double kInf = std::numeric_limits<double>::infinity();

		/// A network cell: its position in the normalised box and its evaluated physical point.
		struct Cell
		{
			std::vector<double> u;  ///< Position in [0,1]^n.
			Point p;                ///< Physical point, objectives and violation.

			/// True when the point has zero constraint violation.
			bool feasible() const { return p.violation == 0.0; }
			/// The single objective in minimisation sense.
			double cost() const { return p.fMin[0]; }
		};

		/// True when @p a is preferred to @p b: feasible first, then lower violation, then lower cost.
		bool preferred(const Cell& a, const Cell& b)
		{
			if (a.feasible() != b.feasible())
				return a.feasible();
			if (!a.feasible())
				return a.p.violation < b.p.violation;
			return a.cost() < b.cost();
		}

		/// Maps a point of the normalised box [0,1]^n to physical units using @p bounds.
		std::vector<double> toPhysical(const std::vector<double>& u, const Bounds& bounds)
		{
			std::vector<double> x(u.size());
			for (std::size_t j = 0; j < u.size(); ++j)
				x[j] = bounds[j].first + u[j] * (bounds[j].second - bounds[j].first);
			return x;
		}

		/// Euclidean distance between two points of the same dimension.
		double euclidean(const std::vector<double>& a, const std::vector<double>& b)
		{
			double s = 0.0;
			for (std::size_t j = 0; j < a.size(); ++j)
				s += (a[j] - b[j]) * (a[j] - b[j]);
			return std::sqrt(s);
		}
	}

	Result OptAiNet::execute(const Problem& problem)
	{
		const OptAiNetParameters& p = options;
		const Bounds& bounds = problem.bounds();
		const std::size_t n = problem.numVariables();
		const bool budgeted = p.maxEvaluations != 0;

		std::mt19937_64 rng(seed());
		std::normal_distribution<double> normal(0.0, 1.0);
		std::uniform_real_distribution<double> unit(0.0, 1.0);
		std::size_t evaluations = 0;

		auto remaining = [&]() -> std::size_t
		{
			if (!budgeted)
				return std::numeric_limits<std::size_t>::max();
			return evaluations >= p.maxEvaluations ? 0 : p.maxEvaluations - evaluations;
		};

		// Number of points that the budget still allows, capped at count.
		auto take = [&](std::size_t count) { return std::min(count, remaining()); };

		auto randomCells = [&](std::size_t count)
		{
			std::vector<std::vector<double>> us(count, std::vector<double>(n));
			for (auto& u : us)
				for (double& v : u)
					v = unit(rng);
			return us;
		};

		auto evaluateCells = [&](const std::vector<std::vector<double>>& us)
		{
			std::vector<std::vector<double>> xs;
			xs.reserve(us.size());
			for (const auto& u : us)
				xs.push_back(toPhysical(u, bounds));
			const auto evals = evaluateBatch(problem, xs);
			std::vector<Cell> out;
			out.reserve(us.size());
			for (std::size_t i = 0; i < us.size(); ++i)
				out.push_back(Cell{us[i], Detail::makeEvaluatedPoint(problem, xs[i], evals[i])});
			evaluations += us.size();
			return out;
		};

		// Affinity suppression: cells are visited from the most preferred; a feasible cell closer than sigma_s
		// to a cell already kept is removed. Infeasible cells are never kept.
		auto suppress = [&](const std::vector<Cell>& cells)
		{
			std::vector<std::size_t> order;
			for (std::size_t i = 0; i < cells.size(); ++i)
				if (cells[i].feasible())
					order.push_back(i);
			std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b)
			{
				return preferred(cells[a], cells[b]);
			});

			std::vector<Cell> kept;
			for (std::size_t idx : order)
			{
				bool close = false;
				for (const Cell& k : kept)
					if (euclidean(cells[idx].u, k.u) < p.suppressionThreshold)
					{
						close = true;
						break;
					}
				if (!close)
					kept.push_back(cells[idx]);
			}
			return kept;
		};

		// Normalised fitness f* in [0,1] (1 is the best feasible cell). Infeasible cells get 0.
		// When all feasible cells have the same cost, each of them gets 1.
		auto normalisedFitness = [](const std::vector<Cell>& cells)
		{
			std::vector<double> fstar(cells.size(), 0.0);
			double lo = kInf;
			double hi = -kInf;
			for (const Cell& c : cells)
				if (c.feasible())
				{
					lo = std::min(lo, -c.cost());
					hi = std::max(hi, -c.cost());
				}
			for (std::size_t i = 0; i < cells.size(); ++i)
				if (cells[i].feasible())
					fstar[i] = (hi > lo) ? (-cells[i].cost() - lo) / (hi - lo) : 1.0;
			return fstar;
		};

		// One local-search iteration: affinity-proportional clones, then elitist selection per cell.
		// Clones that leave [0,1]^n are discarded before evaluation and are not counted.
		// Returns the number of clones evaluated.
		auto clonalStep = [&](std::vector<Cell>& pop)
		{
			const std::vector<double> fstar = normalisedFitness(pop);
			std::vector<std::vector<double>> cloneU;
			std::vector<std::size_t> parent;
			for (std::size_t i = 0; i < pop.size(); ++i)
			{
				const double alpha = std::exp(-fstar[i]) / p.beta;
				for (std::size_t k = 0; k < p.clones; ++k)
				{
					std::vector<double> u = pop[i].u;
					bool inside = true;
					for (double& v : u)
					{
						v += alpha * normal(rng);
						if (v < 0.0 || v > 1.0)
							inside = false;
					}
					// A mutated clone is accepted only if it stays in the domain.
					if (!inside)
						continue;
					cloneU.push_back(std::move(u));
					parent.push_back(i);
				}
			}

			const std::size_t allowed = take(cloneU.size());
			cloneU.resize(allowed);
			parent.resize(allowed);
			if (allowed == 0)
				return std::size_t{0};

			const std::vector<Cell> clones = evaluateCells(cloneU);
			for (std::size_t c = 0; c < clones.size(); ++c)
				if (preferred(clones[c], pop[parent[c]]))
					pop[parent[c]] = clones[c];
			return clones.size();
		};

		// Step 1: random initial population.
		std::vector<Cell> pop = evaluateCells(randomCells(take(p.initialCells)));

		std::size_t generations = 0;
		std::size_t previousMemory = std::numeric_limits<std::size_t>::max();
		bool stop = false;

		while (!stop)
		{
			// Local search until the average fitness of the feasible cells is stable. The stability test is not
			// applied while no cell is feasible. The loop also ends when an iteration evaluates no clone.
			double previousAverage = 0.0;
			bool haveAverage = false;
			while (true)
			{
				if ((p.maxGenerations != 0 && generations >= p.maxGenerations) || remaining() == 0)
				{
					stop = true;
					break;
				}
				++generations;
				const std::size_t evaluated = clonalStep(pop);
				if (evaluated == 0)
					break;

				double sum = 0.0;
				std::size_t count = 0;
				for (const Cell& c : pop)
					if (c.feasible())
					{
						sum += -c.cost();
						++count;
					}
				if (count == 0)
				{
					haveAverage = false;
					continue;
				}
				const double average = sum / (double)count;
				const bool stable = haveAverage && std::fabs(average - previousAverage) <= p.stabilityTolerance;
				previousAverage = average;
				haveAverage = true;
				if (stable)
					break;
			}

			if (stop)
				break;

			// Network interaction: suppression, then convergence test on the memory size. The run stops when the
			// memory size equals that of the previous suppression.
			const std::vector<Cell> memory = suppress(pop);
			if (memory.size() == previousMemory)
				break;
			previousMemory = memory.size();

			// Diversity: memory plus newcomers, proportional to the memory size. With an empty memory,
			// initialCells newcomers are drawn instead.
			const std::size_t newcomers = memory.empty()
				? p.initialCells
				: static_cast<std::size_t>(std::ceil(p.newcomerFraction * (double)memory.size()));
			pop = memory;
			std::vector<Cell> fresh = evaluateCells(randomCells(take(newcomers)));
			pop.insert(pop.end(), fresh.begin(), fresh.end());
		}

		const std::vector<Cell> memory = suppress(pop);
		Result result;
		for (std::size_t i = 0; i < memory.size(); ++i)
		{
			result.x.push_back(memory[i].p.x);
			result.f.push_back(memory[i].p.f);
			result.violation.push_back(0.0);
			result.pareto.push_back(i);
		}
		return result;
	}
}
