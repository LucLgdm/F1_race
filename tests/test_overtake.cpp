#include "ML/Overtake.hpp"
#include "ML/OvertakeTrainer.hpp"
#include "Track/ChampionIO.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <fstream>
#include <numbers>
#include <optional>
#include <string>
#include <vector>

namespace {
// Ignores every input: constant steering 0, the given throttle, no brake.
Network constantThrottle(float throttle) {
	const std::vector<float> zeros(CarObservation::inputCount, 0.0f);
	return Network{std::vector<Layer>{Layer{std::vector<Neuron>{Neuron{zeros, 0.0f, Activation::Linear},
																Neuron{zeros, throttle, Activation::Linear},
																Neuron{zeros, 0.0f, Activation::Linear}}}}};
}

OvertakeScenario straightScenario(float learnerLateral, float paceLateral) {
	OvertakeScenario scenario;
	scenario.startCoordinate = 0.0f;
	scenario.gap = 25.0f;
	scenario.learnerLateral = learnerLateral;
	scenario.paceLateral = paceLateral;
	scenario.paceSpeedFraction = 0.3f; // 15 m/s
	return scenario;
}

OvertakeResult runHeat(OvertakeHeat& heat) {
	for (int i = 0; i < 120 * 60 && !heat.finished(); ++i)
		heat.step(1.0f / 120.0f);
	return heat.result();
}

SavedChampion repositoryChampion() {
	std::ifstream input{std::string{F1_SOURCE_DIR} + "/circuits/Le_Mans_2.f1"};
	return ChampionIO::read(input);
}
} // namespace

TEST_CASE("Une voiture qui fonce dans le lievre est penalisee", "[overtake]") {
	const Track track{2000, 500, 20};
	OvertakeHeat heat{track, constantThrottle(1.0f), constantThrottle(1.0f), straightScenario(0.0f, 0.0f)};
	const auto result = runHeat(heat);
	REQUIRE(result.contact);
	REQUIRE_FALSE(result.overtook);
	REQUIRE_FALSE(result.clean());
	REQUIRE(result.fitness() < result.progress);
}

TEST_CASE("Doubler sur l'autre file compte comme un depassement propre", "[overtake]") {
	const Track track{2000, 500, 20};
	OvertakeHeat heat{track, constantThrottle(1.0f), constantThrottle(1.0f), straightScenario(-3.0f, 3.0f)};
	const auto result = runHeat(heat);
	REQUIRE(result.overtook);
	REQUIRE(result.clean());
	REQUIRE(result.overtakeTime > 0.0f);
	REQUIRE(heat.gap() > OvertakeHeat::overtakeMargin);
	// The pace car never exceeds its cap.
	REQUIRE(heat.pace().car().speed() <= 0.3f * 50.0f + 0.1f);
	// Overtaking is worth far more than trailing behind.
	OvertakeResult trailing;
	trailing.progress = 15.0f * OvertakeHeat::timeout;
	trailing.timeout = OvertakeHeat::timeout;
	REQUIRE(result.fitness() > trailing.fitness());
}

TEST_CASE("Rester derriere sans toucher ne compte pas comme un depassement", "[overtake]") {
	const Track track{2000, 500, 20};
	OvertakeHeat heat{track, constantThrottle(0.0f), constantThrottle(1.0f), straightScenario(0.0f, 0.0f)};
	const auto result = runHeat(heat);
	REQUIRE_FALSE(result.overtook);
	REQUIRE_FALSE(result.contact);
}

TEST_CASE("Le lievre doit partir devant l'eleve", "[overtake]") {
	const Track track{2000, 500, 20};
	auto scenario = straightScenario(0.0f, 0.0f);
	scenario.gap = 3.0f;
	REQUIRE_THROWS_AS((OvertakeHeat{track, constantThrottle(1), constantThrottle(1), scenario}), neuralError);
}

TEST_CASE("Le niveau du lievre monte apres des depassements propres repetes", "[overtake]") {
	OvertakeCurriculum curriculum;
	OvertakeResult clean;
	clean.overtook = true;
	OvertakeResult failed;
	failed.overtook = true;
	failed.contact = true;
	const std::vector<OvertakeResult> allClean{clean, clean, clean};
	const std::vector<OvertakeResult> oneFailed{clean, failed, clean};

	const float start = curriculum.paceSpeedFraction();
	REQUIRE_FALSE(curriculum.update(allClean));
	REQUIRE_FALSE(curriculum.update(oneFailed)); // the streak restarts
	REQUIRE_FALSE(curriculum.update(allClean));
	REQUIRE(curriculum.update(allClean));
	REQUIRE(curriculum.paceSpeedFraction() == Catch::Approx(start + OvertakeCurriculum::stepFraction));

	for (int i = 0; i < 40; ++i)
		(void)curriculum.update(allClean);
	REQUIRE(curriculum.paceSpeedFraction() == Catch::Approx(OvertakeCurriculum::maxFraction));
}

TEST_CASE("Les manches sont reparties sur le circuit et restent sur la piste", "[overtake]") {
	const Track track{800, 500, 20};
	const OvertakeCurriculum curriculum;
	const auto scenarios = curriculum.scenarios(track, 3);
	REQUIRE(scenarios.size() == 3);
	REQUIRE(scenarios[1].startCoordinate > scenarios[0].startCoordinate + 500.0f);
	for (const auto& s : scenarios) {
		REQUIRE(s.paceSpeedFraction == curriculum.paceSpeedFraction());
		REQUIRE_NOTHROW(OvertakeHeat{track, constantThrottle(1), constantThrottle(1), s});
	}
	REQUIRE(scenarios[1].paceLateral == -scenarios[1].learnerLateral);
}

TEST_CASE("Le champion chrono retrouve son temps et ne sait pas doubler", "[overtake][champion]") {
	const SavedChampion champion = repositoryChampion();
	const auto lapTime = measureSoloLapTime(champion.track, champion.network);
	REQUIRE(lapTime.has_value());
	REQUIRE(*lapTime == Catch::Approx(champion.lapTime).margin(1.0));

	OvertakeCurriculum curriculum;
	const auto scenario = curriculum.scenarios(champion.track, 1).front();
	OvertakeHeat heat{champion.track, champion.network, champion.network, scenario};
	REQUIRE_FALSE(runHeat(heat).clean());
}

TEST_CASE("Les manches demarrent sur une portion droite", "[overtake]") {
	// Two 300 m straights joined by tight half circles: every start must face a straight.
	std::vector<TrackSegment> pieces;
	TrackSegment piece{{0, 0}, 0, 300};
	for (int side = 0; side < 2; ++side) {
		piece.rounded = false;
		piece.length = 300;
		pieces.push_back(piece);
		piece.start = Track::segmentPoint(piece, 300);
		for (int quarter = 0; quarter < 2; ++quarter) {
			piece.rounded = true;
			piece.radius = 20;
			piece.turn = -1;
			pieces.push_back(piece);
			piece.start = Track::segmentPoint(piece, Track::segmentLength(piece));
			piece.heading -= std::numbers::pi_v<float> / 2;
		}
	}
	const Track track{pieces, 12};
	REQUIRE(track.issues().empty());
	const OvertakeCurriculum curriculum;
	for (const auto& s : curriculum.scenarios(track, 3)) {
		const float h0 = track.headingAt(s.startCoordinate);
		const float h1 = track.headingAt(s.startCoordinate + 60.0f);
		REQUIRE(std::abs(std::remainder(h1 - h0, 2.0f * std::numbers::pi_v<float>)) < 0.05f);
	}
}

TEST_CASE("Une generation de depassement classe toute la population", "[overtake][trainer]") {
	const SavedChampion champion = repositoryChampion();
	std::vector<Network> population(6, champion.network);
	OvertakeTrainer trainer{champion.track, champion.network, population, 42};
	std::optional<OvertakeTrainer::GenerationReport> report;
	for (int i = 0; i < 1000 && !report; ++i)
		report = trainer.step(1.0f / 120.0f, 240, true);
	REQUIRE(report.has_value());
	REQUIRE(report->generation == 1);
	REQUIRE(report->bestIndex < population.size());
	REQUIRE(report->improved);		   // the first generation is always a reference
	REQUIRE(report->best.has_value()); // and hands its best network over for saving
	REQUIRE(trainer.generation() == 2);
	REQUIRE(trainer.round() == 0);
	REQUIRE(trainer.population().size() == population.size());
	REQUIRE(trainer.heats().size() == population.size());
}

TEST_CASE("Le mode depassement refuse une route de moins de 20 m", "[overtake][trainer]") {
	const Track narrow{800, 500, 12};
	const Network network = Agent::makeNetwork();
	REQUIRE(narrow.roadWidth() < OvertakeTrainer::minRoadWidth);
	REQUIRE_FALSE(OvertakeTrainer::roadWideEnough(narrow));
	REQUIRE_THROWS_AS((OvertakeTrainer{narrow, network, {network}, 1}), trackError);
	const std::string message = OvertakeTrainer::narrowRoadMessage(narrow);
	REQUIRE(message.find("12 m") != std::string::npos);
	REQUIRE(message.find("20 m") != std::string::npos);
	REQUIRE(message.find("Chrono") != std::string::npos);

	// The same narrow circuit stays usable for lap time training.
	Agent agent{narrow, narrow.startPosition()};
	REQUIRE_NOTHROW(agent.step(1.0f / 120.0f));
	REQUIRE(OvertakeTrainer::roadWideEnough(Track{800, 500, 20}));
}
