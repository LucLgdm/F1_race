/* ****************************************** */
/*   Agent.hpp                                */
/*                                            */
/*   By: Luc <lucdemercey@gmail.com>          */
/*                                            */
/*   Created: 2026/10/16 11:04:51 by Luc      */
/*   Updated: 2026/10/16 11:04:51 by Luc      */
/* ****************************************** */

#pragma once

#include <algorithm>
#include <vector>
#include <optional>
#include <span>

#include "Exception.hpp"
#include "Simulation.hpp"
#include "ML/Network.hpp"
#include "ML/ProgressTracker.hpp"


class Agent {
	public:
		explicit Agent(const Track& track, Vec2 startPosition,
			std::optional<float> startingRaceCoordinate = {});

		// Driving network shape: CarObservation::inputCount -> 16 -> 16 -> 3 (Tanh).
		[[nodiscard]] static Network makeNetwork();
		// Convert a network trained on observation version 1 (8 inputs): the new
		// inputs start with zero weights, so the car drives exactly as before.
		[[nodiscard]] static Network upgradeLegacyNetwork(const Network& legacy);

		void step(float dt, std::span<const OpponentState> opponents = {});
		void reset();
		// Car-to-car contact: ends the trial, like a wall crash.
		void registerContact() noexcept;
		// Optional speed cap (m/s), e.g. for the pace car of the overtaking scenario.
		void setSpeedLimit(std::optional<float> limit);

		[[nodiscard]] const Car& car() const noexcept;
		[[nodiscard]] bool isActive() const noexcept;
		[[nodiscard]] float progress() const noexcept;
		[[nodiscard]] float racePosition() const noexcept;
		[[nodiscard]] float bestProgress() const noexcept;
		[[nodiscard]] const Network& network() const noexcept;
		[[nodiscard]] std::size_t lapCount() const noexcept;
		[[nodiscard]] float lastLapTime() const noexcept;
		[[nodiscard]] bool trackFinished() const noexcept;
		[[nodiscard]] bool crashed() const noexcept { return _crashed; }
		[[nodiscard]] bool hadContact() const noexcept { return _contact; }
		[[nodiscard]] float elapsedTime() const noexcept { return _elapsedTime; }
		[[nodiscard]] OpponentState opponentState() const noexcept { return _simulation.opponentState(); }

		void setNetwork(const Network& network);
		void mutateNetwork(float probability, float strength, std::mt19937& generator);
		void randomizeNetwork();

	private:
		const Track& _track;
		Simulation _simulation;
		Network _network;
		ProgressTracker _progress;
		float _startingRaceCoordinate; // camera ranking, independent of the learning score

		bool _active = true;
		bool _crashed = false;
		bool _contact = false;
		float _elapsedTime = 0.0f;
		std::optional<float> _speedLimit;

		float _maxDuration = 120.0f;
		static constexpr float _maxTimeWithoutProgress = 3.0f;
};