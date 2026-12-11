/* ****************************************** */
/*   Agent.cpp                                */
/*                                            */
/*   By: Luc <lucdemercey@gmail.com>          */
/*                                            */
/*   Created: 2026/10/16 11:08:04 by Luc      */
/*   Updated: 2026/10/16 11:08:04 by Luc      */
/* ****************************************** */

#include "ML/Agent.hpp"
#include <iostream>

Agent::Agent(const Track& track, Vec2 startPosition, std::optional<float> startingRaceCoordinate)
	: _track(track), _simulation(track, startPosition),
	  _network(makeNetwork()),
	  _progress(track.length(), track.progressAt(startPosition)),
	  _startingRaceCoordinate(startingRaceCoordinate.value_or(
		  std::remainder(_simulation.location().coordinate, track.length()))),
	  _maxDuration(std::max(120.0f, track.length() / 5.0f)) {
	if (!std::isfinite(_startingRaceCoordinate))
		throw neuralError("Starting race coordinate must be finite");
}

Network Agent::makeNetwork() {
	return Network{std::vector<Layer>{Layer{CarObservation::inputCount, 16, Activation::Tanh},
									  Layer{16, 16, Activation::Tanh},
									  Layer{16, 3, Activation::Tanh}}};
}

Network Agent::upgradeLegacyNetwork(const Network& legacy) {
	return legacy.remapInputs(CarObservation::inputCount, CarObservation::legacyInputIndices);
}

void Agent::step(float dt, std::span<const OpponentState> opponents) {
	if (!_active)
		return;

	const auto observation = _simulation.observe(opponents);
	const auto inputs = observation.normalized(Simulation::sensorRange, 50.0f);

	const auto outputs = _network.forward(inputs);
	if (outputs.size() != 3)
		throw neuralError("A driving network must produce three outputs");

	CarControls controls;
	controls.steering = std::clamp(outputs[0], -1.0f, 1.0f);
	controls.throttle = std::clamp(outputs[1], 0.0f, 1.0f);
	controls.brake    = std::clamp(outputs[2], 0.0f, 1.0f);
	if (_speedLimit && _simulation.car().speed() >= *_speedLimit)
		controls.throttle = 0.0f;

	const bool collided = _simulation.step(controls, dt);
	_crashed = _crashed || collided;
	_progress.update(_simulation.location().coordinate, dt);
	_elapsedTime += dt;
	if (collided || _elapsedTime >= _maxDuration || _progress.hasStalled(_maxTimeWithoutProgress)
		|| _simulation.lapCount() >= 5)
		_active = false;
}

/*******************************
 * Guetters & Setters
 ******************************/

const Car& Agent::car() const noexcept {
	return _simulation.car();
}

bool Agent::isActive() const noexcept {
	return _active;
}

float Agent::progress() const noexcept {
	return _progress.progress();
}

float Agent::racePosition() const noexcept {
	return _startingRaceCoordinate + _progress.progress();
}

float Agent::bestProgress() const noexcept {
	return _progress.bestProgress();
}

const Network& Agent::network() const noexcept {
	return _network;
}

void Agent::setNetwork(const Network& network) {
	if (network.inputCount() != CarObservation::inputCount || network.outputCount() != 3)
		throw neuralError("A driving network must read the current observation and produce three outputs");
	_network = network;
}

std::size_t Agent::lapCount() const noexcept {
	return _simulation.lapCount();
}

float Agent::lastLapTime() const noexcept {
	return _simulation.lastLapTime();
}

bool Agent::trackFinished() const noexcept {
	return _simulation.trackFinished();
}

void Agent::reset() {
	_simulation.reset();
	_progress.reset(_simulation.location().coordinate);
	_active = true;
	_crashed = false;
	_contact = false;
	_elapsedTime = 0.0f;
}

void Agent::registerContact() noexcept {
	_contact = true;
	_active = false;
}

void Agent::setSpeedLimit(std::optional<float> limit) {
	if (limit && (!std::isfinite(*limit) || *limit <= 0.0f))
		throw neuralError("Speed limit must be finite and positive");
	_speedLimit = limit;
}

void Agent::mutateNetwork(float probability, float strength, std::mt19937& generator) {
	_network.mutate(probability, strength, generator);
}

void Agent::randomizeNetwork() {
	_network = makeNetwork();
}