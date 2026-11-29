#pragma once
#include "pch.h"
#include "Scenes/Scene.h"
#include "CameraControls.h"
#include "SimVisUI.h"
#include "SPH/OpenCL/OpenCLContext.h"
#include "SPH/Graphics/ParticleRenderer.h"
#include "SPH/Core/SceneBlueprint.h"

class Simulation
{
public:
	virtual ~Simulation() {}

	virtual SPH::SimulationEngine& GetSimulationEngine() = 0;
	virtual SPH::ParticleBufferManager& GetDynamicParticlesBufferManager() = 0;
	virtual SPH::ParticleBufferManager& GetStaticParticlesBufferManager() = 0;

	virtual void Update(float dt, uintMem simulationSteps) = 0;
	virtual void Render(const Graphics::RenderContext& renderContext, const Mat4f& modelMatrix) = 0;
};

class SimulationVisualizationScene :
	public SceneBlueprint
{
public:
	struct SimulationData
	{
		SPH::SimulationEngine& system;
		SPH::ParticleBufferManagerGL& dynamicParticlesBufferManager;
		SPH::ParticleBufferManagerGL& staticParticlesBufferManager;
	};

	OpenCLContext& clContext;
	cl_command_queue clCommandQueue;
	Graphics::OpenGL::RenderWindow_OpenGL& window;

	ResourceManager resourceManager;

	Array<std::function<Handle<Simulation>()>> simulations;
	uintMem currentSimulationIndex;
	Handle<Simulation> currentSimulation;

	SPH::SceneBlueprint simulationSceneBlueprint;
	Mat4f simulationModelMatrix = Mat4f::TranslationMatrix(Vec3f(0, 0, 20));

	Graphics::OpenGL::GraphicsContext_OpenGL& graphicsContext;

	SPH::ParticleRenderer particleRenderer{ graphicsContext };
	Graphics::OpenGL::BasicIndexedMeshRenderer_OpenGL basicMeshRenderer{ graphicsContext };

	UI::Engine UIEngine{ window };
	SimVisUI UIScreen{ UIEngine, *this };

	CameraControls cameraControls;

	bool runSimulation = false;
	bool stepSimulation = false;

	Vec3f imagingCameraPos;
	Vec2f imagingCameraAngles;

	ColorRGBAf clearColor = 0x000000ff_rgba;

	Stopwatch frameStopwatch;
	Stopwatch FPSStopwatch;
	uint FPSCount = 0;
	uint FPS;
	bool imagingMode = false;

	SimulationVisualizationScene(OpenCLContext& clContext, cl_command_queue clCommandQueue, Graphics::OpenGL::RenderWindow_OpenGL& window);
	~SimulationVisualizationScene();

	void LoadScene();

	void Update() override;
	void Render() override;
	void OnEvent(const Input::GenericInputEvent& event) override;

	void WindowResized(const Window::ResizedEvent& event);
	EVENT_SUBSCRIPTION(SimulationVisualizationScene, WindowResized, window.resizedEventDispatcher);

	void InitializeSystemAndSetAsCurrent(uintMem index);
};