#pragma once

#include <cstddef>
#include <optional>
#include <span>
#include <vector>

#include "ML/Agent.hpp"

// One overtaking exercise: the learner starts behind a pace car driven by a
// frozen network whose speed is capped. The learner must pass it cleanly.
struct OvertakeScenario {
	float startCoordinate = 0.0f;	 // learner's starting track coordinate
	float gap = 30.0f;				 // the pace car starts this far ahead, metres
	float learnerLateral = 0.0f;	 // offsets from the centreline, left positive
	float paceLateral = 0.0f;
	float paceSpeedFraction = 0.7f; // pace car speed cap, fraction of the 50 m/s top speed
};

struct OvertakeResult {
	bool overtook = false;	   // ahead by overtakeMargin for holdTime, without contact
	float overtakeTime = 0.0f; // when the learner first got ahead, seconds
	bool contact = false;
	bool crashed = false; // wall
	float progress = 0.0f;
	float timeout = 0.0f;
	// Metres the learner took back from the pace car at best, capped at the
	// starting gap + overtakeMargin. Guides the search towards the pass:
	// coming closer than a car length without contact means moving aside.
	float closing = 0.0f;

	[[nodiscard]] bool clean() const noexcept { return overtook && !contact && !crashed; }
	// Overtaking dominates; then a fast overtake, the gap taken back and the
	// distance driven. Contacts and crashes are heavily penalised.
	[[nodiscard]] float fitness() const noexcept;
};

class OvertakeHeat {
	public:
		static constexpr float overtakeMargin = 5.0f;  // metres ahead, about one car length
		static constexpr float holdTime = 2.0f;		   // seconds ahead before the pass counts
		static constexpr float timeAfterOvertake = 3.0f; // keep driving to check the car stays on track
		static constexpr float timeout = 40.0f;

		OvertakeHeat(const Track& track, const Network& learner, const Network& pace,
					 const OvertakeScenario& scenario);

		void step(float dt);
		[[nodiscard]] bool finished() const noexcept;
		[[nodiscard]] OvertakeResult result() const noexcept;

		[[nodiscard]] const Agent& learner() const noexcept { return _learner; }
		[[nodiscard]] const Agent& pace() const noexcept { return _pace; }
		// Learner race position minus pace car race position, metres.
		[[nodiscard]] float gap() const noexcept { return _learner.racePosition() - _pace.racePosition(); }

	private:
		Agent _learner;
		Agent _pace;
		float _time = 0.0f;
		float _startGap;
		float _bestGap;
		float _aheadSince = -1.0f; // < 0 while not ahead
		bool _overtook = false;
		float _overtakeTime = 0.0f;
};

// The pace car of `scenario`, alone on the track, speed cap included.
[[nodiscard]] Agent makePaceCar(const Track& track, const Network& pace, const OvertakeScenario& scenario);

// Flying lap time of `network` driving alone (its second lap, like the lap
// time records), if it gets that far. Saved with an overtaking champion.
[[nodiscard]] std::optional<float> measureSoloLapTime(const Track& track, const Network& network);

// Pace car speed schedule: the cap rises once the best learner has passed it
// cleanly in every round for `requiredStreak` generations in a row.
class OvertakeCurriculum {
	public:
		static constexpr float startFraction = 0.6f;
		static constexpr float stepFraction = 0.05f;
		static constexpr float maxFraction = 0.95f;
		static constexpr std::size_t requiredStreak = 2;

		[[nodiscard]] float paceSpeedFraction() const noexcept { return _fraction; }
		void setPaceSpeedFraction(float fraction);
		// Returns true when the level went up.
		bool update(std::span<const OvertakeResult> bestRounds) noexcept;

		// `rounds` scenarios spread around the track, with varied gaps and sides.
		[[nodiscard]] std::vector<OvertakeScenario> scenarios(const Track& track, std::size_t rounds) const;

	private:
		float _fraction = startFraction;
		std::size_t _streak = 0;
};
