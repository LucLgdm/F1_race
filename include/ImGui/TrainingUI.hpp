/* ****************************************** */
/*   TrainingUI.hpp                           */
/*                                            */
/*   By: Luc <lucdemercey@gmail.com>          */
/*                                            */
/*   Created: 2026/10/21 11:29:13 by Luc      */
/*   Updated: 2026/10/21 11:29:13 by Luc      */
/* ****************************************** */

#pragma once

#include <cstddef>
#include <string>

enum class TrainingMode {
	LapTime, // solo laps, fastest lap wins
	Overtake // pass a speed-capped pace car driven by the lap time champion
};

struct TrainingSettings {
	bool paused = true;
	bool showSimulation = true;
	bool accelerated = false;
	bool trackOverview = false;
	TrainingMode mode = TrainingMode::LapTime;
};

struct TrainingStats {
	std::size_t generation = 1;
	std::size_t activeAgents = 0;
	std::size_t populationSize = 0;

	bool hasChampion = false;
	float bestLapTime = 0.0f;
	float mutationScale = 1.0f;

	// Overtake mode only.
	float paceSpeedFraction = 0.0f;
	std::size_t round = 0;
	std::size_t rounds = 0;
	std::size_t lastCleanOvertakes = 0; // best agent of the last generation, out of `rounds`
	std::size_t lastPopulationOvertakes = 0; // clean overtakes of the whole population, last generation
};


enum class ChampionLoadMode {
	ResumeTraining,
	Replay
};

struct ChampionLoadRequest {
	std::string path;
	ChampionLoadMode mode;
};