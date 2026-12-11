/* ****************************************** */
/*   CarSensors.hpp                           */
/*                                            */
/*   By: Luc <lucdemercey@gmail.com>          */
/*                                            */
/*   Created: 2026/10/14 17:04:19 by Luc      */
/*   Updated: 2026/10/14 17:04:19 by Luc      */
/* ****************************************** */

#pragma once

#include <array>
#include <numbers>
#include <cmath>
#include <span>

#include "Track/Car.hpp"
#include "Track/Track.hpp"
#include "Track/CarObservation.hpp"

// Snapshot of another car, taken at the start of a tick so that every car of
// a race observes the same world, whatever the update order.
struct OpponentState {
	Vec2 position{};
	float heading = 0.0f;
	float speed = 0.0f;
	float coordinate = 0.0f; // wrapped track coordinate (TrackLocation::coordinate)
	float lateral = 0.0f;	 // TrackLocation::lateralDistance
	float radius = 2.3f;
};

[[nodiscard]] inline std::array<float, CarObservation::rayCount> sensorAngles(const Car& car) {
	constexpr float pi = std::numbers::pi_v<float>;
	const float h = car.heading();
	return {h + pi / 2.0f, h + pi / 4.0f, h, h - pi / 4.0f, h - pi / 2.0f};
}

[[nodiscard]] inline std::array<float, 5> measureWallDistances(const Car& car, const Track& track, float sensorRange) {
	const auto angles = sensorAngles(car);
	std::array<float, 5> distances{};
	for (std::size_t i = 0; i < angles.size(); ++i) {
		// the angle includes car.heading(), so the ray turns with the car
		distances[i] = track.raycast(car.position(), angles[i], sensorRange);
	}
	return distances;
}

// Distance from `origin` along `angle` to the first circle hit, or maxDistance.
// A ray starting inside a circle reports 0.
[[nodiscard]] inline float raycastCars(Vec2 origin, float angle, float maxDistance,
									   std::span<const OpponentState> opponents) noexcept {
	const float dx = std::cos(angle), dy = std::sin(angle);
	float best = maxDistance;
	for (const auto& other : opponents) {
		const float ox = other.position.x - origin.x, oy = other.position.y - origin.y;
		const float along = ox * dx + oy * dy;
		const float squaredMiss = ox * ox + oy * oy - along * along;
		const float squaredRadius = other.radius * other.radius;
		if (squaredMiss > squaredRadius)
			continue;
		if (ox * ox + oy * oy <= squaredRadius)
			return 0.0f;
		const float hit = along - std::sqrt(squaredRadius - squaredMiss);
		if (hit >= 0.0f && hit < best)
			best = hit;
	}
	return best;
}

// Nearest car ahead (direction > 0) or behind (direction < 0) along the track.
[[nodiscard]] inline NeighbourObservation findNeighbour(const TrackLocation& location, float speed,
														float trackLength, std::span<const OpponentState> opponents,
														float direction) noexcept {
	NeighbourObservation result;
	for (const auto& other : opponents) {
		const float signedGap = std::remainder(other.coordinate - location.coordinate, trackLength);
		const float gap = signedGap * direction;
		// Exactly level cars count as "ahead" so that a side-by-side car is never invisible.
		if (gap < 0.0f || (gap == 0.0f && direction < 0.0f) || gap > CarObservation::neighbourRange)
			continue;
		if (!result.present || gap < result.gap) {
			result.present = true;
			result.gap = gap;
			result.lateralOffset = other.lateral - location.lateralDistance;
			result.relativeSpeed = other.speed - speed;
		}
	}
	return result;
}

[[nodiscard]] inline CarObservation observeCar(const Car& car, const Track& track, float sensorRange,
											   const TrackLocation* location = nullptr,
											   std::span<const OpponentState> opponents = {}) {
	const TrackLocation here = location ? *location : track.locate(car.position());

	CarObservation observation;
	observation.wallDistance = measureWallDistances(car, track, sensorRange);
	const auto angles = sensorAngles(car);
	for (std::size_t i = 0; i < angles.size(); ++i) {
		const float hit = raycastCars(car.position(), angles[i], observation.wallDistance[i], opponents);
		observation.carDistance[i] = hit < observation.wallDistance[i] ? hit : sensorRange;
	}

	observation.speed = car.speed();
	observation.headingError = std::remainder(car.heading() - here.heading, 2.0f * std::numbers::pi_v<float>);
	observation.lateralPosition = here.lateralDistance;
	observation.halfRoadWidth = track.roadWidth() / 2.0f;

	for (std::size_t i = 0; i < CarObservation::lookaheadCount; ++i) {
		const float future = track.headingAt(here.coordinate + CarObservation::lookaheadDistances[i]);
		observation.upcomingTurn[i] = std::remainder(future - here.heading, 2.0f * std::numbers::pi_v<float>);
	}

	observation.ahead = findNeighbour(here, car.speed(), track.length(), opponents, 1.0f);
	observation.behind = findNeighbour(here, car.speed(), track.length(), opponents, -1.0f);
	return observation;
}
