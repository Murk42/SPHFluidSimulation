#pragma once
#include "CameraControls.h"
#include "SimVisUI.h"
#include "SPH/Core/SceneBlueprint.h"
#include "SPH/Graphics/ParticleRenderer.h"
#include "SPH/OpenCL/OpenCLContext.h"
#include "SPH/ParticleBufferManagers/ParticleBufferManagerGL.h"

namespace SPH
{
	class SimulationEngine;
}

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

class SimulationVisualisationLayer : public AppLayer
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
	UI::Engine& UIEngine;

	ResourceManager resourceManager;

	Array<std::function<Handle<Simulation>()>> simulations;
	uintMem currentSimulationIndex;
	Handle<Simulation> currentSimulation;

	SPH::SceneBlueprint simulationSceneBlueprint;
	Mat4f simulationModelMatrix = Mat4f::TranslationMatrix(Vec3f(0, 0, 20));

	Graphics::OpenGL::GraphicsContext_OpenGL& graphicsContext;

	SPH::ParticleRenderer particleRenderer{ graphicsContext };
	Graphics::OpenGL::BasicIndexedMeshRenderer_OpenGL basicMeshRenderer{ graphicsContext };

	SimVisUI UIScreen{ UIEngine };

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

	SimulationVisualisationLayer(OpenCLContext& clContext, Graphics::OpenGL::RenderWindow_OpenGL& window, UI::Engine& UIEngine);
	~SimulationVisualisationLayer();

	void Update() override;
	void Render();

	Input::EventProcessedState OnEvent(const Input::GenericInputEvent& event, bool processed) override;
private:
	void LoadScene();
	void InitializeSystemAndSetAsCurrent(uintMem index);

	void WindowResized(const Window::ResizedEvent& event);
	EVENT_SUBSCRIPTION(SimulationVisualisationLayer, WindowResized, window.resizedEventDispatcher);
};