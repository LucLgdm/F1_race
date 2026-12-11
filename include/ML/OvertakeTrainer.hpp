#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <random>
#include <string>
#include <vector>

#include "ML/Evolution.hpp"
#include "ML/Overtake.hpp"

// Overtaking training loop, independent of the window: every network of the
// population drives `rounds` scenarios against its own pace car (one heat per
// network and round), then the population evolves on the mean fitness.
class OvertakeTrainer {
	public:
		static constexpr std::size_t rounds = 3;
		// Narrower roads leave too little room for two cars side by side
		// (on essais.f1, 12 m, nothing was learned in 200 generations).
		static constexpr float minRoadWidth = 20.0f;
		[[nodiscard]] static bool roadWideEnough(const Track& track) noexcept {
			return track.roadWidth() >= minRoadWidth;
		}
		[[nodiscard]] static std::string narrowRoadMessage(const Track& track);

		struct GenerationReport {
			std::size_t generation = 0;
			float paceSpeedFraction = 0.0f; // level the generation was evaluated at
			std::size_t bestIndex = 0;
			float bestFitness = 0.0f;
			std::size_t bestClean = 0;		 // clean overtakes of the best network, out of `rounds`
			std::size_t populationClean = 0; // clean overtakes of the whole population
			bool improved = false;			 // best fitness so far at this level
			bool levelUp = false;
			float mutationScale = 1.0f;
			std::optional<Network> best; // set when improved
		};

		// `population` is usually the pace network and mutants of it.
		OvertakeTrainer(const Track& track, Network pace, std::vector<Network> population,
						std::uint32_t seed, float paceSpeedFraction = OvertakeCurriculum::startFraction);

		// Advance every heat by `ticks` steps; returns a report when a generation ends.
		std::optional<GenerationReport> step(float dt, int ticks = 1, bool parallel = false);

		[[nodiscard]] const std::vector<OvertakeHeat>& heats() const noexcept { return _heats; }
		[[nodiscard]] std::size_t round() const noexcept { return _round; }
		[[nodiscard]] std::size_t generation() const noexcept { return _generation; }
		[[nodiscard]] const OvertakeCurriculum& curriculum() const noexcept { return _curriculum; }
		[[nodiscard]] const Evolution& evolution() const noexcept { return _evolution; }
		[[nodiscard]] const std::vector<Network>& population() const noexcept { return _population; }

	private:
		const Track& _track;
		Network _pace;
		std::vector<Network> _population;
		std::mt19937 _generator;
		Evolution _evolution;
		OvertakeCurriculum _curriculum;
		std::vector<OvertakeScenario> _scenarios;
		std::vector<OvertakeHeat> _heats;
		std::vector<std::vector<OvertakeResult>> _results;
		std::size_t _round = 0;
		std::size_t _generation = 1;
		float _bestFitness = -std::numeric_limits<float>::infinity();

		void startRound();
		void prepareScenarios();
		GenerationReport finishGeneration();
};
