#include "ML/OvertakeTrainer.hpp"
#include "Parallel.hpp"

#include <algorithm>
#include <cmath>

namespace {
// Does the pace car, alone, drive the first seconds of this scenario without crashing?
bool paceSurvives(const Track& track, const Network& pace, const OvertakeScenario& scenario) {
	Agent agent = makePaceCar(track, pace, scenario);
	for (int i = 0; i < 120 * 10 && agent.isActive(); ++i)
		agent.step(1.0f / 120.0f);
	return !agent.crashed();
}
} // namespace

std::string OvertakeTrainer::narrowRoadMessage(const Track& track) {
	const auto metres = [](float value) { return std::to_string(static_cast<int>(std::round(value))); };
	return "Mode depassement impossible : la route fait " + metres(track.roadWidth()) + " m de large, il faut au moins "
		   + metres(minRoadWidth) + " m pour que deux voitures tiennent cote a cote. Le mode Chrono reste disponible "
		   "sur ce circuit.";
}

OvertakeTrainer::OvertakeTrainer(const Track& track, Network pace, std::vector<Network> population,
								 std::uint32_t seed, float paceSpeedFraction)
	: _track(track), _pace(std::move(pace)), _population(std::move(population)), _generator(seed) {
	if (_population.empty())
		throw neuralError("Overtake training needs a population");
	if (!roadWideEnough(_track))
		throw trackError(narrowRoadMessage(_track));
	_curriculum.setPaceSpeedFraction(paceSpeedFraction);
	prepareScenarios();
	_results.assign(_population.size(), {});
	startRound();
}

void OvertakeTrainer::prepareScenarios() {
	_scenarios = _curriculum.scenarios(_track, rounds);
	// A pace car that cannot start from its side of the road would void the round.
	for (auto& scenario : _scenarios)
		if (scenario.paceLateral != 0.0f && !paceSurvives(_track, _pace, scenario))
			scenario.paceLateral = 0.0f;
}

void OvertakeTrainer::startRound() {
	_heats.clear();
	_heats.reserve(_population.size());
	for (const Network& network : _population)
		_heats.emplace_back(_track, network, _pace, _scenarios.at(_round));
}

std::optional<OvertakeTrainer::GenerationReport> OvertakeTrainer::step(float dt, int ticks, bool parallel) {
	// Heats never interact, so each one can run on its own thread.
	const auto run = [&](std::size_t i) {
		for (int t = 0; t < ticks && !_heats[i].finished(); ++t)
			_heats[i].step(dt);
	};
	if (parallel)
		parallelFor(_heats.size(), run);
	else
		for (std::size_t i = 0; i < _heats.size(); ++i)
			run(i);

	if (!std::all_of(_heats.begin(), _heats.end(), [](const OvertakeHeat& h) { return h.finished(); }))
		return std::nullopt;

	for (std::size_t i = 0; i < _heats.size(); ++i)
		_results[i].push_back(_heats[i].result());
	if (++_round < _scenarios.size()) {
		startRound();
		return std::nullopt;
	}
	return finishGeneration();
}

OvertakeTrainer::GenerationReport OvertakeTrainer::finishGeneration() {
	GenerationReport report;
	report.generation = _generation;
	report.paceSpeedFraction = _curriculum.paceSpeedFraction();
	report.mutationScale = _evolution.strengthScale();

	std::vector<float> fitness(_population.size(), 0.0f);
	for (std::size_t i = 0; i < _population.size(); ++i) {
		for (const OvertakeResult& r : _results[i]) {
			fitness[i] += r.fitness();
			report.populationClean += r.clean() ? 1 : 0;
		}
		fitness[i] /= static_cast<float>(_results[i].size());
	}
	const auto ranking =
		rankPopulation(fitness.size(), [&](std::size_t a, std::size_t b) { return fitness[a] > fitness[b]; });
	report.bestIndex = ranking.front();
	report.bestFitness = fitness[report.bestIndex];
	const auto& bestRounds = _results[report.bestIndex];
	report.bestClean = static_cast<std::size_t>(
		std::count_if(bestRounds.begin(), bestRounds.end(), [](const OvertakeResult& r) { return r.clean(); }));

	report.improved = report.bestFitness > _bestFitness;
	if (report.improved) {
		_bestFitness = report.bestFitness;
		report.best = _population[report.bestIndex];
	}
	report.levelUp = _curriculum.update(bestRounds);
	if (report.levelUp)
		_bestFitness = -std::numeric_limits<float>::infinity(); // harder scenarios, new reference

	_population = _evolution.nextGeneration(_population, ranking, report.improved || report.levelUp, _generator);
	prepareScenarios();
	_round = 0;
	_results.assign(_population.size(), {});
	++_generation;
	startRound();
	return report;
}
