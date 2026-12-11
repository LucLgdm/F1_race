#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <functional>
#include <numeric>
#include <random>
#include <span>
#include <vector>

#include "Exception.hpp"
#include "ML/Network.hpp"

struct MutationTier {
	float probability;
	float strength;
};

struct EvolutionConfig {
	std::size_t eliteCount = 4;		// best networks copied unchanged
	std::size_t tournamentSize = 3; // parents are the best of a few random picks among the top half
	std::size_t randomCount = 2;	// fresh networks, only when a random factory is given
	std::size_t patience = 5;		// generations without improvement before widening the mutations
	float strengthGrowth = 1.5f;
	float maxStrengthScale = 4.0f;
	// Offspring cycle through these tiers: fine tuning, exploration, big jumps.
	std::array<MutationTier, 3> tiers{{{0.05f, 0.03f}, {0.1f, 0.1f}, {0.2f, 0.3f}}};
};

// Population indices sorted best first. `better(a, b)` compares two indices;
// equal candidates keep their order, so the first one wins ties.
template <class Better>
[[nodiscard]] std::vector<std::size_t> rankPopulation(std::size_t size, Better better) {
	if (size == 0)
		throw neuralError("Cannot rank an empty population");
	std::vector<std::size_t> ranking(size);
	std::iota(ranking.begin(), ranking.end(), std::size_t{0});
	std::stable_sort(ranking.begin(), ranking.end(), better);
	return ranking;
}

class Evolution {
	public:
		explicit Evolution(EvolutionConfig config = {});

		// Build the next generation, of the same size as `population`.
		// `ranking`: population indices, best first. `improved`: this generation
		// beat the best result so far (resets the adaptive mutation strength).
		// `extraElite`: kept unchanged as well, e.g. the all-time champion.
		// `makeRandom`: if given, `randomCount` children are fresh networks.
		[[nodiscard]] std::vector<Network> nextGeneration(std::span<const Network> population,
														  std::span<const std::size_t> ranking, bool improved,
														  std::mt19937& generator,
														  const Network* extraElite = nullptr,
														  const std::function<Network()>& makeRandom = {});

		void reset() noexcept;
		[[nodiscard]] float strengthScale() const noexcept { return _strengthScale; }
		[[nodiscard]] std::size_t generationsWithoutImprovement() const noexcept { return _stagnation; }
		[[nodiscard]] const EvolutionConfig& config() const noexcept { return _config; }

	private:
		EvolutionConfig _config;
		float _strengthScale = 1.0f;
		std::size_t _stagnation = 0;
};
