#include "ML/Evolution.hpp"

Evolution::Evolution(EvolutionConfig config) : _config(config) {
	if (_config.tournamentSize == 0 || _config.patience == 0 || _config.strengthGrowth < 1.0f
		|| _config.maxStrengthScale < 1.0f)
		throw neuralError("Invalid evolution configuration");
}

void Evolution::reset() noexcept {
	_strengthScale = 1.0f;
	_stagnation = 0;
}

std::vector<Network> Evolution::nextGeneration(std::span<const Network> population,
											   std::span<const std::size_t> ranking, bool improved,
											   std::mt19937& generator, const Network* extraElite,
											   const std::function<Network()>& makeRandom) {
	const std::size_t size = population.size();
	if (size == 0 || ranking.size() != size)
		throw neuralError("The ranking must order the whole population");
	std::vector<bool> seen(size, false);
	for (std::size_t index : ranking) {
		if (index >= size || seen[index])
			throw neuralError("The ranking must be a permutation of the population");
		seen[index] = true;
	}

	// Adaptive strength: widen the search while nothing improves.
	if (improved) {
		reset();
	} else if (++_stagnation >= _config.patience) {
		_strengthScale = std::min(_strengthScale * _config.strengthGrowth, _config.maxStrengthScale);
		_stagnation = 0;
	}

	std::vector<Network> next;
	next.reserve(size);

	const std::size_t elites = std::min(_config.eliteCount, size);
	for (std::size_t i = 0; i < elites; ++i)
		next.push_back(population[ranking[i]]);
	if (extraElite && next.size() < size)
		next.push_back(*extraElite);
	if (makeRandom)
		for (std::size_t i = 0; i < _config.randomCount && next.size() < size; ++i)
			next.push_back(makeRandom());

	const std::size_t parentPool = std::max<std::size_t>(1, std::max(elites, size / 2));
	std::uniform_int_distribution<std::size_t> pickRank(0, parentPool - 1);
	for (std::size_t child = 0; next.size() < size; ++child) {
		std::size_t bestRank = pickRank(generator);
		for (std::size_t round = 1; round < _config.tournamentSize; ++round)
			bestRank = std::min(bestRank, pickRank(generator));

		const MutationTier& tier = _config.tiers[child % _config.tiers.size()];
		Network offspring = population[ranking[bestRank]];
		offspring.mutate(tier.probability, std::min(1.0f, tier.strength * _strengthScale), generator);
		next.push_back(std::move(offspring));
	}
	return next;
}
