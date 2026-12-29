/** @file Model.cpp
 *  @brief Legacy Model: runs the objective function on the samples of a generator, and adapts the block to a Problem for the Algorithm hierarchy.
 */
#include "Model.h"
#include "AnalysisConstraints.h"
#include "RobustDesign.h"
#include <algorithm>
#include <cmath>
#include <future>
#include <limits>
#include <stdexcept>
#include <string>
#ifdef OPTIPP_WITH_THREADPOOL
#include "TK4CPP/ThreadPool/ThreadPool.h"
#endif

using namespace std;
using namespace AnalysisGenerator;

Model::Model() {};

Model::Model(std::shared_ptr<Generator>& generator) : generator_(generator) 
{
	auto temp = generator_->getBlock();
	setBlock(temp);
	return;
}

void Model::setGenerator(std::shared_ptr<Generator>& generator)
{
	generator_ = generator;
	auto temp = generator_->getBlock();
	setBlock(temp);
	return;
}

void Model::setBlock(std::shared_ptr<AnalysisParametersBlock>& block)
{
	block_ = block;
	return;
}

std::vector<bool> Model::evalObjectives(std::size_t dim)
{
	std::vector<bool> ok(dim, false);

	// An std::exception thrown by the objective function makes that sample count as not evaluated (ok is false).
	// The message goes to std::cerr and the run goes on. Other exception types propagate.
	auto evalOne = [this](std::size_t i) -> bool
	{
		try
		{
			return objf_(block_, (int)i);
		}
		catch (const std::exception& e)
		{
			std::cerr << "Objective evaluation failed for sample " << i + 1 << ": " << e.what() << std::endl;
			return false;
		}
	};

#ifdef OPTIPP_WITH_THREADPOOL
	if (threads_ > 1 && dim > 1)
	{
		// Parallel path: one task per sample. Progress lines are printed only by the serial path.
		TK4CPP::TP::ThreadPoolConfig cfg;
		cfg.minThreads = threads_;
		cfg.maxThreads = threads_;
		TK4CPP::TP::ThreadPool pool(cfg);
		pool.start();

		std::vector<std::future<bool>> futures;
		futures.reserve(dim);
		for (std::size_t i = 0; i < dim; ++i)
		{
			auto fut = pool.submitWithFuture([&evalOne, i]() { return evalOne(i); });
			if (!fut)
				throw std::runtime_error("Model::evalObjectives: thread pool refused sample " + std::to_string(i + 1));
			futures.push_back(std::move(*fut));
		}

		for (std::size_t i = 0; i < dim; ++i)
			ok[i] = futures[i].get();

		pool.shutdown();
		return ok;
	}
#endif

	for (std::size_t i = 0; i < dim; ++i)
	{
		std::cout << "Starting evaluation of solution " << i + 1 << " of " << dim << std::endl;
		ok[i] = evalOne(i);
	}
	return ok;
}

void Model::run()
{
	if (!objf_)
		throw std::logic_error("Model::run: objective function not set (call setObjf first)");

	generator_->generate();
	auto mat = generator_->getMatrix();

	if (robustDesign_)
	{
		auto findObjective = [this](const string& name) -> shared_ptr<AnalysisObjective>
		{
			for (const auto& o : block_->getObjectives())
				if (o->name() == name)
					return o;
			return nullptr;
		};

		// The base objectives are recorded on the first robust run only. mean_/stdvar_ are added once:
		// a second run() must not duplicate them.
		if (robustBaseObjNames_.empty())
			for (const auto& o : block_->getObjectives())
				robustBaseObjNames_.push_back(o->name());

		for (const auto& name : robustBaseObjNames_)
		{
			auto base = findObjective(name);
			if (!base)
				throw logic_error("Model::run: robust base objective '" + name + "' no longer in the block");
			if (!findObjective("mean_" + name))
				block_->addObjective(string("mean_") + name, base->dir());
			if (!findObjective("stdvar_" + name))
				block_->addObjective(string("stdvar_") + name, AnalysisObjective::ObjDir::MIN_);
		}
	}

	block_->addSamples(mat);
	auto dim = block_->getNumSamples();

	// Basic objectives: independent per sample, so they can run in parallel.
	// Robust design keeps the serial path, because it adds samples to a cloned block per sample.
	std::vector<bool> basicOk;
	if (!robustDesign_)
		basicOk = evalObjectives(dim);

	for (int i = 0; i < (int)dim; ++i)
	{
		bool ret = basicOk.empty() ? false : basicOk[i];

		if (robustDesign_)
		{
			cout << "Starting evaluation of solution " << i + 1 << " of " << dim << endl;
			ret = objf_(block_, i);

			vector<double> stdDevs;
			auto params=block_->getParameters();
			stdDevs.reserve(params.size());
			for_each(params.begin(), params.end(), [&](const shared_ptr<AnalysisParameter>& curr)
			{
				if (curr->stdDeviationType() == AnalysisParameter::ABSOLUTE_)
					stdDevs.push_back(curr->stdDeviation());
				else if (curr->stdDeviationType() == AnalysisParameter::PERCENTAGE_)
					stdDevs.push_back(curr->stdDeviation() * block_->getValue(curr->name(), i) / 100);
			});

			// Robust design: numSamples_ perturbations of the point are evaluated on a clone of the block. The mean
			// and the standard deviation of each base objective, over the point and its perturbations, are stored for sample i.
			RobustDesignGenerator rdg(block_->getSample(i)->getValues(),stdDevs,numSamples_);
			rdg.generate();
			auto rdgMatrix = rdg.getMatrix();
			auto tempBlock = block_->clone();
			const int numBaseObjs = (int)robustBaseObjNames_.size();
			vector<vector<double>> objs;
			objs.resize(numBaseObjs);

			for_each(objs.begin(), objs.end(), [&](vector<double>& curr) 
			{
				curr.resize(numSamples_+1);
			});

			tempBlock->addSamples(rdgMatrix);
			auto allBasicObjs = block_->getSampleObjectives(i);
			for (int k = 0; k < numBaseObjs; ++k)
				objs[k][0] = allBasicObjs->getValues()[k];

			for (int j = 1; j <= numSamples_; ++j)
			{
				// A perturbation whose objective function returns false keeps 0 in objs, and still counts in the mean and standard deviation.
				bool ok = objf_(tempBlock, j);

				if (ok)
				{
					auto allObjs = tempBlock->getSampleObjectives(j);

					for (int k = 0; k < numBaseObjs; ++k)
						objs[k][j] = allObjs->getValues()[k];
				}
			}

			for (int k = 0; k < numBaseObjs; ++k)
			{
				const auto& currName = robustBaseObjNames_[k];
				block_->setObjective(string("mean_") + currName, Utils::StatisticTools::mean(objs[k]), i);
				block_->setObjective(string("stdvar_") + currName, Utils::StatisticTools::stdVariance(objs[k]), i);
			}
		}

		// Constraints are checked only when the objective function returned true. Otherwise the sample keeps
		// the initial feasibility flag (true) set by addSample().
		if (ret)
		{
			vector<shared_ptr<AnalysisConstraint>> constr = block_->getConstraints();
			int numConstr=(int)constr.size();

			for (int j = 0; j < numConstr; ++j)
			{
				auto satisfied = constr[j]->isSatisfied(block_->getSampleConstraint(i, j));
				block_->setConstraintSatisfied(i, j, satisfied);
				if (!satisfied)
					block_->setSampleFeasible(i, false);
			}
		}
	}

	return;
}

namespace
{
	/// Violation of one constraint in the convention g(x) <= 0 when satisfied. LB_, UB_ and DB_ use the comparisons of the bound classes;
	/// AV_ uses exact equality, without the tolerance of ValuesList::isSatisfied.
	/// A NaN value counts as violated, as it does in isSatisfied.
	double constraintViolation(AnalysisConstraint::ConstrType type, double lb, double ub,
	                           const std::vector<double>& allowed, double value)
	{
		double g = 0.0;
		switch (type)
		{
		case AnalysisConstraint::LB_:
			g = lb - value;
			break;
		case AnalysisConstraint::UB_:
			g = value - ub;
			break;
		case AnalysisConstraint::DB_:
			g = std::max(lb - value, value - ub);
			break;
		case AnalysisConstraint::AV_:
			g = std::find(allowed.begin(), allowed.end(), value) != allowed.end() ? -1.0 : 1.0;
			break;
		default:
			break;
		}
		return std::isnan(g) ? std::numeric_limits<double>::infinity() : g;
	}
}

Problem Model::toProblem()
{
	if (!block_)
		throw std::logic_error("Model::run: no parameter block (call setGenerator or setBlock first)");
	if (!objf_)
		throw std::logic_error("Model::run: objective function not set (call setObjf first)");

	// Definitions of the block (parameters, objectives, constraints). Samples are copied too, but they
	// are not evaluated: every evaluation works on its own copy, and its point is appended after them.
	auto tpl = block_->clone();

	std::vector<std::pair<double, double>> bounds;
	for (const auto& p : tpl->getParameters())
	{
		if (p->isArray())
			throw std::invalid_argument("Model::run: array parameter '" + p->name() + "' is not supported by Algorithm");
		if (!p->values().empty())
			throw std::invalid_argument("Model::run: parameter '" + p->name() +
			                            "' has fixed values; Algorithm supports bounded parameters only");
		bounds.emplace_back(p->lb(), p->ub());
	}

	std::vector<Sense> senses;
	for (const auto& o : tpl->getObjectives())
	{
		switch (o->dir())
		{
		case AnalysisObjective::MIN_:
			senses.push_back(Sense::Minimize);
			break;
		case AnalysisObjective::MAX_:
			senses.push_back(Sense::Maximize);
			break;
		default:
			throw std::invalid_argument("Model::run: objective '" + o->name() +
			                            "' has TARGET direction, which Algorithm does not support");
		}
	}

	struct ConstraintInfo
	{
		AnalysisConstraint::ConstrType type;
		double lb;
		double ub;
		std::vector<double> allowed;
	};
	std::vector<ConstraintInfo> cons;
	for (const auto& c : tpl->getConstraints())
		cons.push_back({ c->type(), c->lb(), c->ub(), c->values() });

	std::vector<double> worst;
	worst.reserve(senses.size());
	for (Sense s : senses)
		worst.push_back(s == Sense::Minimize ? std::numeric_limits<double>::infinity()
		                                     : -std::numeric_limits<double>::infinity());

	const std::size_t numCons = cons.size();
	auto objf = objf_;  // copied: the problem stays valid if this model is changed later

	auto evaluate = [tpl, objf, cons, worst, numCons](const std::vector<double>& x) -> Evaluation
	{
		// An std::exception from objf is caught by evaluateOrFail(), which marks the point as failed; other exceptions propagate.
		auto work = tpl->clone();
		// Index of the new point: it follows the samples copied from the block.
		const int index = (int)work->getNumSamples();
		if (!work->addSample(x))
			throw std::runtime_error("Model::run: the parameter block refused a sample");

		Evaluation e;
		if (!objf(work, index))
		{
			// A failed sample: worst objective values, and every constraint violated (g = 1).
			e.objectives = worst;
			e.constraints.assign(numCons, 1.0);
			e.failed = true;
			return e;
		}

		e.objectives = work->getSampleObjectives(index)->getValues();
		e.constraints.reserve(numCons);
		for (std::size_t j = 0; j < numCons; ++j)
			e.constraints.push_back(constraintViolation(cons[j].type, cons[j].lb, cons[j].ub, cons[j].allowed,
			                                            work->getSampleConstraint(index, (int)j)));
		return e;
	};

	return Problem(std::move(bounds), std::move(senses), numCons, std::move(evaluate));
}

Result Model::run(Algorithm& algorithm)
{
	Problem problem = toProblem();
	return algorithm.run(problem);
}

void Model::dumpSamples(const std::string& filename,int opts=0)
{
	block_->dumpSamples(filename,opts);
	return;
}

void Model::setObjf(std::function<bool(std::shared_ptr<AnalysisParametersBlock>&, int)> objf) { objf_ = objf; }

