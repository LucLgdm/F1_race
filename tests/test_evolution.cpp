#include "ML/Agent.hpp"
#include "ML/Evolution.hpp"
#include "ML/Selection.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <random>
#include <vector>

namespace {
// One linear neuron whose bias identifies the network.
Network tagged(float tag) {
	return Network{std::vector<Layer>{Layer{std::vector<Neuron>{Neuron{{0.0f}, tag, Activation::Linear}}}}};
}

float tagOf(const Network& network) {
	const std::array<float, 1> zero{0.0f};
	return network.forward(zero).front();
}

std::vector<Network> population(std::size_t size) {
	std::vector<Network> result;
	for (std::size_t i = 0; i < size; ++i)
		result.push_back(tagged(static_cast<float>(i)));
	return result;
}
} // namespace

TEST_CASE("Le classement trie du meilleur au moins bon et garde l'ordre a egalite", "[evolution]") {
	const std::array<float, 5> fitness{3, 9, 1, 9, 5};
	const auto ranking = rankPopulation(fitness.size(), [&](std::size_t a, std::size_t b) {
		return fitness[a] > fitness[b];
	});
	REQUIRE(ranking == std::vector<std::size_t>{1, 3, 4, 0, 2});
}

TEST_CASE("Le classement des tours suit la meme regle que la selection", "[evolution]") {
	const std::array<AgentScore, 4> scores{{{false, 0, 900}, {true, 52, 2600}, {true, 49, 2500}, {false, 0, 1200}}};
	const auto ranking = rankPopulation(scores.size(), [&](std::size_t a, std::size_t b) {
		return isBetterScore(scores[a], scores[b]);
	});
	REQUIRE(ranking == std::vector<std::size_t>{2, 1, 3, 0});
	REQUIRE(ranking.front() == selectBestIndex(scores));
}

TEST_CASE("Les elites passent intactes a la generation suivante", "[evolution]") {
	Evolution evolution;
	std::mt19937 generator{7};
	const auto current = population(20);
	std::vector<std::size_t> ranking{5, 2, 9, 0};
	for (std::size_t i = 0; i < 20; ++i)
		if (i != 5 && i != 2 && i != 9 && i != 0)
			ranking.push_back(i);

	const auto next = evolution.nextGeneration(current, ranking, true, generator);
	REQUIRE(next.size() == 20);
	REQUIRE(tagOf(next[0]) == 5.0f);
	REQUIRE(tagOf(next[1]) == 2.0f);
	REQUIRE(tagOf(next[2]) == 9.0f);
	REQUIRE(tagOf(next[3]) == 0.0f);
}

TEST_CASE("Les parents viennent de la meilleure moitie", "[evolution]") {
	EvolutionConfig config;
	config.tiers = {{{0.0f, 0.0f}, {0.0f, 0.0f}, {0.0f, 0.0f}}}; // no mutation: children are exact copies
	Evolution evolution{config};
	std::mt19937 generator{11};
	const auto current = population(20);
	std::vector<std::size_t> ranking(20);
	for (std::size_t i = 0; i < 20; ++i)
		ranking[i] = 19 - i; // network 19 is the best

	const auto next = evolution.nextGeneration(current, ranking, true, generator);
	for (const auto& child : next)
		REQUIRE(tagOf(child) >= 10.0f);
}

TEST_CASE("Le champion global et les reseaux neufs prennent leur place", "[evolution]") {
	Evolution evolution;
	std::mt19937 generator{3};
	const auto current = population(10);
	std::vector<std::size_t> ranking{0, 1, 2, 3, 4, 5, 6, 7, 8, 9};
	const Network champion = tagged(42.0f);
	int created = 0;
	const auto next = evolution.nextGeneration(current, ranking, false, generator, &champion, [&] {
		++created;
		return tagged(-1.0f);
	});
	REQUIRE(next.size() == 10);
	REQUIRE(tagOf(next[4]) == 42.0f);
	REQUIRE(tagOf(next[5]) == -1.0f);
	REQUIRE(tagOf(next[6]) == -1.0f);
	REQUIRE(created == 2);
}

TEST_CASE("La force des mutations augmente quand rien ne progresse", "[evolution]") {
	EvolutionConfig config;
	config.patience = 2;
	Evolution evolution{config};
	std::mt19937 generator{5};
	const auto current = population(6);
	const std::vector<std::size_t> ranking{0, 1, 2, 3, 4, 5};

	(void)evolution.nextGeneration(current, ranking, false, generator);
	REQUIRE(evolution.strengthScale() == 1.0f);
	(void)evolution.nextGeneration(current, ranking, false, generator);
	REQUIRE(evolution.strengthScale() == Catch::Approx(1.5f));
	for (int i = 0; i < 20; ++i)
		(void)evolution.nextGeneration(current, ranking, false, generator);
	REQUIRE(evolution.strengthScale() == Catch::Approx(config.maxStrengthScale));
	(void)evolution.nextGeneration(current, ranking, true, generator);
	REQUIRE(evolution.strengthScale() == 1.0f);
}

TEST_CASE("L'evolution refuse un classement incoherent", "[evolution]") {
	Evolution evolution;
	std::mt19937 generator{1};
	const auto current = population(3);
	const std::vector<std::size_t> duplicate{0, 0, 1};
	const std::vector<std::size_t> shortRanking{0, 1};
	REQUIRE_THROWS_AS(evolution.nextGeneration(current, duplicate, true, generator), neuralError);
	REQUIRE_THROWS_AS(evolution.nextGeneration(current, shortRanking, true, generator), neuralError);
}

TEST_CASE("Un reseau elargi donne les memes sorties", "[evolution][network]") {
	Network small{std::vector<Layer>{Layer{3, 4, Activation::Tanh}, Layer{4, 2, Activation::Tanh}}};
	const std::array<std::size_t, 3> mapping{4, 0, 2};
	const Network wide = small.remapInputs(6, mapping);
	REQUIRE(wide.inputCount() == 6);
	const std::array<float, 3> in{0.3f, -0.7f, 0.9f};
	const std::array<float, 6> wideIn{-0.7f, 5.0f, 0.9f, -3.0f, 0.3f, 8.0f};
	const auto a = small.forward(in);
	const auto b = wide.forward(wideIn);
	for (std::size_t i = 0; i < a.size(); ++i)
		REQUIRE(b[i] == Catch::Approx(a[i]).margin(1e-6));
	const std::array<std::size_t, 3> clash{1, 1, 2};
	REQUIRE_THROWS_AS(small.remapInputs(6, clash), neuralError);
}

TEST_CASE("Un agent refuse un reseau qui ne lit pas les observations actuelles", "[evolution][agent]") {
	const Track track{800, 500, 20};
	Agent agent{track, track.startPosition()};
	REQUIRE_THROWS_AS(agent.setNetwork(Network{std::vector<Layer>{Layer{8, 3, Activation::Tanh}}}), neuralError);
	REQUIRE_NOTHROW(agent.setNetwork(Agent::makeNetwork()));
}
