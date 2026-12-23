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

	// A sample whose objective function throws is marked as failed and the run goes on.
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
		auto objs = block_->getObjectives();
		for_each(objs.begin(), objs.end(), [&](const shared_ptr<AnalysisObjective>&curr)
		{
			block_->addObjective(string("mean_").append(curr->name()), curr->dir());
			block_->addObjective(string("stdvar_").append(curr->name()), AnalysisObjective::ObjDir::MIN_);
		});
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

			vector<double> variances;
			auto params=block_->getParameters();
			variances.reserve(params.size());
			for_each(params.begin(), params.end(), [&](const shared_ptr<AnalysisParameter>& curr)
			{
				if (curr->varType() == AnalysisParameter::ABSOLUTE_)
					variances.push_back(curr->variance());
				else if (curr->varType() == AnalysisParameter::PERCENTAGE_)
					variances.push_back(curr->variance() * block_->getValue(curr->name(), i) / 100);
			});

			RobustDesignGenerator rdg(block_->getSample(i)->getValues(),variances,numSamples_);
			rdg.generate();
			auto rdgMatrix = rdg.getMatrix();
			auto tempBlock = block_->clone();
			vector<vector<double>> objs;
			objs.resize(tempBlock->getObjectives().size());

			for_each(objs.begin(), objs.end(), [&](vector<double>& curr) 
			{
				curr.resize(numSamples_+1);
			});

			tempBlock->addSamples(rdgMatrix);
			auto allBasicObjs = block_->getSampleObjectives(i);
			for (int k = 0; k < (int)objs.size()/3; ++k)
				objs[k][0] = allBasicObjs->getValues()[k];

			for (int j = 1; j <= numSamples_; ++j)
			{
				bool ok = objf_(tempBlock, j);

				if (ok)
				{
					auto allObjs = tempBlock->getSampleObjectives(j);

					for (int k = 0; k < (int)objs.size() / 3; ++k)
						objs[k][j] = allObjs->getValues()[k];
				}
			}

			int pos = (int)objs.size() / 3;
			for (int k = 0; k < pos; ++k)
			{
				auto currName = tempBlock->getObjectives()[k]->name();
				block_->setObjective(string("mean_").append(currName), Utils::StatisticTools::mean(objs[k]), i);
				block_->setObjective(string("stdvar_").append(currName), Utils::StatisticTools::stdVariance(objs[k]), i);
			}
		}

		if (ret)
		{
			vector<shared_ptr<AnalysisConstraint>> constr = block_->getConstraints();
			int numConstr=(int)constr.size();

			for (int j = 0; j < numConstr; ++j)
			{
				auto satisfied = constr[j]->isSatisfed(block_->getSampleConstraint(i, j));
				block_->setConstraintSatisfied(i, j, satisfied);
				if (!satisfied)
					block_->setSampleFeasibile(i, false);
			}
		}
	}

	return;
}

namespace
{
	/// Violation of one constraint in the convention g(x) <= 0 when satisfied (same rules as AnalysisConstraint::isSatisfed).
	/// A NaN value counts as violated, as it does in isSatisfed.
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
	// are not used: every evaluation works on its own copy with one sample added at the end.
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
		auto work = tpl->clone();
		const int index = (int)work->getNumSamples();
		if (!work->addSample(x))
			throw std::runtime_error("Model::run: the parameter block refused a sample");

		Evaluation e;
		if (!objf(work, index))
		{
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

