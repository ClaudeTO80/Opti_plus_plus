/** @file Vais.cpp  @brief VAIS: Vais::execute, the SiSA-based clonal selection loop, and its helpers. */
#include "Vais.h"
#include "ArchiveSupport.h"
#include "Pareto.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>

namespace AnalysisGenerator
{
	namespace
	{
		using Bounds = std::vector<std::pair<double, double>>;
		using Point = Detail::EvaluatedPoint;
		const double kInf = std::numeric_limits<double>::infinity();

		/// Uniform random sample of @p count points inside @p bounds; used for the initial population and newcomers.
		std::vector<std::vector<double>> uniformSample(std::size_t count, const Bounds& bounds, std::mt19937_64& rng)
		{
			std::vector<std::vector<double>> xs(count, std::vector<double>(bounds.size(), 0.0));
			std::uniform_real_distribution<double> unit(0.0, 1.0);
			for (auto& x : xs)
				for (std::size_t j = 0; j < bounds.size(); ++j)
					x[j] = bounds[j].first + unit(rng) * (bounds[j].second - bounds[j].first);
			return xs;
		}

		/**
		 * @brief Affinity suppression of the memory (paper step 7).
		 * @details Cells are visited from the lowest fitness; each one suppresses the later cells closer than
		 *          sqrt(m) / N_memory in normalised objective space. Survivors keep their original order.
		 */
		std::vector<Point> suppressClose(const std::vector<Point>& memory, std::size_t memoryCapacity, std::size_t m)
		{
			const std::size_t n = memory.size();
			if (n < 2)
				return memory;

			std::vector<std::vector<double>> rows;
			rows.reserve(n);
			for (const auto& p : memory)
				rows.push_back(p.fMin);
			const auto coords = Detail::minMaxNormalised(rows);
			const double threshold = std::sqrt(static_cast<double>(m)) / static_cast<double>(memoryCapacity);

			std::vector<std::size_t> order(n);
			std::iota(order.begin(), order.end(), 0);
			std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b)
			{
				return memory[a].fitness < memory[b].fitness;
			});

			std::vector<bool> suppressed(n, false);
			for (std::size_t ia = 0; ia < n; ++ia)
			{
				const std::size_t a = order[ia];
				if (suppressed[a])
					continue;
				for (std::size_t ib = ia + 1; ib < n; ++ib)
				{
					const std::size_t b = order[ib];
					if (suppressed[b])
						continue;
					double s = 0.0;
					for (std::size_t k = 0; k < coords[a].size(); ++k)
					{
						const double d = coords[a][k] - coords[b][k];
						s += d * d;
					}
					if (std::sqrt(s) < threshold)
						suppressed[b] = true;
				}
			}

			std::vector<Point> kept;
			kept.reserve(n);
			for (std::size_t i = 0; i < n; ++i)
				if (!suppressed[i])
					kept.push_back(memory[i]);
			return kept;
		}
	}

	Result Vais::execute(const Problem& problem)
	{
		// Parameters were validated by Algorithm::run().
		const VaisParameters& p = options;
		const Bounds& bounds = problem.bounds();
		const std::size_t n = problem.numVariables();
		const std::size_t m = problem.numObjectives();
		const bool budgeted = p.maxEvaluations != 0;

		std::mt19937_64 rng(seed());
		std::size_t evaluations = 0;

		auto remaining = [&]() -> std::size_t
		{
			if (!budgeted)
				return std::numeric_limits<std::size_t>::max();
			return evaluations >= p.maxEvaluations ? 0 : p.maxEvaluations - evaluations;
		};

		auto evaluateAll = [&](const std::vector<std::vector<double>>& xs)
		{
			const auto evals = evaluateBatch(problem, xs);
			std::vector<Point> out;
			out.reserve(xs.size());
			for (std::size_t i = 0; i < xs.size(); ++i)
				out.push_back(Detail::makeEvaluatedPoint(problem, xs[i], evals[i]));
			evaluations += xs.size();
			return out;
		};

		// Step 1: random population, empty memory.
		std::vector<Point> population = evaluateAll(uniformSample(std::min(p.populationSize, remaining()), bounds, rng));
		std::vector<Point> memory;

		for (std::size_t outer = 0;
		     !population.empty() && remaining() > 0 && (p.outerIterations == 0 || outer < p.outerIterations);
		     ++outer)
		{
			// Steps 2-5: inner loop of cloning, evaluation, fitness and clonal selection.
			for (std::size_t inner = 0; inner < p.innerIterations && remaining() > 0 && !population.empty(); ++inner)
			{
				const std::size_t cells = population.size();

				// Mutation amplitude of each cell from its normalised SiSA fitness. The SiSA is computed over the
			// current cells only, before this round's clones are added.
				std::vector<std::vector<double>> cellF;
				cellF.reserve(cells);
				for (const auto& c : population)
					cellF.push_back(c.fMin);
				const auto cellFitness = VaisOperators::sisaFitness(cellF).fitness;
				const double fLo = *std::min_element(cellFitness.begin(), cellFitness.end());
				const double fHi = *std::max_element(cellFitness.begin(), cellFitness.end());

				// Step 2: clones, mutated in normalised space; cut to the remaining budget.
				struct Clone
				{
					std::size_t cell;
					std::vector<double> direction;
					double alpha;
				};
				std::vector<Clone> plan;
				std::vector<std::vector<double>> xs;
				const std::size_t capacity = remaining();
				for (std::size_t i = 0; i < cells && xs.size() < capacity; ++i)
				{
					const double alpha = VaisOperators::mutationAmplitude(
						p.beta, VaisOperators::normalisedFitness(cellFitness[i], fLo, fHi));
					for (std::size_t c = 0; c < p.clones && xs.size() < capacity; ++c)
					{
						auto direction = VaisOperators::gaussianStep(n, rng);
						xs.push_back(VaisOperators::displace(population[i].x, bounds, direction, alpha));
						plan.push_back({ i, std::move(direction), alpha });
					}
				}
				if (xs.empty())
					break;

				// Clones outside the variable bounds are infeasible and are not evaluated: the bounds are
				// cheap constraints, checked before the objective function (paper, constraint handling).
				std::vector<std::vector<double>> inside;
				std::vector<std::size_t> insideIdx;
				for (std::size_t k = 0; k < xs.size(); ++k)
					if (problem.withinBounds(xs[k]))
					{
						inside.push_back(xs[k]);
						insideIdx.push_back(k);
					}
				std::vector<Point> clones(xs.size());
				for (std::size_t k = 0; k < xs.size(); ++k)
				{
					clones[k].x = xs[k];
					clones[k].violation = kInf;
				}
				std::vector<Point> evaluatedInside = evaluateAll(inside);
				for (std::size_t j = 0; j < insideIdx.size(); ++j)
					clones[insideIdx[j]] = std::move(evaluatedInside[j]);

				// Infeasible clones: bisection of the amplitude in [0, alpha], amplitude 0 being the parent. The feasible
				// trial with the largest amplitude is kept. The parent is not required to be feasible.
				std::vector<bool> valid(clones.size(), true);
				for (std::size_t k = 0; k < clones.size(); ++k)
				{
					if (clones[k].violation == 0.0)
						continue;
					valid[k] = false;
					const Point& parent = population[plan[k].cell];
					double lo = 0.0;
					double hi = plan[k].alpha;
					for (std::size_t it = 0; it < p.maxRepairIterations && remaining() > 0; ++it)
					{
						const double mid = 0.5 * (lo + hi);
						const auto x = VaisOperators::displace(parent.x, bounds, plan[k].direction, mid);
						if (!problem.withinBounds(x))
						{
							hi = mid;  // outside the bounds: no evaluation needed
							continue;
						}
						Point trial = evaluateAll(std::vector<std::vector<double>>{ x }).front();
						if (trial.violation == 0.0)
						{
							lo = mid;
							clones[k] = std::move(trial);
							valid[k] = true;
						}
						else
							hi = mid;
					}
				}

				// Step 3: SiSA over the cells and the valid clones; the cells get the fitness of this population.
				std::vector<std::size_t> validIdx;
				std::vector<std::vector<double>> pF;
				for (const auto& c : population)
					pF.push_back(c.fMin);
				for (std::size_t k = 0; k < clones.size(); ++k)
					if (valid[k])
					{
						validIdx.push_back(k);
						pF.push_back(clones[k].fMin);
					}
				const auto sisa = VaisOperators::sisaFitness(pF);
				for (std::size_t i = 0; i < cells; ++i)
					population[i].fitness = sisa.fitness[i];

				// Non-dominated points of the population go to the memory. Infeasible points are not admitted:
				// updateArchive() drops them.
				std::vector<Point> nondominated;
				for (std::size_t idx = 0; idx < pF.size(); ++idx)
				{
					if (sisa.dominationCounts[idx] != 0)
						continue;
					Point q = idx < cells ? population[idx] : clones[validIdx[idx - cells]];
					q.fitness = sisa.fitness[idx];
					nondominated.push_back(std::move(q));
				}
				memory = Detail::updateArchive(memory, nondominated, p.memorySize);

				// Step 4: clonal selection, lowest fitness wins, the parent keeps ties.
				for (std::size_t i = 0; i < cells; ++i)
				{
					std::vector<double> fits;
					std::vector<std::size_t> owners;
					for (std::size_t pos = 0; pos < validIdx.size(); ++pos)
						if (plan[validIdx[pos]].cell == i)
						{
							fits.push_back(sisa.fitness[cells + pos]);
							owners.push_back(validIdx[pos]);
						}
					const std::size_t choice = VaisOperators::selectBestClone(population[i].fitness, fits);
					if (choice > 0)
					{
						const double fitness = fits[choice - 1];
						population[i] = clones[owners[choice - 1]];
						population[i].fitness = fitness;
					}
				}
			}

			// Steps 6-7: affinity suppression of the memory.
			memory = suppressClose(memory, p.memorySize, m);
			if (remaining() == 0)
				break;

			// Step 8: keep the lowest-fitness memory members, leaving room for at least ceil(newcomerFraction * N)
			// newcomers, then fill the rest with feasible uniform samples. The population can stay smaller than N
			// when the sampling rounds (maxRepairIterations) do not find enough feasible points.
			const auto minNewcomers = static_cast<std::size_t>(std::ceil(p.newcomerFraction * static_cast<double>(p.populationSize)));
			const std::size_t keep = std::min(memory.size(), p.populationSize - minNewcomers);
			std::vector<std::size_t> order(memory.size());
			std::iota(order.begin(), order.end(), 0);
			std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b)
			{
				return memory[a].fitness < memory[b].fitness;
			});

			std::vector<Point> next;
			next.reserve(p.populationSize);
			for (std::size_t k = 0; k < keep; ++k)
				next.push_back(memory[order[k]]);

			std::size_t need = p.populationSize - keep;
			for (std::size_t round = 0; round < p.maxRepairIterations && need > 0 && remaining() > 0; ++round)
			{
				const std::size_t batch = std::min(need, remaining());
				for (Point& e : evaluateAll(uniformSample(batch, bounds, rng)))
					if (e.violation == 0.0 && need > 0)
					{
						next.push_back(std::move(e));
						--need;
					}
			}
			population = std::move(next);
		}

		memory = suppressClose(memory, p.memorySize, m);

		Result result;
		std::vector<std::vector<double>> fMin;
		fMin.reserve(memory.size());
		for (const auto& q : memory)
		{
			result.x.push_back(q.x);
			result.f.push_back(q.f);
			result.violation.push_back(q.violation);
			fMin.push_back(q.fMin);
		}
		fillPareto(result, fMin);
		return result;
	}

	namespace VaisOperators
	{
		SisaResult sisaFitness(const std::vector<std::vector<double>>& fMin)
		{
			const std::size_t n = fMin.size();
			SisaResult out;
			out.fitness.assign(n, 0.0);
			out.dominationCounts.assign(n, 0);
			out.dominatedCounts.assign(n, 0);
			if (n == 0)
				return out;

			for (std::size_t i = 0; i < n; ++i)
				for (std::size_t j = i + 1; j < n; ++j)
				{
					if (Pareto::dominates(fMin[i], fMin[j]))
					{
						++out.dominatedCounts[i];
						++out.dominationCounts[j];
					}
					else if (Pareto::dominates(fMin[j], fMin[i]))
					{
						++out.dominatedCounts[j];
						++out.dominationCounts[i];
					}
				}

			for (std::size_t i = 0; i < n; ++i)
				if (out.dominationCounts[i] == 0)
					++out.nondominatedCount;
				else
					++out.dominatedCount;

			const double denominator = 1.0 + static_cast<double>(out.dominatedCount);
			for (std::size_t i = 0; i < n; ++i)
				out.fitness[i] = (out.dominationCounts[i] == 0)
				                     ? static_cast<double>(out.dominatedCounts[i]) / denominator
				                     : static_cast<double>(out.dominationCounts[i]);
			return out;
		}

		double normalisedFitness(double fitness, double fMin, double fMax)
		{
			if (!std::isfinite(fitness) || !std::isfinite(fMin) || !std::isfinite(fMax))
				throw std::invalid_argument("VaisOperators: fitness values must be finite");
			if (fMax < fMin)
				throw std::invalid_argument("VaisOperators: fMax must be >= fMin");
			const double range = fMax - fMin;
			if (range <= 1e-14)
				return 0.0;
			return std::clamp((fitness - fMin) / range, 0.0, 1.0);
		}

		double mutationAmplitude(double beta, double normalisedFitness)
		{
			if (!(beta > 0.0) || !std::isfinite(beta))
				throw std::invalid_argument("VaisOperators: beta must be finite and positive");
			if (!(normalisedFitness >= 0.0 && normalisedFitness <= 1.0))
				throw std::invalid_argument("VaisOperators: normalised fitness must be in [0, 1]");
			return beta * std::exp(-normalisedFitness);
		}

		std::vector<double> gaussianStep(std::size_t dimension, std::mt19937_64& rng)
		{
			std::normal_distribution<double> normal(0.0, 1.0);
			std::vector<double> z(dimension);
			for (double& v : z)
				v = normal(rng);
			return z;
		}

		std::vector<double> displace(const std::vector<double>& x,
		                             const std::vector<std::pair<double, double>>& bounds,
		                             const std::vector<double>& direction, double alpha)
		{
			if (x.size() != bounds.size() || direction.size() != bounds.size())
				throw std::invalid_argument("VaisOperators::displace: dimensions do not match");
			std::vector<double> out(x.size());
			for (std::size_t i = 0; i < x.size(); ++i)
				out[i] = x[i] + alpha * (bounds[i].second - bounds[i].first) * direction[i];
			return out;
		}

		std::size_t selectBestClone(double parentFitness, const std::vector<double>& cloneFitness)
		{
			if (!std::isfinite(parentFitness))
				throw std::invalid_argument("VaisOperators::selectBestClone: parent fitness must be finite");
			std::size_t best = 0;
			double bestFitness = parentFitness;
			for (std::size_t i = 0; i < cloneFitness.size(); ++i)
			{
				if (!std::isfinite(cloneFitness[i]))
					throw std::invalid_argument("VaisOperators::selectBestClone: clone fitness must be finite");
				if (cloneFitness[i] < bestFitness)
				{
					bestFitness = cloneFitness[i];
					best = i + 1;
				}
			}
			return best;
		}
	}
}
