#include "ML/Agent.hpp"
#include "ML/OvertakeTrainer.hpp"
#include "Parallel.hpp"
#include "Track/ChampionIO.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <string>

// Usage:
//   F1_training_benchmark champion.f1
//       time one lap time generation (20 agents), sequential then parallel
//   F1_training_benchmark champion.f1 overtake GENERATIONS [SEED]
//       run the overtaking training without a window and print each generation

namespace {
using Clock = std::chrono::steady_clock;

std::vector<Agent> makeGrid(const SavedChampion& champion) {
	std::vector<Agent> agents;
	agents.reserve(20);
	std::mt19937 generator{20261123};
	for (int i = 0; i < 20; ++i) {
		const float coordinate = -6.0f - i * 6.0f;
		const Vec2 center = champion.track.pointAt(coordinate);
		const float heading = champion.track.headingAt(coordinate);
		const float lateral = std::min(3.0f, champion.track.roadWidth() / 2 - 2.3f - 0.25f);
		if (lateral <= 0)
			throw trackError("Track too narrow for the starting grid");
		const float offset = i % 2 == 0 ? lateral : -lateral;
		agents.emplace_back(champion.track, Vec2{center.x - std::sin(heading) * offset,
												  center.y + std::cos(heading) * offset});
		agents.back().setNetwork(champion.network);
		if (i > 0)
			agents.back().mutateNetwork(i <= 6 ? 0.05f : i <= 12 ? 0.1f : 0.2f,
									   i <= 6 ? 0.03f : i <= 12 ? 0.1f : 0.3f, generator);
	}
	return agents;
}

int lapBenchmark(const SavedChampion& champion) {
	for (const bool parallel : {false, true}) {
		std::array<double, 3> times;
		for (auto& elapsed : times) {
			auto agents = makeGrid(champion);
			const auto start = Clock::now();
			// Same chunking as the accelerated mode of the application.
			bool active = true;
			for (int chunk = 0; active && chunk < 10000; ++chunk) {
				const auto run = [&](std::size_t i) {
					for (int t = 0; t < 240 && agents[i].isActive(); ++t)
						agents[i].step(1.0f / 120.0f);
				};
				if (parallel)
					parallelFor(agents.size(), run);
				else
					for (std::size_t i = 0; i < agents.size(); ++i)
						run(i);
				active = std::any_of(agents.begin(), agents.end(), [](const Agent& a) { return a.isActive(); });
			}
			elapsed = std::chrono::duration<double>(Clock::now() - start).count();
			if (active)
				return 2;
			const auto best = std::max_element(agents.begin(), agents.end(), [](const Agent& a, const Agent& b) {
				return a.bestProgress() < b.bestProgress();
			});
			std::cout << (parallel ? "parallel" : "sequential") << " seconds=" << elapsed
					  << " best_progress=" << best->bestProgress() << " laps=" << best->lapCount()
					  << " last_lap=" << best->lastLapTime() << '\n';
		}
		std::sort(times.begin(), times.end());
		std::cout << (parallel ? "parallel" : "sequential") << "_median_seconds=" << times[1] << '\n';
	}
	return 0;
}

int overtakeTraining(const SavedChampion& champion, int generations, std::uint32_t seed) {
	std::mt19937 generator{seed};
	const Evolution reference;
	std::vector<Network> population{champion.network};
	for (std::size_t i = 1; i < 20; ++i) {
		Network mutant = champion.network;
		const auto& tier = reference.config().tiers[i % reference.config().tiers.size()];
		mutant.mutate(tier.probability, tier.strength, generator);
		population.push_back(std::move(mutant));
	}
	OvertakeTrainer trainer{champion.track, champion.network, std::move(population), generator()};
	const auto start = Clock::now();
	int done = 0;
	while (done < generations) {
		const auto report = trainer.step(1.0f / 120.0f, 240, true);
		if (!report)
			continue;
		++done;
		const double elapsed = std::chrono::duration<double>(Clock::now() - start).count();
		std::cout << "generation=" << report->generation << " pace=" << report->paceSpeedFraction
				  << " best_clean=" << report->bestClean << '/' << OvertakeTrainer::rounds
				  << " population_clean=" << report->populationClean << " best_fitness=" << report->bestFitness
				  << " mutation_scale=" << report->mutationScale << (report->levelUp ? " LEVEL_UP" : "")
				  << " elapsed=" << elapsed << std::endl;
		if (report->best && report->bestClean == OvertakeTrainer::rounds) {
			const auto lap = measureSoloLapTime(champion.track, *report->best);
			std::cout << "  saved_candidate solo_lap=" << (lap ? std::to_string(*lap) : std::string{"none"})
					  << " (champion " << champion.lapTime << ")" << std::endl;
		}
	}
	std::cout << "final_pace=" << trainer.curriculum().paceSpeedFraction() << '\n';
	return 0;
}
} // namespace

int main(int argc, char** argv) try {
	if (argc != 2 && !(argc >= 4 && argc <= 5 && std::string{argv[2]} == "overtake")) {
		std::cerr << "Usage: F1_training_benchmark champion.f1 [overtake GENERATIONS [SEED]]\n";
		return 1;
	}
	std::ifstream input{argv[1]};
	const auto champion = ChampionIO::read(input);
	std::cout << std::setprecision(6);
	if (argc == 2)
		return lapBenchmark(champion);
	const auto seed = argc == 5 ? static_cast<std::uint32_t>(std::stoul(argv[4])) : 20261211u;
	return overtakeTraining(champion, std::stoi(argv[3]), seed);
} catch (const std::exception& error) {
	std::cerr << error.what() << '\n';
	return 1;
}
