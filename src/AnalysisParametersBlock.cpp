/** @file AnalysisParametersBlock.cpp  @brief Implementation of AnalysisParametersBlock: samples, Pareto front, correlations and dumping. */
#include "STLHeaders.h"
#include "AnalysisParametersBlock.h"

using namespace std;
using namespace AnalysisGenerator;

shared_ptr<Sample> AnalysisParametersBlock::getSample(int i)
{
	return samples_.get(i);
}

std::shared_ptr<Sample> AnalysisParametersBlock::getSampleObjectives(int i)
{
	return samplesObjs_.get(i);
}

std::shared_ptr<Sample> AnalysisParametersBlock::getSampleConstraints(int i)
{
	return samplesConstr_.get(i);
}

/**
 * @brief Returns one constraint value of a sample.
 * @details Returns the sentinel -1e30 if indSample is past the end of samplesConstr_ or indConstr is past the end of the sample values.
 */
double AnalysisParametersBlock::getSampleConstraint(int indSample, int indConstr)
{
	if (indSample >= (int)samplesConstr_.dim() ||
		indConstr >= (int)samplesConstr_.get(indSample)->values_.size())
		return -1e30;

	return samplesConstr_.get(indSample)->values_[indConstr];
}

/**
 * @brief Adds @p sample to samples_ only.
 * @details samplesObjs_, samplesConstr_, feasibile_ and satisfied_ are not updated, so they fall out of step with samples_.
 * Use addSample(const std::vector<double>&) to keep the sets aligned.
 */
bool AnalysisParametersBlock::addSample(shared_ptr<Sample> sample)
{
	return samples_.add(sample);
}

/**
 * @brief Adds each sample to samples_ only (see addSample(std::shared_ptr<Sample>)).
 * @details Always returns true.
 */
bool AnalysisParametersBlock::addSamples(const vector<shared_ptr<Sample>>& samples)
{
	for_each(samples.begin(), samples.end(), [&](const shared_ptr<Sample>& curr)
	{
		samples_.add(curr);
	});

	return true;
}

/**
 * @brief Adds @p param to the parameter set without a duplicate-name check.
 * @details See AnalysisParameters::addParameter(): a duplicate name is appended.
 */
shared_ptr<AnalysisParameter> AnalysisParametersBlock::addParameter(shared_ptr<AnalysisParameter> param)
{
	return params_.addParameter(param);
}

shared_ptr<AnalysisParameter> AnalysisParametersBlock::addParameter(string name, double lb, double ub)
{
	return params_.addParameter(name, lb,ub);
}

shared_ptr<AnalysisParameter> AnalysisParametersBlock::addParameter(string name, const vector<double>& values)
{
	return params_.addParameter(name, values);
}

shared_ptr<AnalysisParameter> AnalysisParametersBlock::addParameter(string name, double lb, double ub, int dim)
{
	return params_.addParameter(name, lb, ub, dim);
}

shared_ptr<AnalysisParameter> AnalysisParametersBlock::addParameter(string name, const vector<double>& values, int dim)
{
	return params_.addParameter(name, values, dim);
}

shared_ptr<AnalysisObjective> AnalysisParametersBlock::addObjective(string name, AnalysisObjective::ObjDir dir)
{
	return objs_.addObjective(name, dir);
}

std::shared_ptr<AnalysisConstraint> AnalysisParametersBlock::addConstraint(std::string name, double lb, double ub)
{
	return constr_.addConstraint(name, lb, ub);
}

std::shared_ptr<AnalysisConstraint> AnalysisParametersBlock::addConstraint(std::string name, AnalysisConstraint::ConstrType type, double value)
{
	return constr_.addConstraint(name, type, value);
}

std::shared_ptr<AnalysisConstraint> AnalysisParametersBlock::addConstraint(std::string name, std::vector<double> values)
{
	return constr_.addConstraint(name, values);
}

const vector<shared_ptr<AnalysisParameter>>& AnalysisParametersBlock::getParameters() { return params_.getParameters(); }
const vector<shared_ptr<AnalysisObjective>>& AnalysisParametersBlock::getObjectives() { return objs_.getObjectives(); }
const vector<shared_ptr<AnalysisConstraint>>& AnalysisParametersBlock::getConstraints() { return constr_.getConstraints(); }

/**
 * @brief Sets the value of objective @p name in sample @p index.
 * @details Returns false if no objective has that name. @p index is not checked: an index past the end of samplesObjs_ gives a null pointer, which is dereferenced.
 */
bool AnalysisParametersBlock::setObjective(string name, double value,int index)
{
	auto pos=objs_.getIndex(name);

	if (pos == -1)
		return false;

	auto sample = samplesObjs_.get(index);
	return sample->setValue(value, pos);
}

/**
 * @brief Sets the value of constraint @p name in sample @p index.
 * @details Returns false if no constraint has that name. @p index is not checked: an index past the end of samplesConstr_ gives a null pointer, which is dereferenced.
 */
bool AnalysisParametersBlock::setConstraint(string name, double value, int index)
{
	auto pos = constr_.getIndex(name);

	if (pos == -1)
		return false;

	auto sample = samplesConstr_.get(index);
	return sample->setValue(value, pos);
}

/**
 * @brief Returns the value of parameter @p name in sample @p pos.
 * @details Returns the sentinel -1e30 if the parameter does not exist, if there is no sample at @p pos, or if the parameter index
 * is past the end of the sample values.
 */
const double AnalysisParametersBlock::getValue(string name,int pos)
{
	int index=params_.findElement(name);

	if (index < 0)
		return -1e30;

	auto sample = samples_.get(pos);
	if (!sample.get())
		return -1e30;

	if (index >= (int)sample->values_.size())
		return -1e30;

	return sample->values_[index];
}

size_t AnalysisParametersBlock::getNumSamples() { return samples_.dim(); }

/**
 * @brief Adds a sample and its objective and constraint rows.
 * @details The objective row holds the sentinel 1e30 for MIN_ objectives and -1e30 for MAX_ and TARGET_ objectives.
 * The constraint row holds 0. Every constraint starts satisfied and the sample starts feasible.
 */
bool AnalysisParametersBlock::addSample(const vector<double>& value)
{ 
	auto temp = new Sample(value);
	shared_ptr<Sample> tt;
	tt.reset(temp);
	auto ret=samples_.add(tt);

	if (ret)
	{
		vector<double> currObjs;
		currObjs.reserve(objs_.dim());

		for (int i = 0; i < (int)objs_.dim(); ++i)
		{
			auto dir = objs_.get(i)->dir();
			if (dir == AnalysisObjective::MIN_)
				currObjs.push_back(1e30);

			if (dir == AnalysisObjective::MAX_ || dir == AnalysisObjective::TARGET_)
				currObjs.push_back(-1e30);
		}

		vector<double> currConstr;
		currConstr.reserve(constr_.dim());

		for (int i = 0; i < (int)constr_.dim(); ++i)
			currConstr.push_back(0);

		samplesObjs_.add(shared_ptr<Sample>(new Sample(currObjs)));
		samplesConstr_.add(shared_ptr<Sample>(new Sample(currConstr)));

		feasibile_.push_back(true);
		vector<bool> temp;
		temp.resize(constr_.dim());
		fill(temp.begin(), temp.end(), true);
		satisfied_.push_back(temp);
	}
	return ret;
}

/**
 * @brief Adds each row with addSample(const std::vector<double>&).
 * @details Reserves capacity in samples_ and samplesObjs_ first. Returns the number of rows added.
 */
unsigned int AnalysisParametersBlock::addSamples(const vector<vector<double>>& values)
{ 
	unsigned int num= 0;
	samples_.capacity(values.size());
	samplesObjs_.capacity(values.size());
	for_each(values.begin(), values.end(), [&](const vector<double>& value)
	{
		num += (int)addSample(value);
	});

	return num;
}

/**
 * @brief Writes the samples to a text file.
 * @details Returns false only if the file cannot be opened. The header row is written when @p headers is true. Each row starts with the
 * 1-based sample index, followed by the parameter values, the objective values and the constraint values. With OPTIPP_DUMP_PARETO,
 * evalParetoFront() is run first and only Pareto-optimal samples are written. With OPTIPP_DUMP_FEAS only feasible samples are written.
 */
bool AnalysisParametersBlock::dumpSamples(	const string& fileName,
											int opts,
											bool headers,
											ios_base::openmode mode,
											string separator)
{
	ofstream ofs(fileName, mode);

	if (!ofs.is_open())
		return false;

	int numSamples = (int)samples_.dim();
	auto params = params_.getParameters();
	int numVars = (int)params.size();

	auto objs = objs_.getObjectives();
	int numObjs = (int)objs.size();

	auto constrs = constr_.getConstraints();
	int numConstr = (int)constrs.size();

	bool feasibileOnly	= (opts & OPTIPP_DUMP_FEAS) != 0;
	bool paretoOnly		= (opts & OPTIPP_DUMP_PARETO) != 0;

	if (paretoOnly)
		evalParetoFront();

	if (headers)
	{
		ofs << "SampleIndex" << separator;

		for (auto& param: params)
			ofs << param->name() << separator;

		for (auto& param : objs)
			ofs << param->name() << separator;

		for (auto& param : constrs)
			ofs << param->name() << separator;

		ofs << endl;
	}

	for (int i = 0; i < numSamples; ++i)
	{
		if (paretoOnly && !paretoSols_[i]) // paretoSols_[i] is true for Pareto-optimal samples
			continue;

		if (!feasibileOnly || feasibile_[i])
		{
			ofs << to_string(i+1) << separator;
			auto currSample = samples_.get(i);
			for (int j = 0; j < numVars; ++j)
				ofs << currSample->values_[j] << separator;

			auto currObj = samplesObjs_.get(i);
			for (int j = 0; j < numObjs; ++j)
				ofs << currObj->values_[j] << separator;

			auto currConstr = samplesConstr_.get(i);
			for (int j = 0; j < numConstr; ++j)
				ofs << currConstr->values_[j] << separator;

			ofs << endl;
		}
	}

	return true;


}


	
std::shared_ptr<AnalysisParametersBlock> AnalysisParametersBlock::create()
{
	return std::shared_ptr<AnalysisParametersBlock>(new AnalysisParametersBlock());
}

/**
 * @brief Returns a deep copy of the block.
 * @details Parameters, objectives and constraints are cloned, and each sample is copied into a new object.
 * satisfied_, feasibile_, paretoSols_ and corrCoeff_ are copied as they are.
 */
std::shared_ptr<AnalysisParametersBlock> AnalysisParametersBlock::clone()
{
	auto out = create();

	out->params_ = params_.clone();
	out->objs_ = objs_.clone();
	out->constr_ = constr_.clone();

	auto copySet = [](const SamplesSet& src, SamplesSet& dst)
	{
		dst.samples_.reserve(src.samples_.size());
		for (const auto& curr : src.samples_)
			dst.samples_.push_back(std::shared_ptr<Sample>(new Sample(curr->values_)));
	};

	copySet(samples_, out->samples_);
	copySet(samplesObjs_, out->samplesObjs_);
	copySet(samplesConstr_, out->samplesConstr_);

	out->satisfied_ = satisfied_;
	out->feasibile_ = feasibile_;
	out->paretoSols_ = paretoSols_;
	out->corrCoeff_ = corrCoeff_;

	return out;
}

/**
 * @brief Sets one entry of satisfied_.
 * @details Does nothing if indSample or indConstr is out of range.
 */
void AnalysisParametersBlock::setConstraintSatisfied(int indSample, int indConstr, bool value)
{
	if (indSample < 0 || indSample >= (int)satisfied_.size())
		return;

	if (indConstr < 0 || indConstr >= (int)satisfied_[indSample].size())
		return;

	satisfied_[indSample][indConstr] = value;
}

/**
 * @brief Sets one entry of feasibile_.
 * @details Does nothing if indSample is out of range.
 */
void AnalysisParametersBlock::setSampleFeasible(int indSample, bool value)
{
	if (indSample < 0 || indSample >= (int)feasibile_.size())
		return;

	feasibile_[indSample] = value;
}

/**
 * @brief Marks the Pareto-optimal feasible samples in paretoSols_.
 * @details Only MIN_ and MAX_ objectives take part, and MAX_ values are negated so that all of them are minimised.
 * A feasible sample is Pareto-optimal unless another feasible sample is no worse in every such objective and better in at least one.
 * Infeasible samples are never marked. With no MIN_ or MAX_ objective, every feasible sample is marked.
 */
void AnalysisParametersBlock::evalParetoFront()
{
	// Only MIN_ and MAX_ objectives take part in dominance; TARGET_ objectives are ignored.
	// Objective k of a sample is stored at position k of its objectives Sample (see addSample).
	std::vector<size_t> objIdx;
	std::vector<double> sign;
	for (size_t o = 0; o < objs_.dim(); ++o)
	{
		auto dir = objs_.get((int)o)->dir();
		if (dir == AnalysisObjective::MIN_)
		{
			objIdx.push_back(o);
			sign.push_back(1.0);
		}
		else if (dir == AnalysisObjective::MAX_)
		{
			objIdx.push_back(o);
			sign.push_back(-1.0);
		}
	}

	size_t n = samples_.dim();
	paretoSols_.assign(n, false);

	auto val = [&](size_t i, size_t k) { return sign[k] * samplesObjs_.get((int)i)->values_[objIdx[k]]; };

	for (size_t i = 0; i < n; ++i)
	{
		if (!feasibile_[i])
			continue;

		bool dominated = false;
		for (size_t j = 0; j < n && !dominated; ++j)
		{
			if (j == i || !feasibile_[j])
				continue;

			bool allLE = true;
			bool anyLT = false;
			for (size_t k = 0; k < objIdx.size(); ++k)
			{
				double a = val(j, k);
				double b = val(i, k);
				if (a > b)
					allLE = false;
				if (a < b)
					anyLT = true;
			}

			dominated = allLE && anyLT;
		}

		paretoSols_[i] = !dominated;
	}
}

/**
 * @brief Fills corrCoeff_ with the correlation of each parameter and each objective.
 * @details Constraints are not used. Entries are -2 when there are fewer than two samples or when the correlation cannot be computed.
 */
void AnalysisParametersBlock::evalCorrCoeff()
{
	size_t nS = samples_.dim();
	size_t nP = params_.getParameters().size();
	size_t nO = objs_.dim();

	// corrCoeff_[p][o]: correlation between parameter p and objective o; -2 when not computable.
	corrCoeff_.assign(nP, std::vector<double>(nO, -2.0));

	if (nS < 2)
		return;

	for (size_t p = 0; p < nP; ++p)
	{
		std::vector<double> x;
		x.reserve(nS);
		for (size_t i = 0; i < nS; ++i)
			x.push_back(samples_.get((int)i)->values_[p]);

		for (size_t o = 0; o < nO; ++o)
		{
			std::vector<double> y;
			y.reserve(nS);
			for (size_t i = 0; i < nS; ++i)
				y.push_back(samplesObjs_.get((int)i)->values_[o]);

			corrCoeff_[p][o] = Utils::StatisticTools::CorrCoeff(x, y);
		}
	}
}
