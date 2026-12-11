/* ****************************************** */
/*   Application.hpp                         */
/*                                            */
/*   By: Luc <lucdemercey@gmail.com>          */
/*                                            */
/*   Created: 2026/10/05 15:54:07 by Luc      */
/*   Updated: 2026/10/05 15:54:07 by Luc      */
/* ****************************************** */

#pragma once

#define GLFW_INCLUDE_NONE
#include <glad/glad.h>
#include <GLFW/glfw3.h>

#include <iostream>
#include <algorithm>
#include <limits>
#include <optional>
#include <filesystem>
#include <fstream>
#include <chrono>
#include <utility>

#include "Exception.hpp"
#include "Renderer.hpp"
#include "ML/Agent.hpp"
#include "ML/Selection.hpp"
#include "ML/Evolution.hpp"
#include "ML/OvertakeTrainer.hpp"
#include "Track/ChampionIO.hpp"
#include "ImGui/ImGuiLayer.hpp"
#include "Track/TrackEditor.hpp"
#include "Track/TrackIO.hpp"

const int HEIGHT = 1200;
const int WIDTH = 1600;

class Application {
	public:
		Application();
		~Application();

		void init();
		void run();
		void handleKey(CarControls&);

		// Advance every agent (or overtaking heat) by `ticks` steps of `dt`,
		// optionally on several threads, then close the generation if it is over.
		void stepTraining(float dt, int ticks = 1, bool parallel = false);

	private:
		GLFWwindow* _window = nullptr;
		
		Renderer _renderer;
		TrackEditor _editor;
		bool _editing = true;
		std::optional<Simulation> _manual;
		std::string _activeTrackFile = "circuits/nouveau_circuit.track";
		bool _showSensors = true;
		bool _rendererReady = false;

		Track _track{800.0f, 500.0f, 20.0f};
		std::vector<Agent> _agents;
		std::optional<std::size_t> _followedAgent;
		bool _generationEvaluated = false;
		std::mt19937 _generator{std::random_device{}()};
		std::size_t _generation = 1;

		static constexpr std::size_t populationSize = 20;

		// Networks of the current generation, one per agent (or heat).
		std::vector<Network> _population;
		Evolution _evolution;

		// Optional is a Network which doen't exist yet
		std::optional<Network> _bestNetwork;
		float _bestLapTime = std::numeric_limits<float>::infinity();
		float _bestProgress = 0.0f; // best unfinished trial, before the first lap

		// Overtake training: each learner races its own pace car (see OvertakeTrainer).
		TrainingMode _mode = TrainingMode::LapTime;
		std::optional<OvertakeTrainer> _overtake;
		std::optional<OvertakeTrainer::GenerationReport> _lastOvertakeReport;

		ImGuiLayer _imGuiLayer;
		TrainingSettings _trainingSettings;
		bool _replayChampion = false;
		std::string _championFile = "circuits/rectangle.f1";

		void resetPopulation(const Network* network = nullptr, bool replay = false);
		void useEditorTrack(TrackEditorRequest request);
		void initGLFW();
		void initOpenGL();
		void seedPopulation(const Network* seed);
		void finishLapGeneration();
		void setTrainingMode(TrainingMode mode, float paceSpeedFraction = OvertakeCurriculum::startFraction);
		void reportOvertakeGeneration(OvertakeTrainer::GenerationReport report);
		[[nodiscard]] std::string overtakeChampionFile() const;
		void loadChampion(const ChampionLoadRequest& request);
};