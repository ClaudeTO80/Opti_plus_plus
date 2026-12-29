#pragma once
/**
 * @file NsgaCommon.h
 * @brief Internal helpers shared by the NSGA-II variants (real-coded Nsga2 and binary-coded Nsga2Binary).
 * @details Not part of the public interface: lives in src/ and is not installed.
 */
#include <algorithm>
#include <cstddef>
#include <numeric>
#include <utility>
#include <vector>
#include "Algorithm.h"
#include "Pareto.h"
#include "Problem.h"

namespace AnalysisGenerator
{
	namespace nsga
	{
		/// One member of the population together with its ranking data.
		struct Member
		{
			std::vector<double> x;        ///< Decision vector.
			std::vector<double> f;        ///< Objectives, user sense.
			std::vector<double> fMin;     ///< Objectives, minimisation sense.
			double violation = 0.0;       ///< Total constraint violation.
			std::size_t rank = 0;         ///< Front index (0 = best).
			double crowding = 0.0;        ///< Crowding distance inside its front.
		};

		/**
		 * @brief Builds a member from a decision vector and its evaluation.
		 * @param problem Problem the evaluation belongs to; its objective senses define fMin.
		 * @param x Decision vector, moved into the member.
		 * @param e Evaluation of @p x.
		 * @return The member, with rank and crowding at their default values (0).
		 */
		inline Member makeMember(const Problem& problem, std::vector<double> x, const Evaluation& e)
		{
			Member m;
			m.x = std::move(x);
			m.f = e.objectives;
			m.fMin = Algorithm::toMinimisation(problem, e.objectives);
			m.violation = violationOf(e);
			return m;
		}

		/**
		 * @brief Assigns rank and crowding distance to every member and returns the fronts.
		 * @details Ranks come from constrained non-dominated sorting on fMin and violation. Crowding distance is
		 *          computed inside each front.
		 * @param pop Population to rank; the rank and crowding fields of its members are overwritten.
		 * @return Fronts, best first; each front lists indices into @p pop.
		 */
		inline std::vector<std::vector<std::size_t>> rankAndCrowd(std::vector<Member>& pop)
		{
			std::vector<std::vector<double>> f;
			std::vector<double> viol;
			f.reserve(pop.size());
			viol.reserve(pop.size());
			for (const auto& m : pop)
			{
				f.push_back(m.fMin);
				viol.push_back(m.violation);
			}

			auto fronts = Pareto::nonDominatedSort(f, viol);
			for (std::size_t r = 0; r < fronts.size(); ++r)
			{
				auto dist = Pareto::crowdingDistance(f, fronts[r]);
				for (std::size_t k = 0; k < fronts[r].size(); ++k)
				{
					pop[fronts[r][k]].rank = r;
					pop[fronts[r][k]].crowding = dist[k];
				}
			}
			return fronts;
		}

		/**
		 * @brief Environmental selection: keeps the best @p size members of @p pool (NSGA-II).
		 * @details Whole fronts are taken in rank order while they fit. The last front that fits only partially
		 *          contributes its least crowded members. The selected members are moved out of @p pool.
		 * @param pool Ranked-on-entry candidates; ranks and crowding are recomputed here.
		 * @param size Number of members to keep.
		 * @param distinct When true, inside the last front that fits only partially a member whose objective
		 *                 vector is already selected is taken only after every member with a new vector.
		 *                 Without it, copies of one objective vector compete on crowding distance, whose value
		 *                 for identical points depends on the order of the sort.
		 * @return The selected members, in front order.
		 */
		inline std::vector<Member> selectNext(std::vector<Member>& pool, std::size_t size, bool distinct = false)
		{
			auto fronts = rankAndCrowd(pool);

			std::vector<Member> next;
			next.reserve(size);
			for (const auto& front : fronts)
			{
				if (next.size() + front.size() <= size)
				{
					for (std::size_t idx : front)
						next.push_back(std::move(pool[idx]));  // each index occurs in one front only
					continue;
				}

				// Last front that fits partially: prefer the least crowded members.
				std::vector<std::size_t> order(front.size());
				std::iota(order.begin(), order.end(), 0);
				std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b)
				{
					return pool[front[a]].crowding > pool[front[b]].crowding;
				});
				if (!distinct)
				{
					for (std::size_t k = 0; next.size() < size; ++k)
						next.push_back(std::move(pool[front[order[k]]]));
					break;
				}

				std::vector<std::size_t> copies;  // members whose objective vector is already selected
				for (std::size_t k = 0; k < order.size() && next.size() < size; ++k)
				{
					const Member& cand = pool[front[order[k]]];
					bool seen = false;
					for (const Member& chosen : next)
						seen = seen || chosen.fMin == cand.fMin;
					if (seen)
						copies.push_back(order[k]);
					else
						next.push_back(std::move(pool[front[order[k]]]));
				}
				for (std::size_t k = 0; k < copies.size() && next.size() < size; ++k)
					next.push_back(std::move(pool[front[copies[k]]]));
				break;
			}
			return next;
		}
	}
}
