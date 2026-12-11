#include "ML/Overtake.hpp"

#include <array>
#include <cmath>
#include <limits>
#include <numbers>

namespace {
constexpr float topSpeed = 50.0f;

Vec2 pointBeside(const Track& track, float coordinate, float lateral) {
	const Vec2 center = track.pointAt(coordinate);
	const float heading = track.headingAt(coordinate);
	// The left normal of the track is (-sin, cos).
	return Vec2{center.x - std::sin(heading) * lateral, center.y + std::cos(heading) * lateral};
}

// Total heading change over the `distance` metres after `coordinate`.
float turning(const Track& track, float coordinate, float distance) {
	constexpr float step = 10.0f;
	float total = 0.0f;
	float previous = track.headingAt(coordinate);
	for (float d = step; d <= distance; d += step) {
		const float heading = track.headingAt(coordinate + d);
		total += std::abs(std::remainder(heading - previous, 2.0f * std::numbers::pi_v<float>));
		previous = heading;
	}
	return total;
}

Agent makeDriver(const Track& track, const Network& network, float coordinate, float lateral) {
	Agent agent{track, pointBeside(track, coordinate, lateral), coordinate};
	agent.setNetwork(network);
	return agent;
}
} // namespace

std::optional<float> measureSoloLapTime(const Track& track, const Network& network) {
	Agent agent = makeDriver(track, network, -6.0f, 0.0f);
	constexpr float dt = 1.0f / 120.0f;
	while (agent.isActive() && agent.lapCount() < 2)
		agent.step(dt);
	if (agent.lapCount() < 2)
		return std::nullopt;
	return agent.lastLapTime();
}

float OvertakeResult::fitness() const noexcept {
	float score = progress + 40.0f * closing;
	if (overtook)
		score += 2000.0f + 50.0f * std::max(0.0f, timeout - overtakeTime);
	if (contact)
		score -= 1000.0f;
	if (crashed)
		score -= 500.0f;
	return score;
}

Agent makePaceCar(const Track& track, const Network& pace, const OvertakeScenario& scenario) {
	if (!(scenario.paceSpeedFraction > 0.0f && scenario.paceSpeedFraction <= 1.0f))
		throw neuralError("Pace car speed fraction must be in (0, 1]");
	Agent agent = makeDriver(track, pace, scenario.startCoordinate + scenario.gap, scenario.paceLateral);
	agent.setSpeedLimit(scenario.paceSpeedFraction * topSpeed);
	return agent;
}

OvertakeHeat::OvertakeHeat(const Track& track, const Network& learner, const Network& pace,
						   const OvertakeScenario& scenario)
	: _learner(makeDriver(track, learner, scenario.startCoordinate, scenario.learnerLateral)),
	  _pace(makePaceCar(track, pace, scenario)), _startGap(scenario.gap), _bestGap(-scenario.gap) {
	if (!(scenario.gap > 2.0f * _learner.car().collisionRadius()))
		throw neuralError("The pace car must start clear of the learner");
}

void OvertakeHeat::step(float dt) {
	if (finished())
		return;

	// Both cars observe the world as it was at the start of the tick.
	const std::array<OpponentState, 1> learnerView{_pace.opponentState()};
	const std::array<OpponentState, 1> paceView{_learner.opponentState()};
	if (_pace.isActive())
		_learner.step(dt, learnerView);
	else
		_learner.step(dt);
	_pace.step(dt, paceView);
	_time += dt;

	const Vec2 a = _learner.car().position(), b = _pace.car().position();
	const float reach = _learner.car().collisionRadius() + _pace.car().collisionRadius();
	if (_learner.isActive() && _pace.isActive() && std::hypot(a.x - b.x, a.y - b.y) < reach)
		_learner.registerContact();

	if (_overtook || !_pace.isActive())
		return;
	// Counted up to the contact itself: the penalty outweighs it anyway.
	_bestGap = std::max(_bestGap, gap());
	if (!_learner.isActive())
		return;
	if (gap() > overtakeMargin) {
		if (_aheadSince < 0.0f)
			_aheadSince = _time;
		if (_time - _aheadSince >= holdTime) {
			_overtook = true;
			_overtakeTime = _aheadSince;
		}
	} else {
		_aheadSince = -1.0f;
	}
}

bool OvertakeHeat::finished() const noexcept {
	if (!_learner.isActive() || _time >= timeout)
		return true;
	if (_overtook)
		return _time >= _overtakeTime + holdTime + timeAfterOvertake;
	// A pace car that crashed or stalled voids the rest of the exercise.
	return !_pace.isActive();
}

OvertakeResult OvertakeHeat::result() const noexcept {
	OvertakeResult result;
	result.overtook = _overtook && !_learner.hadContact();
	result.overtakeTime = _overtakeTime;
	result.contact = _learner.hadContact();
	result.crashed = _learner.crashed();
	result.progress = _learner.bestProgress();
	result.timeout = timeout;
	result.closing = std::clamp(_bestGap + _startGap, 0.0f, _startGap + overtakeMargin);
	return result;
}

void OvertakeCurriculum::setPaceSpeedFraction(float fraction) {
	if (!(fraction > 0.0f && fraction <= 1.0f))
		throw neuralError("Pace car speed fraction must be in (0, 1]");
	_fraction = fraction;
	_streak = 0;
}

bool OvertakeCurriculum::update(std::span<const OvertakeResult> bestRounds) noexcept {
	const bool allClean = !bestRounds.empty()
						  && std::all_of(bestRounds.begin(), bestRounds.end(),
										 [](const OvertakeResult& r) { return r.clean(); });
	if (!allClean) {
		_streak = 0;
		return false;
	}
	if (++_streak < requiredStreak || _fraction >= maxFraction)
		return false;
	_fraction = std::min(maxFraction, _fraction + stepFraction);
	_streak = 0;
	return true;
}

std::vector<OvertakeScenario> OvertakeCurriculum::scenarios(const Track& track, std::size_t rounds) const {
	constexpr float carRadius = 2.3f;
	const float side = std::max(0.0f, std::min(3.0f, track.roadWidth() / 2.0f - carRadius - 0.25f));
	constexpr std::array<float, 3> gaps{25.0f, 40.0f, 32.0f};
	const std::array<float, 3> paceSides{0.0f, side, -side};
	const std::array<float, 3> learnerSides{0.0f, -side, side};

	std::vector<OvertakeScenario> result;
	result.reserve(rounds);
	const float sector = track.length() / static_cast<float>(rounds);
	for (std::size_t i = 0; i < rounds; ++i) {
		OvertakeScenario s;
		// Start where the road ahead is the straightest in this sector of the
		// lap: a standing start in a corner is a crash, not an overtaking lesson.
		const float sectorStart = -6.0f + sector * static_cast<float>(i);
		s.startCoordinate = sectorStart;
		float straightest = std::numeric_limits<float>::infinity();
		for (float c = sectorStart; c < sectorStart + sector * 0.75f; c += 10.0f) {
			const float turn = turning(track, c, 150.0f);
			if (turn < straightest - 1e-3f) {
				straightest = turn;
				s.startCoordinate = c;
			}
		}
		s.gap = gaps[i % gaps.size()];
		s.paceLateral = paceSides[i % paceSides.size()];
		s.learnerLateral = learnerSides[i % learnerSides.size()];
		s.paceSpeedFraction = _fraction;
		// Fall back to the centreline where the road is too tight for an offset.
		if (!track.canDrive(pointBeside(track, s.startCoordinate, s.learnerLateral), carRadius))
			s.learnerLateral = 0.0f;
		if (!track.canDrive(pointBeside(track, s.startCoordinate + s.gap, s.paceLateral), carRadius))
			s.paceLateral = 0.0f;
		result.push_back(s);
	}
	return result;
}
