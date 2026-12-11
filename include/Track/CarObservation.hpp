/* ****************************************** */
/*   CarObservation.hpp                       */
/*                                            */
/*   By: Luc <lucdemercey@gmail.com>          */
/*                                            */
/*   Created: 2026/10/14 16:24:07 by Luc      */
/*   Updated: 2026/10/14 16:24:07 by Luc      */
/* ****************************************** */

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include "Exception.hpp"

// What a car knows about the nearest other car in one direction along the
// track. `present == false` means nobody within the detection range.
struct NeighbourObservation {
	bool present = false;
	float gap = 0.0f;			// metres along the track, always >= 0
	float lateralOffset = 0.0f; // other lateral - own lateral, metres (left positive)
	float relativeSpeed = 0.0f; // other speed - own speed, m/s
};

// Observation encoding version 2 (see ChampionIO). Version 1 only had the
// wall distances, the speed and the heading error (8 inputs).
struct CarObservation {
	static constexpr std::size_t rayCount = 5;
	static constexpr std::size_t lookaheadCount = 3;
	static constexpr std::array<float, lookaheadCount> lookaheadDistances{30.0f, 60.0f, 100.0f};
	static constexpr float neighbourRange = 100.0f;
	static constexpr std::size_t inputCount = 23;

	// Index of each version 1 input inside the version 2 input vector,
	// used to warm start an old champion (see Network::remapInputs).
	static constexpr std::array<std::size_t, 8> legacyInputIndices{0, 1, 2, 3, 4, 10, 11, 12};

	std::array<float, rayCount> wallDistance{};
	std::array<float, rayCount> carDistance{}; // sensor range when no car is visible (a car behind a wall is hidden)

	float speed = 0.0f;
	float headingError = 0.0f;	  // in radian
	float lateralPosition = 0.0f; // metres from the centreline, left positive
	float halfRoadWidth = 1.0f;
	std::array<float, lookaheadCount> upcomingTurn{}; // track heading change in radian

	NeighbourObservation ahead;
	NeighbourObservation behind;

	[[nodiscard]] std::array<float, inputCount> normalized(float sensorRange, float maxSpeed) const {
		if (sensorRange <= 0.0f || maxSpeed <= 0.0f || halfRoadWidth <= 0.0f)
			throw carError("SensorRange, maxSpeed and halfRoadWidth must be strict positive");

		constexpr float pi = 3.14159265358979323846f;
		std::array<float, inputCount> inputs{};
		std::size_t i = 0;
		for (float distance : wallDistance)
			inputs[i++] = distance / sensorRange;
		for (float distance : carDistance)
			inputs[i++] = distance / sensorRange;
		inputs[i++] = speed / maxSpeed;
		inputs[i++] = std::sin(headingError);
		inputs[i++] = std::cos(headingError);
		inputs[i++] = std::clamp(lateralPosition / halfRoadWidth, -1.0f, 1.0f);
		for (float turn : upcomingTurn)
			inputs[i++] = std::clamp(turn / pi, -1.0f, 1.0f);
		for (const NeighbourObservation* neighbour : {&ahead, &behind}) {
			// 1 / 0 / 0 when nobody is there: "far away, aligned, same speed".
			inputs[i++] = neighbour->present ? std::clamp(neighbour->gap / neighbourRange, 0.0f, 1.0f) : 1.0f;
			inputs[i++] = neighbour->present
							  ? std::clamp(neighbour->lateralOffset / (2.0f * halfRoadWidth), -1.0f, 1.0f)
							  : 0.0f;
			inputs[i++] = neighbour->present ? std::clamp(neighbour->relativeSpeed / maxSpeed, -1.0f, 1.0f)
											 : 0.0f;
		}
		return inputs;
	}
};
