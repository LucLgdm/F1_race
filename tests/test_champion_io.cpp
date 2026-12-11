/* ****************************************** */
/*   test_champion_io.cpp                     */
/*                                            */
/*   By: Luc <lucdemercey@gmail.com>          */
/*                                            */
/*   Created: 2026/10/20 15:28:33 by Luc      */
/*   Updated: 2026/10/20 15:28:33 by Luc      */
/* ****************************************** */

#include "Track/ChampionIO.hpp"
#include "Track/CarObservation.hpp"
#include "ML/Overtake.hpp"
#include "Track/TrackIO.hpp"
#include "Exception.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

#include <array>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <locale>
#include <string>
#include <sstream>
#include <vector>

TEST_CASE("Un champion recharge conserve ses predictions et son circuit", "[champion]") {
	const Track track{800.0f, 500.0f, 20.0f};

	const Network network{
		std::vector<Layer>{
			Layer{CarObservation::inputCount, 4, Activation::Tanh},
			Layer{4, 3, Activation::Linear}
		}
	};

	std::stringstream data;

	ChampionIO::write(data, track, network, 49.7255f);

	SavedChampion loaded = ChampionIO::read(data);

	REQUIRE(loaded.lapTime == 49.7255f);
	REQUIRE(loaded.track.length() == Catch::Approx(2520.0f));

	REQUIRE(loaded.track.startPosition().x
			== track.startPosition().x);

	REQUIRE(loaded.track.startPosition().y
			== track.startPosition().y);

	std::array<std::array<float, CarObservation::inputCount>, 3> examples{};
	examples[1].fill(1.0f);
	for (std::size_t i = 0; i < CarObservation::inputCount; ++i)
		examples[2][i] = std::sin(static_cast<float>(i));

	for (const auto& inputs : examples) {
		const auto expected = network.forward(inputs);
		const auto actual = loaded.network.forward(inputs);

		REQUIRE(actual.size() == expected.size());

		for (std::size_t i = 0; i < actual.size(); ++i)
			REQUIRE(actual[i] == expected[i]);
	}
}

TEST_CASE("La lecture refuse une version inconnue", "[champion]") {
	std::stringstream data{"F1_CHAMPION 99\n"};

	REQUIRE_THROWS_AS(
		ChampionIO::read(data),
		IOError
	);
}

TEST_CASE("La lecture refuse un fichier tronque", "[champion]") {
	std::stringstream data{
		"F1_CHAMPION 1\n"
		"RECTANGLE 800 500 20\n"
	};

	REQUIRE_THROWS_AS(
		ChampionIO::read(data),
		IOError
	);
}

TEST_CASE("La sauvegarde refuse un record non positif", "[champion]") {
	const Track track{800.0f, 500.0f, 20.0f};

	const Network network{
		std::vector<Layer>{
			Layer{CarObservation::inputCount, 3, Activation::Tanh}
		}
	};

	std::stringstream data;

	REQUIRE_THROWS_AS(
		ChampionIO::write(data, track, network, 0.0f),
		IOError
	);
}

namespace {
// A version 2 file, written before the opponent observations existed.
std::string legacyChampion(const Track& track) {
	std::ostringstream text;
	text.imbue(std::locale::classic());
	text << std::setprecision(9) << "F1_CHAMPION 2\n";
	TrackIO::write(text, track);
	text << "OBSERVATIONS 1 40 50\nCONTROLS 1\nLAP_TIME 51.5\nLAYERS 2\nNEURONS 2\n";
	text << "NEURON Tanh 0.1 8 0.5 -0.25 0.75 0.3 -0.6 0.9 -0.4 0.2\n";
	text << "NEURON Tanh -0.2 8 -0.1 0.2 -0.3 0.4 -0.5 0.6 -0.7 0.8\n";
	text << "NEURONS 3\nNEURON Linear 0 2 1 0.5\nNEURON Linear 0.3 2 -1 0.25\nNEURON Linear -0.1 2 0.5 0.5\nEND\n";
	return text.str();
}
} // namespace

TEST_CASE("Un ancien champion est converti sans changer sa conduite", "[champion]") {
	const Track track{800.0f, 500.0f, 20.0f};
	const Network legacy{std::vector<Layer>{
		Layer{std::vector<Neuron>{Neuron{{0.5f, -0.25f, 0.75f, 0.3f, -0.6f, 0.9f, -0.4f, 0.2f}, 0.1f, Activation::Tanh},
								  Neuron{{-0.1f, 0.2f, -0.3f, 0.4f, -0.5f, 0.6f, -0.7f, 0.8f}, -0.2f, Activation::Tanh}}},
		Layer{std::vector<Neuron>{Neuron{{1.0f, 0.5f}, 0.0f, Activation::Linear},
								  Neuron{{-1.0f, 0.25f}, 0.3f, Activation::Linear},
								  Neuron{{0.5f, 0.5f}, -0.1f, Activation::Linear}}}}};
	std::stringstream data{legacyChampion(track)};

	const SavedChampion loaded = ChampionIO::read(data);
	REQUIRE(loaded.upgradedFromLegacy);
	REQUIRE(loaded.skill == ChampionSkill::LapTime);
	REQUIRE(loaded.lapTime == 51.5f);
	REQUIRE(loaded.network.inputCount() == CarObservation::inputCount);

	// Old inputs at their new place, every new input set to a non-zero value.
	const std::array<float, 8> oldInputs{0.2f, 0.4f, 0.8f, 0.3f, 0.1f, 0.5f, -0.6f, 0.8f};
	std::array<float, CarObservation::inputCount> newInputs{};
	newInputs.fill(0.7f);
	for (std::size_t i = 0; i < oldInputs.size(); ++i)
		newInputs[CarObservation::legacyInputIndices[i]] = oldInputs[i];

	const auto expected = legacy.forward(oldInputs);
	const auto actual = loaded.network.forward(newInputs);
	REQUIRE(actual.size() == expected.size());
	for (std::size_t i = 0; i < actual.size(); ++i)
		REQUIRE(actual[i] == Catch::Approx(expected[i]).margin(1e-6));
}

TEST_CASE("Un depasseur sauvegarde garde sa competence et son niveau", "[champion]") {
	const Track track{800.0f, 500.0f, 20.0f};
	const Network network{std::vector<Layer>{Layer{CarObservation::inputCount, 3, Activation::Tanh}}};
	std::stringstream data;
	ChampionIO::write(data, track, network, 50.25f, ChampionSkill::Overtake, 0.75f);

	const SavedChampion loaded = ChampionIO::read(data);
	REQUIRE_FALSE(loaded.upgradedFromLegacy);
	REQUIRE(loaded.skill == ChampionSkill::Overtake);
	REQUIRE(loaded.skillLevel == 0.75f);
	REQUIRE(loaded.lapTime == 50.25f);
}

TEST_CASE("La sauvegarde refuse un reseau a l'ancien format d'entrees", "[champion]") {
	const Track track{800.0f, 500.0f, 20.0f};
	const Network legacy{std::vector<Layer>{Layer{8, 3, Activation::Tanh}}};
	std::stringstream data;
	REQUIRE_THROWS_AS(ChampionIO::write(data, track, legacy, 50.0f), IOError);
}

TEST_CASE("Les champions du depot se chargent toujours", "[champion]") {
	const auto load = [](const char* name) {
		std::ifstream input{std::string{F1_SOURCE_DIR} + "/circuits/" + name};
		REQUIRE(input);
		return ChampionIO::read(input);
	};
	const SavedChampion chrono = load("Le_Mans_2.f1");
	REQUIRE(chrono.skill == ChampionSkill::LapTime);
	REQUIRE(chrono.network.inputCount() == CarObservation::inputCount);
	const SavedChampion overtaker = load("Le_Mans_2_overtake.f1");
	REQUIRE(overtaker.skill == ChampionSkill::Overtake);
	REQUIRE(overtaker.skillLevel > OvertakeCurriculum::startFraction);
	REQUIRE(overtaker.network.inputCount() == CarObservation::inputCount);
}
