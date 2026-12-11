#include "Simulation.hpp"
#include "Track/CarSensors.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <numbers>

namespace {
OpponentState carAt(Vec2 position, float coordinate, float lateral = 0.0f, float speed = 0.0f) {
	OpponentState state;
	state.position = position;
	state.coordinate = coordinate;
	state.lateral = lateral;
	state.speed = speed;
	return state;
}
} // namespace

TEST_CASE("Un rayon touche la voiture la plus proche sur sa trajectoire", "[observation]") {
	const std::array<OpponentState, 3> cars{carAt({30, 0}, 0), carAt({12, 1}, 0), carAt({-10, 0}, 0)};
	REQUIRE(raycastCars({0, 0}, 0.0f, 40.0f, cars) == Catch::Approx(12.0f - std::sqrt(2.3f * 2.3f - 1.0f)));
	// Vers l'arriere : la voiture a -10 m.
	REQUIRE(raycastCars({0, 0}, std::numbers::pi_v<float>, 40.0f, cars) == Catch::Approx(10.0f - 2.3f));
	// Vers le haut : rien.
	REQUIRE(raycastCars({0, 0}, std::numbers::pi_v<float> / 2, 40.0f, cars) == 40.0f);
}

TEST_CASE("Un rayon qui part d'une voiture renvoie zero", "[observation]") {
	const std::array<OpponentState, 1> cars{carAt({1, 0}, 0)};
	REQUIRE(raycastCars({0, 0}, 1.0f, 40.0f, cars) == 0.0f);
}

TEST_CASE("Le voisin devant et derriere suit la piste et son bouclage", "[observation]") {
	TrackLocation here;
	here.coordinate = 5.0f;
	here.lateralDistance = 1.0f;
	const float length = 1000.0f;
	const std::array<OpponentState, 3> cars{carAt({}, 60.0f, -2.0f, 30.0f), carAt({}, 990.0f, 3.0f, 10.0f),
											carAt({}, 30.0f, 0.0f, 25.0f)};

	const auto ahead = findNeighbour(here, 20.0f, length, cars, 1.0f);
	REQUIRE(ahead.present);
	REQUIRE(ahead.gap == Catch::Approx(25.0f));
	REQUIRE(ahead.lateralOffset == Catch::Approx(-1.0f));
	REQUIRE(ahead.relativeSpeed == Catch::Approx(5.0f));

	// 990 m is 15 m behind 5 m on a 1000 m loop.
	const auto behind = findNeighbour(here, 20.0f, length, cars, -1.0f);
	REQUIRE(behind.present);
	REQUIRE(behind.gap == Catch::Approx(15.0f));
	REQUIRE(behind.lateralOffset == Catch::Approx(2.0f));
	REQUIRE(behind.relativeSpeed == Catch::Approx(-10.0f));

	REQUIRE_FALSE(findNeighbour(here, 20.0f, length, {}, 1.0f).present);
}

TEST_CASE("Sans adversaire les entrees voiture valent 'personne'", "[observation]") {
	const Track track{800, 500, 20};
	const Simulation simulation{track, track.startPosition()};
	const auto inputs = simulation.observe().normalized(Simulation::sensorRange, 50.0f);
	REQUIRE(inputs.size() == CarObservation::inputCount);
	for (std::size_t i = 5; i < 10; ++i)
		REQUIRE(inputs[i] == 1.0f); // car rays see nothing
	REQUIRE(inputs[13] == Catch::Approx(0.0f).margin(1e-5)); // centred on the road
	REQUIRE(inputs[17] == 1.0f);							  // nobody ahead
	REQUIRE(inputs[18] == 0.0f);
	REQUIRE(inputs[20] == 1.0f); // nobody behind
}

TEST_CASE("Les entrees decrivent la voiture de devant et le virage a venir", "[observation]") {
	const Track track{800, 500, 20};
	const Simulation simulation{track, track.pointAt(-6.0f)};
	// A car 20 m ahead on the centreline, slower.
	const Vec2 front = track.pointAt(14.0f);
	const std::array<OpponentState, 1> cars{carAt(front, track.locate(front).coordinate, 0.0f, 0.0f)};

	const auto observation = simulation.observe(cars);
	REQUIRE(observation.ahead.present);
	REQUIRE(observation.ahead.gap == Catch::Approx(20.0f).margin(0.01));
	REQUIRE_FALSE(observation.behind.present);
	// Forward ray (index 2) hits the car before the wall.
	REQUIRE(observation.carDistance[2] == Catch::Approx(20.0f - 2.3f).margin(0.01));
	REQUIRE(observation.carDistance[0] == Simulation::sensorRange);

	// The rectangle turns left after its straight: the 3 lookaheads see 0 or a left turn.
	for (float turn : observation.upcomingTurn)
		REQUIRE(turn >= -1e-4f);
}

TEST_CASE("Une voiture cachee derriere un mur n'est pas vue", "[observation]") {
	const Track track{800, 500, 20};
	const Simulation simulation{track, track.startPosition()};
	const auto walls = measureWallDistances(simulation.car(), track, Simulation::sensorRange);
	// Straight to the left of the car, beyond the wall.
	const Vec2 p = simulation.car().position();
	const float h = simulation.car().heading() + std::numbers::pi_v<float> / 2;
	const Vec2 hidden{p.x + std::cos(h) * (walls[0] + 5.0f), p.y + std::sin(h) * (walls[0] + 5.0f)};
	const std::array<OpponentState, 1> cars{carAt(hidden, 0.0f)};
	REQUIRE(simulation.observe(cars).carDistance[0] == Simulation::sensorRange);
}
