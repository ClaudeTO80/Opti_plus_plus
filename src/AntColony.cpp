#include "AntColony.h"
#include <algorithm>
#include <cmath>
#include <random>
#include <utility>

namespace AnalysisGenerator
{
	namespace
	{
		const double kInf = std::numeric_limits<double>::infinity();

		/// Pheromone on the arcs (from, to); the extra row n is the start state of the construction.
		class Pheromone
		{
		public:
			Pheromone(std::size_t n, double initial) : n_(n), values_(n * n, initial) {}

			double operator()(AntComponent from, AntComponent to) const { return values_[from * n_ + to]; }
			double& at(AntComponent from, AntComponent to) { return values_[from * n_ + to]; }

			void evaporate(double persistence)
			{
				for (double& v : values_)
					v *= persistence;
			}

			void localUpdate(AntComponent from, AntComponent to, double rate, double initial)
			{
				at(from, to) = (1.0 - rate) * at(from, to) + rate * initial;
			}

			void globalUpdate(AntComponent from, AntComponent to, double rate, double deposit)
			{
				at(from, to) = (1.0 - rate) * at(from, to) + rate * deposit;
			}

		private:
			std::size_t n_;
			std::vector<double> values_;
		};

		struct Ant
		{
			AntSolution components;
			double cost = kInf;  ///< Infinity when the ant did not complete a solution with a valid cost.
		};

		/// Heuristic value of a move, checked: it must be finite and positive.
		double heuristicOf(const ConstructiveProblem& problem, AntComponent from, AntComponent to)
		{
			const double value = problem.heuristic(from, to);
			if (!(value > 0.0) || !std::isfinite(value))
				throw std::invalid_argument("AntColony: heuristic values must be finite and strictly positive");
			return value;
		}

		/// Unnormalised transition weight tau^alpha * eta^beta.
		double weight(const ConstructiveProblem& problem, const Pheromone& ph,
		              const AntColonyParameters& o, AntComponent from, AntComponent to)
		{
			return std::pow(ph(from, to), o.alpha) * std::pow(heuristicOf(problem, from, to), o.beta);
		}

		/// Transition probabilities over the candidates; uniform when all weights vanish.
		std::vector<double> transitionProbabilities(const ConstructiveProblem& problem, const Pheromone& ph,
		                                            const AntColonyParameters& o, AntComponent from,
		                                            const std::vector<AntComponent>& candidates)
		{
			std::vector<double> w;
			w.reserve(candidates.size());
			double sum = 0.0;
			for (AntComponent to : candidates)
			{
				if (to >= problem.componentCount())
					throw std::out_of_range("AntColony: component index out of range");
				const double v = weight(problem, ph, o, from, to);
				w.push_back(v);
				sum += v;
			}
			if (candidates.empty())
				return {};
			if (!(sum > 0.0) || !std::isfinite(sum))
			{
				const double uniform = 1.0 / static_cast<double>(candidates.size());
				for (double& v : w)
					v = uniform;
			}
			else
				for (double& v : w)
					v /= sum;
			return w;
		}

		AntComponent chooseNext(const ConstructiveProblem& problem, const Pheromone& ph,
		                        const AntColonyParameters& o, AntComponent from,
		                        const std::vector<AntComponent>& candidates, std::mt19937_64& rng)
		{
			if (candidates.empty())
				throw std::invalid_argument("AntColony: no feasible move available");

			if (o.variant == AntColonyVariant::AntColonySystem)
			{
				std::uniform_real_distribution<double> unit(0.0, 1.0);
				if (unit(rng) <= o.q0)
					return *std::max_element(candidates.begin(), candidates.end(), [&](AntComponent a, AntComponent b)
					{
						return weight(problem, ph, o, from, a) < weight(problem, ph, o, from, b);
					});
			}

			const auto p = transitionProbabilities(problem, ph, o, from, candidates);
			std::discrete_distribution<std::size_t> dist(p.begin(), p.end());
			return candidates[dist(rng)];
		}

		/// Cost of a complete solution; failures and invalid costs become infinity.
		double evaluateCost(const ConstructiveProblem& problem, const AntSolution& s)
		{
			double c = kInf;
			try
			{
				c = problem.cost(s);
			}
			catch (const std::exception&)
			{
				return kInf;
			}
			return (std::isfinite(c) && c > 0.0) ? c : kInf;
		}

		/// One ant builds a solution move by move.
		Ant constructSolution(const ConstructiveProblem& problem, Pheromone& ph, const AntColonyParameters& o,
		                      std::mt19937_64& rng, std::size_t& evaluations)
		{
			const std::size_t n = problem.componentCount();
			Ant ant;
			for (std::size_t step = 0; step < o.maxSteps; ++step)
			{
				if (problem.isComplete(ant.components))
				{
					++evaluations;
					ant.cost = evaluateCost(problem, ant.components);
					return ant;
				}

				const auto candidates = problem.feasibleMoves(ant.components);
				if (candidates.empty())
					return ant;

				const AntComponent from = ant.components.empty() ? n : ant.components.back();
				const AntComponent next = chooseNext(problem, ph, o, from, candidates, rng);
				ant.components.push_back(next);
				if (o.variant == AntColonyVariant::AntColonySystem)
					ph.localUpdate(from, next, o.localUpdateRate, o.initialPheromone);
			}
			return ant;  // maxSteps reached without a complete solution
		}
	}

	ConstructiveProblem::ConstructiveProblem(std::size_t componentCount, MovesFunction feasibleMoves,
	                                         HeuristicFunction heuristic, CompleteFunction isComplete,
	                                         CostFunction cost)
		: componentCount_(componentCount),
		  feasibleMoves_(std::move(feasibleMoves)),
		  heuristic_(std::move(heuristic)),
		  isComplete_(std::move(isComplete)),
		  cost_(std::move(cost))
	{
		if (componentCount_ == 0)
			throw std::invalid_argument("ConstructiveProblem: at least one component is required");
		if (!feasibleMoves_ || !heuristic_ || !isComplete_ || !cost_)
			throw std::invalid_argument("ConstructiveProblem: every callback must be set");
	}

	AntColony::AntColony(const AntColonyParameters& params) : options(params)
	{
		options.validate();
	}

	AntColonyResult AntColony::run(const ConstructiveProblem& problem) const
	{
		options.validate();
		const AntColonyParameters& o = options;
		const std::size_t n = problem.componentCount();

		std::mt19937_64 rng(seed_);
		Pheromone ph(n + 1, o.initialPheromone);
		AntColonyResult result;
		std::size_t evaluations = 0;

		for (std::size_t iteration = 0; iteration < o.iterations; ++iteration)
		{
			std::vector<Ant> colony;
			colony.reserve(o.ants);
			for (std::size_t k = 0; k < o.ants; ++k)
			{
				if (o.maxEvaluations != 0 && evaluations >= o.maxEvaluations)
					break;

				Ant ant = constructSolution(problem, ph, o, rng, evaluations);
				if (std::isfinite(ant.cost))
				{
					++result.constructedSolutions;
					if (ant.cost < result.bestCost)
					{
						result.bestCost = ant.cost;
						result.best = ant.components;
					}
				}
				colony.push_back(std::move(ant));
			}

			if (o.variant == AntColonyVariant::AntSystem)
			{
				ph.evaporate(o.persistence);
				for (const Ant& ant : colony)
				{
					if (!std::isfinite(ant.cost))
						continue;
					const double deposit = o.depositScale / ant.cost;
					AntComponent from = n;
					for (AntComponent to : ant.components)
					{
						ph.at(from, to) += deposit;
						from = to;
					}
				}
			}
			else if (!result.best.empty())
			{
				const double deposit = o.depositScale / result.bestCost;
				AntComponent from = n;
				for (AntComponent to : result.best)
				{
					ph.globalUpdate(from, to, o.globalUpdateRate, deposit);
					from = to;
				}
			}

			result.iterations = iteration + 1;
			result.bestCostHistory.push_back(result.bestCost);
			if (o.maxEvaluations != 0 && evaluations >= o.maxEvaluations)
			{
				result.evaluationLimitReached = true;
				break;
			}
		}

		result.evaluations = evaluations;
		return result;
	}
}
