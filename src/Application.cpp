/* ****************************************** */
/*   Application.cpp                          */
/*                                            */
/*   By: Luc <lucdemercey@gmail.com>          */
/*                                            */
/*   Created: 2026/10/05 15:52:23 by Luc      */
/*   Updated: 2026/10/05 15:52:23 by Luc      */
/* ****************************************** */

#include "Application.hpp"
#include "CameraView.hpp"
#include "TrainingCamera.hpp"
#include "Parallel.hpp"
#include <cmath>
#include <functional>
#include <sstream>

Application::Application() {}

Application::~Application() {
	_imGuiLayer.shutdown();
	if (_rendererReady)
		_renderer.shutdown();
	if (_window)
		glfwDestroyWindow(_window);
	glfwTerminate();
}

void Application::init() {
	initGLFW();	  // Create the window
	initOpenGL(); // Configure OpenGl global

	_renderer.initialize(); // Initialize the renderer
	_rendererReady = true;

	resetPopulation();

	_imGuiLayer.init(_window, WIDTH, HEIGHT);
}

void Application::run() {
	constexpr double fixedDt = 1.0 / 120.0;
	double lastTime = glfwGetTime(), accumulator = 0.0;
	bool previousFastTraining = false;
	while (!glfwWindowShouldClose(_window)) {
		glfwPollEvents();
		_imGuiLayer.beginFrame();
		float cameraPanelRight = 0.0f;
		if (_editing) {
			_editor.render();
			if (auto request = _editor.takeRequest()) {
				try {
					useEditorTrack(std::move(*request));
				} catch (const std::exception& e) {
					_editor.setError(e.what());
				}
			}
		} else if (_manual) {
			ImGui::SetNextWindowPos(ImVec2(0, 0), ImGuiCond_Always);
			ImGui::Begin("Conduite");
			if (ImGui::Button("Retour a l'editeur"))
				_editing = true;
			ImGui::SameLine();
			if (ImGui::Button("Replacer (R)"))
				_manual->reset();
			ImGui::TextUnformatted("Fleches / ZQSD / WASD pour conduire");
			ImGui::Checkbox("Afficher les capteurs", &_showSensors);
			ImGui::Checkbox("Vue de tout le circuit", &_trainingSettings.trackOverview);
			ImGui::Text("Vitesse : %.1f km/h", _manual->car().speed() * 3.6f);
			const auto& location = _manual->location();
			ImGui::Text("Piece %d | local %.2f m | lateral %.2f m", static_cast<int>(location.segment + 1),
						location.localDistance, location.lateralDistance);
			ImGui::Text("Progression %.1f / %.1f m", location.coordinate, _track.length());
			ImGui::Text("Tours %d | dernier %.3f s", static_cast<int>(_manual->lapCount()),
						_manual->lastLapTime());
			cameraPanelRight = ImGui::GetWindowPos().x + ImGui::GetWindowSize().x;
			ImGui::End();
		} else {
			TrainingStats stats;
			stats.generation = _generation;
			stats.hasChampion = _bestNetwork.has_value();
			stats.bestLapTime = stats.hasChampion ? _bestLapTime : 0;
			stats.mutationScale = _evolution.strengthScale();
			if (_overtake) {
				const auto& heats = _overtake->heats();
				stats.mutationScale = _overtake->evolution().strengthScale();
				stats.populationSize = heats.size();
				stats.activeAgents = static_cast<std::size_t>(std::count_if(
					heats.begin(), heats.end(), [](const OvertakeHeat& h) { return !h.finished(); }));
				stats.paceSpeedFraction = _overtake->curriculum().paceSpeedFraction();
				stats.round = _overtake->round();
				stats.rounds = OvertakeTrainer::rounds;
				if (_lastOvertakeReport) {
					stats.lastCleanOvertakes = _lastOvertakeReport->bestClean;
					stats.lastPopulationOvertakes = _lastOvertakeReport->populationClean;
				}
			} else {
				stats.populationSize = _agents.size();
				stats.activeAgents = static_cast<std::size_t>(
					std::count_if(_agents.begin(), _agents.end(), [](const Agent& a) { return a.isActive(); }));
			}
			_imGuiLayer.render(_trainingSettings, stats);
			if (_trainingSettings.mode != _mode) {
				try {
					setTrainingMode(_trainingSettings.mode);
					_imGuiLayer.setError("");
				} catch (const std::exception& e) {
					_trainingSettings.mode = _mode;
					_imGuiLayer.setError(e.what());
				}
				accumulator = 0;
			}
			cameraPanelRight = _imGuiLayer.panelRight();
			if (_imGuiLayer.takeEditorRequest()) {
				_editor.setTrack(_track, _activeTrackFile);
				_editing = true;
			}
			if (const auto request = _imGuiLayer.takeLoadRequest()) {
				try {
					loadChampion(*request);
					_imGuiLayer.setError("");
				} catch (const std::exception& e) {
					_trainingSettings.paused = true;
					_imGuiLayer.setError(e.what());
				}
				accumulator = 0;
			}
		}

		const bool acceleratedTraining = !_editing && !_manual && _trainingSettings.accelerated;

		const bool fastTraining = acceleratedTraining && !_trainingSettings.paused;

		if (fastTraining != previousFastTraining) {
			// Aucune attente de rafraîchissement pendant l'entraînement.
			glfwSwapInterval(fastTraining ? 0 : 1);

			accumulator = 0.0;
			lastTime = glfwGetTime();
			previousFastTraining = fastTraining;
		}

		const double now = glfwGetTime();
		const double frameDt = std::clamp(now - lastTime, 0.0, 0.25);
		lastTime = now;
		CarControls controls{};
		handleKey(controls);
		if (_manual && !_editing && !ImGui::GetIO().WantCaptureKeyboard && ImGui::IsKeyPressed(ImGuiKey_R))
			_manual->reset();
		if (_editing || (!_manual && _trainingSettings.paused))
			accumulator = 0;
		// else if (!_manual && _trainingSettings.accelerated) {
		// 	accumulator = 0;
		// 	const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds{8};
		// 	try {
		// 		do {
		// 			stepTraining(static_cast<float>(fixedDt));
		// 		} while (std::chrono::steady_clock::now() < deadline);
		// 	} catch (const std::exception& e) {
		// 		_trainingSettings.paused = true;
		// 		_imGuiLayer.setError(e.what());
		// 	}
		// } 
		else if (fastTraining) {
			accumulator = 0.0;

			using Clock = std::chrono::steady_clock;
			const auto deadline =
				Clock::now() + std::chrono::milliseconds{100};

			try {
				// Two simulated seconds per chunk, spread over the CPU cores.
				do {
					stepTraining(static_cast<float>(fixedDt), 240, true);
				} while (Clock::now() < deadline);
			} catch (const std::exception& e) {
				_trainingSettings.paused = true;
				_imGuiLayer.setError(e.what());
			}
		}else {
			accumulator += frameDt;
			try {
				while (accumulator >= fixedDt) {
					if (_manual)
						(void)_manual->step(controls, static_cast<float>(fixedDt));
					else
						stepTraining(static_cast<float>(fixedDt));
					accumulator -= fixedDt;
				}
			} catch (const std::exception& e) {
				accumulator = 0;
				_trainingSettings.paused = true;
				_imGuiLayer.setError(e.what());
			}
		}
		int width = 0, height = 0;
		glfwGetFramebufferSize(_window, &width, &height);
		glViewport(0, 0, width, height);
		glClearColor(0.1f, 0.16f, 0.12f, 1);
		glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
		if (!_editing && !acceleratedTraining && width > 0 && height > 0) {
			const auto beginCameraFrame = [&](Vec2 followedPosition) {
				CameraView view{followedPosition, 30.0f};
				int viewportLeft = 0;
				if (_trainingSettings.trackOverview) {
					// ImGui uses logical pixels, OpenGL uses framebuffer pixels (HiDPI).
					const float displayWidth = ImGui::GetIO().DisplaySize.x;
					const float scale = displayWidth > 0 ? width / displayWidth : 1.0f;
					viewportLeft = std::clamp(
						static_cast<int>(std::ceil(cameraPanelRight * scale)), 0, width - 1);
					view = fitTrackView(_track, width - viewportLeft, height, TrackScenery::viewPadding);
				}
				_renderer.beginFrame(view.position, width, height, view.halfHeight, viewportLeft);
			};
			if (_manual) {
				beginCameraFrame(_manual->car().position());
				_renderer.drawTrack(_track);
				_renderer.drawCar(_manual->car());
				if (_showSensors)
					_renderer.drawSensors(_manual->car(), _track);
			} else if (_trainingSettings.showSimulation && _overtake && !_overtake->heats().empty()) {
				// Identical scenarios: every learner (red) chases the same pace car (blue).
				const auto& heats = _overtake->heats();
				beginCameraFrame(heats.front().pace().car().position());
				_renderer.drawTrack(_track);
				for (const auto& heat : heats)
					_renderer.drawCar(heat.pace().car(), 0.2f, 0.5f, 1.0f);
				for (const auto& heat : heats)
					if (!heat.finished())
						_renderer.drawCar(heat.learner().car());
			} else if (_trainingSettings.showSimulation && !_agents.empty()) {
				_followedAgent = selectTrainingCameraTarget(_agents, _followedAgent);
				beginCameraFrame(_agents[*_followedAgent].car().position());
				_renderer.drawTrack(_track);
				for (const auto& agent : _agents)
					_renderer.drawCar(agent.car());
			}
		}
		_imGuiLayer.endFrame();
		glfwSwapBuffers(_window);
	}
}

void Application::seedPopulation(const Network* seed) {
	_population.clear();
	_population.reserve(populationSize);
	if (!seed) {
		for (std::size_t i = 0; i < populationSize; ++i)
			_population.push_back(Agent::makeNetwork());
		return;
	}
	// The seed itself, then mutants spread over the evolution tiers.
	_population.push_back(*seed);
	const auto& tiers = _evolution.config().tiers;
	for (std::size_t i = 1; i < populationSize; ++i) {
		Network mutant = *seed;
		const MutationTier& tier = tiers[i % tiers.size()];
		mutant.mutate(tier.probability, tier.strength, _generator);
		_population.push_back(std::move(mutant));
	}
}

void Application::resetPopulation(const Network* network, bool replay) {
	constexpr float distanceBeforeLine = 6.0f;
	constexpr float stagger = 6.0f;
	constexpr float carRadius = 2.3f;

	if (!replay)
		seedPopulation(network);
	const std::size_t count = replay ? 1 : _population.size();

	// Jusqu'à 3 m de chaque côté, en conservant une marge au bord.
	const float lateralOffset = replay ? 0.0f : std::min(
		3.0f, _track.roadWidth() / 2.0f - carRadius - 0.25f);

	if (!replay && lateralOffset <= 0.0f)
		throw trackError("Track is too narrow for two starting columns");

	_followedAgent.reset();
	_overtake.reset();
	_agents.clear();
	_agents.reserve(count);

	for (std::size_t i = 0; i < count; ++i) {
		float coordinate = -distanceBeforeLine - static_cast<float>(i) * stagger;

		const Vec2 center = _track.pointAt(coordinate);
		const float heading = _track.headingAt(coordinate);

		// Indices pairs à gauche, indices impairs à droite.
		const float side = (i % 2 == 0) ? 1.0f : -1.0f;
		const float offset = side * lateralOffset;

		// La normale gauche à la piste vaut (-sin(angle), cos(angle)).
		Vec2 start{center.x - std::sin(heading) * offset, center.y + std::cos(heading) * offset};

		if (!_track.canDrive(start, carRadius)) {
			if (replay) {
				start = _track.startPosition();
				coordinate = 0.0f;
			} else
				throw trackError("Starting grid extends outside the track");
		}

		_agents.emplace_back(_track, start, coordinate);

		if (replay && network)
			_agents.back().setNetwork(*network);
		else if (!replay)
			_agents.back().setNetwork(_population[i]);
	}
	_generationEvaluated = false;
}

void Application::useEditorTrack(TrackEditorRequest request) {
	const auto name = std::filesystem::path(request.path).stem().string();
	if (name.empty() || name == "." || name == ".." ||
		name.find_first_of("/\\:*?\"<>|") != std::string::npos ||
		std::filesystem::path(request.path).parent_path() != std::filesystem::path("circuits"))
		throw IOError("Choisis un nom de circuit simple, sans chemin.");
	if (!request.track.issues().empty())
		throw trackError("The track is not playable");
	_followedAgent.reset();
	_agents.clear();
	_manual.reset();
	_track = std::move(request.track);
	_renderer.invalidateTrack();
	_activeTrackFile = request.path;
	_bestNetwork.reset();
	_bestLapTime = std::numeric_limits<float>::infinity();
	_replayChampion = false;
	_generation = 1;
	_bestProgress = 0.0f;
	_evolution.reset();
	_mode = TrainingMode::LapTime;
	_trainingSettings.mode = TrainingMode::LapTime;
	_overtake.reset();
	if (request.manual)
		_manual.emplace(_track, _track.startPosition());
	else {
		// Keep records for another geometry intact. Reuse a matching champion
		// only when its serialized track is exactly the currently edited one.
		std::filesystem::path path = request.path;
		path.replace_extension(".f1");
		const auto stem = path.stem().string();
		int suffix = 1;
		while (std::filesystem::exists(path)) {
			try {
				std::ifstream input{path};
				auto saved = ChampionIO::read(input);
				std::ostringstream a, b;
				TrackIO::write(a, _track);
				TrackIO::write(b, saved.track);
				if (a.str() == b.str()) {
					_bestNetwork = std::move(saved.network);
					_bestLapTime = saved.lapTime;
					break;
				}
			} catch (const std::exception&) { /* preserve unreadable files too */
			}
			path = std::filesystem::path(request.path).parent_path() /
				   (stem + "_" + std::to_string(++suffix) + ".f1");
		}
		_championFile = path.string();
		resetPopulation(_bestNetwork ? &*_bestNetwork : nullptr);
	}
	_trainingSettings.paused = true;
	_trainingSettings.showSimulation = true;
	_trainingSettings.accelerated = false;
	_imGuiLayer.setChampionPath(_championFile);
	_imGuiLayer.setError("");
	_editing = false;
}

void Application::stepTraining(float dt, int ticks, bool parallel) {
	if (_overtake) {
		if (auto report = _overtake->step(dt, ticks, parallel))
			reportOvertakeGeneration(std::move(*report));
		return;
	}

	// Lap time agents never interact, so each one can run on its own thread.
	const auto run = [&](std::size_t i) {
		for (int t = 0; t < ticks && _agents[i].isActive(); ++t)
			_agents[i].step(dt);
	};
	if (parallel)
		parallelFor(_agents.size(), run);
	else
		for (std::size_t i = 0; i < _agents.size(); ++i)
			run(i);

	if (_replayChampion)
		return;

	if (!_generationEvaluated && !_agents.empty()
		&& std::none_of(_agents.begin(), _agents.end(), [](const Agent& agent) { return agent.isActive(); })) {
		_generationEvaluated = true;
		finishLapGeneration();
	}
}

void Application::finishLapGeneration() {
	std::vector<AgentScore> scores;
	scores.reserve(_agents.size());
	for (const Agent& agent : _agents)
		scores.push_back(AgentScore{agent.lapCount() > 0, agent.lastLapTime(), agent.bestProgress()});

	const auto ranking = rankPopulation(scores.size(), [&](std::size_t a, std::size_t b) {
		return isBetterScore(scores[a], scores[b]);
	});
	const std::size_t bestIndex = ranking.front();
	const Agent& best = _agents[bestIndex];
	const AgentScore& result = scores[bestIndex];

	bool improved = false;
	if (result.completedLap && result.lapTime < _bestLapTime) {
		std::ostringstream output;
		ChampionIO::write(output, _track, best.network(), result.lapTime);
		TrackIO::saveText(_championFile, output.str());
		_bestLapTime = result.lapTime;
		_bestNetwork = best.network();
		improved = true;
		std::cout << "Nouveau record sauvegarde: " << _bestLapTime << " s" << std::endl;
	} else if (!_bestNetwork && result.progress > _bestProgress) {
		_bestProgress = result.progress;
		improved = true;
	}

	std::cout << "Generation " << _generation << " | Meilleur agent : " << bestIndex;
	if (result.completedLap)
		std::cout << " | Tour termine en " << result.lapTime << " s";
	else
		std::cout << " | Progression : " << result.progress << " m";
	if (_bestNetwork.has_value())
		std::cout << " | Record global : " << _bestLapTime << " s";
	std::cout << " | Mutations x" << _evolution.strengthScale() << std::endl;

	std::vector<Network> current;
	current.reserve(_agents.size());
	for (const Agent& agent : _agents)
		current.push_back(agent.network());

	// Keep the all-time champion unless this generation's best already matches it.
	const bool bestIsChampion = result.completedLap && result.lapTime <= _bestLapTime;
	const Network* champion = _bestNetwork && !bestIsChampion ? &*_bestNetwork : nullptr;
	// Fresh random networks only while nobody has completed a lap.
	std::function<Network()> makeRandom;
	if (!_bestNetwork)
		makeRandom = [] { return Agent::makeNetwork(); };
	_population = _evolution.nextGeneration(current, ranking, improved, _generator, champion, makeRandom);

	for (std::size_t i = 0; i < _agents.size(); ++i) {
		_agents[i].setNetwork(_population[i]);
		_agents[i].reset();
	}
	_followedAgent.reset();
	++_generation;
	_generationEvaluated = false;
}

void Application::setTrainingMode(TrainingMode mode, float paceSpeedFraction) {
	// Checked first: a refused switch leaves the current training untouched.
	if (mode == TrainingMode::Overtake && !OvertakeTrainer::roadWideEnough(_track))
		throw trackError(OvertakeTrainer::narrowRoadMessage(_track));
	_evolution.reset();
	_generation = 1;
	_replayChampion = false;
	_followedAgent.reset();
	_lastOvertakeReport.reset();
	if (mode == TrainingMode::Overtake) {
		if (!_bestNetwork)
			throw neuralError("Il faut d'abord un champion : entraine en mode Chrono jusqu'a un tour complet, "
							  "ou charge un fichier .f1.");
		// The lap time champion drives the pace car and seeds the learners.
		seedPopulation(&*_bestNetwork);
		_agents.clear();
		_overtake.emplace(_track, *_bestNetwork, std::move(_population), _generator(), paceSpeedFraction);
		_population.clear();
	} else {
		_overtake.reset();
		resetPopulation(_bestNetwork ? &*_bestNetwork : nullptr);
	}
	_mode = mode;
	_trainingSettings.mode = _mode;
	_trainingSettings.paused = true;
}

void Application::reportOvertakeGeneration(OvertakeTrainer::GenerationReport report) {
	std::cout << "Generation " << report.generation << " | Depassement | Lievre "
			  << report.paceSpeedFraction * 100.0f << " % | Meilleur agent : " << report.bestIndex << " | "
			  << report.bestClean << "/" << OvertakeTrainer::rounds << " propres | Population : "
			  << report.populationClean << " | Score " << report.bestFitness << " | Mutations x"
			  << report.mutationScale << std::endl;

	// Save a clean overtaker that still completes laps on its own.
	if (report.best && report.bestClean == OvertakeTrainer::rounds) {
		if (const auto lapTime = measureSoloLapTime(_track, *report.best)) {
			std::ostringstream output;
			ChampionIO::write(output, _track, *report.best, *lapTime, ChampionSkill::Overtake,
							  report.paceSpeedFraction);
			TrackIO::saveText(overtakeChampionFile(), output.str());
			std::cout << "Depasseur sauvegarde (" << overtakeChampionFile() << ", tour lance seul " << *lapTime
					  << " s)" << std::endl;
		}
	}
	if (report.levelUp)
		std::cout << "Niveau suivant : lievre a " << _overtake->curriculum().paceSpeedFraction() * 100.0f << " %"
				  << std::endl;
	_generation = _overtake->generation();
	report.best.reset();
	_lastOvertakeReport = std::move(report);
}

std::string Application::overtakeChampionFile() const {
	std::filesystem::path path = _championFile;
	return (path.parent_path() / (path.stem().string() + "_overtake.f1")).string();
}

/*******************************
 * Tools
 ******************************/

void Application::handleKey(CarControls& controls) {
	if (ImGui::GetIO().WantCaptureKeyboard)
		return;
	if (glfwGetKey(_window, GLFW_KEY_ESCAPE) == GLFW_PRESS && !_editing) {
		_editor.setTrack(_track, _activeTrackFile);
		_editing = true;
	}
	const auto pressed = [&](int key) { return glfwGetKey(_window, key) == GLFW_PRESS; };
	if (pressed(GLFW_KEY_W) || pressed(GLFW_KEY_Z) || pressed(GLFW_KEY_UP))
		controls.throttle = 1;
	if (pressed(GLFW_KEY_S) || pressed(GLFW_KEY_DOWN))
		controls.brake = 1;
	const bool left = pressed(GLFW_KEY_A) || pressed(GLFW_KEY_Q) || pressed(GLFW_KEY_LEFT);
	const bool right = pressed(GLFW_KEY_D) || pressed(GLFW_KEY_RIGHT);
	controls.steering = static_cast<float>(right) - static_cast<float>(left);
}

void Application::loadChampion(const ChampionLoadRequest& request) {
	std::ifstream input{request.path, std::ios::binary};
	if (!input)
		throw IOError("Cannont open champion file");

	SavedChampion saved = ChampionIO::read(input);

	_followedAgent.reset();
	_agents.clear();
	_track = std::move(saved.track);
	_renderer.invalidateTrack();
	_bestNetwork = std::move(saved.network);
	_bestLapTime = saved.lapTime;
	_championFile = request.path;
	_replayChampion = request.mode == ChampionLoadMode::Replay;
	_activeTrackFile = std::filesystem::path(request.path).replace_extension(".track").string();
	_bestProgress = 0.0f;
	_evolution.reset();
	_generation = 1;
	if (saved.upgradedFromLegacy)
		std::cout << "Ancien champion converti (nouvelles entrees a zero)" << std::endl;

	if (!_replayChampion && _trainingSettings.mode == TrainingMode::Overtake
		&& !OvertakeTrainer::roadWideEnough(_track)) {
		// Keep the loaded champion usable in lap time mode, then explain the refusal.
		_mode = TrainingMode::LapTime;
		_trainingSettings.mode = TrainingMode::LapTime;
		_overtake.reset();
		resetPopulation(&*_bestNetwork);
		_trainingSettings.paused = true;
		throw trackError(OvertakeTrainer::narrowRoadMessage(_track));
	}
	if (!_replayChampion && _trainingSettings.mode == TrainingMode::Overtake) {
		// Resume an overtaker at the level it had reached.
		const bool overtaker = saved.skill == ChampionSkill::Overtake && saved.skillLevel > 0.0f
							   && saved.skillLevel <= 1.0f;
		setTrainingMode(TrainingMode::Overtake,
						overtaker ? saved.skillLevel : OvertakeCurriculum::startFraction);
	} else {
		_mode = TrainingMode::LapTime;
		_trainingSettings.mode = TrainingMode::LapTime;
		_overtake.reset();
		resetPopulation(&*_bestNetwork, _replayChampion);
	}

	_trainingSettings.paused = true;
	_trainingSettings.showSimulation = true;
	if (_replayChampion)
		_trainingSettings.accelerated = false;
}

/*******************************
 * Initialisation
 ******************************/

void Application::initGLFW() {
	glfwSetErrorCallback([](int code, const char* description) {
		std::cerr << "GLFW " << code << ": " << description << '\n';
	});
	if (!glfwInit())
		throw glfwError("GLFW initialization failed");

	glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
	glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 1);
	glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);

	_window = glfwCreateWindow(WIDTH, HEIGHT, "F1 race", nullptr, nullptr);
	if (!_window)
		throw glfwError("Window creation failed");

	glfwMakeContextCurrent(_window);
	glfwSwapInterval(1);
}

void Application::initOpenGL() {
	// Charger les fonctions OpenGL avec Glad
	if (!gladLoadGLLoader((GLADloadproc)glfwGetProcAddress))
		throw openGlError("Failed to initialize GLAD");

	// Configuration OpenGL
	glViewport(0, 0, WIDTH, HEIGHT);
	glClearColor(0.1f, 0.1f, 0.1f, 1.0f);
	glDisable(GL_DEPTH_TEST);

	glCullFace(GL_BACK);
	glFrontFace(GL_CCW);
}
