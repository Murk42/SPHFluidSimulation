#include "pch.h"
#include "SimulationVisualisationLayer.h"

#include "SPH/ParticleBufferManagers/RenderableCPUParticleBufferManager.h"
#include "SPH/ParticleBufferManagers/RenderableGPUParticleBufferManager.h"
#include "SPH/SimulationEngines/SimulationEngineCPU.h"
#include "SPH/SimulationEngines/SimulationEngineGPU.h"

class CPUSimulation : public Simulation
{
public:
	SPH::ParticleRenderer& particleRenderer;

	SPH::RenderableCPUParticleBufferManager dynamicParticleBufferManager;
	SPH::RenderableCPUParticleBufferManager staticParticleBufferManager;
	SPH::SimulationEngineCPU engine;

	SPH::ParticleBufferManagerRenderCache dynamicParticlesRenderCache;
	SPH::ParticleBufferManagerRenderCache staticParticlesRenderCache;

	CPUSimulation(SPH::ParticleRenderer& particleRenderer, SPH::SceneBlueprint& simulationSceneBlueprint)
		: particleRenderer(particleRenderer), engine(std::thread::hardware_concurrency())
	{
		engine.Initialize(simulationSceneBlueprint, dynamicParticleBufferManager, staticParticleBufferManager);
		dynamicParticlesRenderCache.SetParticleBufferManagerRenderData(dynamicParticleBufferManager);
		staticParticlesRenderCache.SetParticleBufferManagerRenderData(staticParticleBufferManager);
	}
	~CPUSimulation()
	{

	}

	SPH::SimulationEngine& GetSimulationEngine() override
	{
		return engine;
	}
	SPH::ParticleBufferManager& GetDynamicParticlesBufferManager() override
	{
		return dynamicParticleBufferManager;
	}
	SPH::ParticleBufferManager& GetStaticParticlesBufferManager() override
	{
		return staticParticleBufferManager;
	}
	void Simulation::Update(float dt, uintMem simulationSteps) override
	{
		engine.Update(dt, simulationSteps);
	}
	void Render(const Graphics::RenderContext& renderContext, const Mat4f& modelMatrix) override
	{
		dynamicParticleBufferManager.PrepareForRendering();
		staticParticleBufferManager.PrepareForRendering();

		particleRenderer.StartRender(renderContext);
		particleRenderer.Render(dynamicParticlesRenderCache, modelMatrix, 0xffffffff_rgba, 0.1f);
		particleRenderer.Render(staticParticlesRenderCache, modelMatrix, 0xff0000ff_rgba, 0.03f);
		particleRenderer.EndRender(renderContext);
	}
};

class GPUSimulation : public Simulation
{
public:
	SPH::ParticleRenderer& particleRenderer;

	SPH::RenderableGPUParticleBufferManagerWithoutCLGLInterop dynamicParticleBufferManager;
	SPH::RenderableGPUParticleBufferManagerWithoutCLGLInterop staticParticleBufferManager;
	SPH::SimulationEngineGPU engine;

	SPH::ParticleBufferManagerRenderCache dynamicParticlesRenderCache;
	SPH::ParticleBufferManagerRenderCache staticParticlesRenderCache;

	GPUSimulation(SPH::ParticleRenderer& particleRenderer, cl_context clContext, cl_device_id clDevice, cl_command_queue clQueue, SPH::SceneBlueprint& simulationSceneBlueprint) :
		particleRenderer(particleRenderer),
		dynamicParticleBufferManager(clContext, clDevice, clQueue),
		staticParticleBufferManager(clContext, clDevice, clQueue),
		engine(clContext, clDevice, clQueue)
	{
		engine.Initialize(simulationSceneBlueprint, dynamicParticleBufferManager, staticParticleBufferManager);
		dynamicParticlesRenderCache.SetParticleBufferManagerRenderData(dynamicParticleBufferManager);
		staticParticlesRenderCache.SetParticleBufferManagerRenderData(staticParticleBufferManager);
	}
	~GPUSimulation()
	{

	}

	SPH::SimulationEngine& GetSimulationEngine() override
	{
		return engine;
	}
	SPH::ParticleBufferManager& GetDynamicParticlesBufferManager() override
	{
		return dynamicParticleBufferManager;
	}
	SPH::ParticleBufferManager& GetStaticParticlesBufferManager() override
	{
		return staticParticleBufferManager;
	}
	void Simulation::Update(float dt, uintMem simulationSteps) override
	{
		engine.Update(dt, simulationSteps);
	}
	void Render(const Graphics::RenderContext& renderContext, const Mat4f& modelMatrix) override
	{
		dynamicParticleBufferManager.PrepareForRendering();
		staticParticleBufferManager.PrepareForRendering();

		particleRenderer.StartRender(renderContext);
		particleRenderer.Render(dynamicParticlesRenderCache, modelMatrix, 0xffffffff_rgba, 0.1f);
		particleRenderer.Render(staticParticlesRenderCache, modelMatrix, 0xff0000ff_rgba, 0.03f);
		particleRenderer.EndRender(renderContext);
	}
};

SimulationVisualisationLayer::SimulationVisualisationLayer(OpenCLContext& clContext, Graphics::OpenGL::RenderWindow_OpenGL& window) :
	clContext(clContext), 
	clCommandQueue(clContext.GetCommandQueue(true, true)),
	graphicsContext(*window.GetGraphicsContext()), 
	window(window), 
	currentSimulationIndex(0)
{
	ResourceRef<UI::FontFace> fontFace = resourceManager.LoadResource<UI::FontFace>("assets/fonts/Hack-Regular.ttf", 0);
	auto fontDataResolver = UIEngine.GetFontManager().AddFontFace("default", fontFace);
	fontDataResolver->SetAtlasSizes({ 16, 32, 64 });

	UIEngine.GetStyleManager().AddStyle("default32", UI::TextStyle{ fontDataResolver, 32 });
	UIEngine.GetStyleManager().AddStyle("default16", UI::TextStyle{ fontDataResolver, 16 });
	UIEngine.GetStyleManager().AddStyle("default12", UI::TextStyle{ fontDataResolver, 12 });
	UIEngine.GetStyleManager().AddStyle("controls12", UI::TextStyle{ fontDataResolver, 12, 0xf5f5f580_rgba });

	particleRenderer.SetProjectionMatrix(Mat4f::PerspectiveProjection(120 * Math::PI / 180, (float)window.GetSize().x / window.GetSize().y, 0.1, 1000));
	basicMeshRenderer.SetProjectionMatrix(Mat4f::PerspectiveProjection(120 * Math::PI / 180, (float)window.GetSize().x / window.GetSize().y, 0.1, 1000));
	basicMeshRenderer.SetShadingOptions(Vec3f(0, -1, 0), 0xffffff_rgb);

	LoadScene();

	simulations.AddBack([&]() -> Handle<Simulation> { return Handle<CPUSimulation>::Create(particleRenderer, simulationSceneBlueprint); });
	simulations.AddBack([&]() -> Handle<Simulation> { return Handle<GPUSimulation>::Create(particleRenderer, clContext.context, clContext.device, this->clCommandQueue, simulationSceneBlueprint); });

	InitializeSystemAndSetAsCurrent(1);

	cameraControls.SetAsTargetNode(&UIScreen.cameraMouseFocusNode);
}

SimulationVisualisationLayer::~SimulationVisualisationLayer()
{
}

void SimulationVisualisationLayer::Update()
{
	float dt = frameStopwatch.Reset();
	float simulationDeltaTime = 0.01f;
	uintMem simulationStepsPerUpdate = 1;
	float simulationExecutionTime = 0;

	if (runSimulation || stepSimulation)
	{
		if (currentSimulation != nullptr)
		{
			Stopwatch simulationStopwatch;
			currentSimulation->Update(simulationDeltaTime, simulationStepsPerUpdate);
			simulationExecutionTime = static_cast<float>(simulationStopwatch.GetTime());
		}

		stepSimulation = false;
	}

	++FPSCount;
	if (FPSStopwatch.GetTime() > 1.0f)
	{
		FPS = FPSCount;
		FPSStopwatch.Reset();
		FPSCount = 0;
	}

	UIEngine.Update();

	UIScreen.UpdateSimulationExecutionInfo(simulationStepsPerUpdate, simulationDeltaTime, simulationExecutionTime, FPS);

	cameraControls.Update();

	UIScreen.Update();

	Render();
}

void SimulationVisualisationLayer::Render()
{
	auto& framebuffer = window.AcquireNextFramebuffer();
	Graphics::RenderContext_OpenGL renderContext{ framebuffer };
	framebuffer.ClearColor(clearColor);
	framebuffer.ClearDepth();

	particleRenderer.SetViewMatrix(cameraControls.GetViewMatrix());

	if (currentSimulation)
		currentSimulation->Render(renderContext, simulationModelMatrix);

	basicMeshRenderer.SetViewMatrix(cameraControls.GetViewMatrix());
	basicMeshRenderer.StartRender(renderContext);
	basicMeshRenderer.Render(simulationSceneBlueprint.GetMesh().GetVertices(), simulationSceneBlueprint.GetMesh().GetIndices(), simulationModelMatrix, 0x80000080_rgba);
	basicMeshRenderer.EndRender();

	if (!imagingMode)
	{
		graphicsContext.EnableDepthTest(false);
		UIEngine.Render(renderContext);
		graphicsContext.EnableDepthTest(true);
	}

	window.PresentFramebuffer(framebuffer);
}

Input::EventProcessedState SimulationVisualisationLayer::OnEvent(const Input::GenericInputEvent& event, bool processed)
{
	auto processedState = event.Visit<Input::EventProcessedState>(Visitor{
		[&](const Input::KeyDownEvent& event)
		{
			using namespace Input;
			using enum Key;

			switch (event.key)
			{
			case X:
			{
				if (bool(event.modifier & Input::KeyModifier::SHIFT))
					stepSimulation = true;
				else
					runSimulation = !runSimulation;
				break;
			}
			case T:
			{
				InitializeSystemAndSetAsCurrent((currentSimulationIndex + 1) % simulations.Count());
				runSimulation = false;
				break;
			}
			case R:
			{
				LoadScene();
				InitializeSystemAndSetAsCurrent(currentSimulationIndex);
				break;
			}
			case I:
			{
				if (bool(event.modifier & Input::KeyModifier::SHIFT))
				{
					imagingCameraPos = cameraControls.GetCameraPos();
					imagingCameraAngles = cameraControls.GetCameraAngles();
				}
				else
				{
					imagingMode = !imagingMode;
					if (imagingMode)
					{
						clearColor = 0xffffffff_rgba;
						cameraControls.SetCameraPos(imagingCameraPos);
						cameraControls.SetCameraAngles(imagingCameraAngles);
					}
					else
					{
						clearColor = 0x000000ff_rgba;
					}
				}
				break;
			}
			default:
				return Input::EventProcessedState::NotProcessed;
			}
			return Input::EventProcessedState::Processed;
		},
		[]() { return Input::EventProcessedState::NotProcessed; }
	});
	if (processedState) return processedState;

	processedState = UIEngine.ProcessInputEvent(event);
	if (processedState) return processedState;
		
	return { };
}

void SimulationVisualisationLayer::LoadScene()
{
	simulationSceneBlueprint.LoadScene("assets/simulationScenes/triangleTestScene.json");

}

void SimulationVisualisationLayer::InitializeSystemAndSetAsCurrent(uintMem index)
{
	currentSimulationIndex = index;

	currentSimulation = simulations[index]();

	UIScreen.UpdateSimulationEngineInfo(currentSimulation != nullptr ? &currentSimulation->GetSimulationEngine() : nullptr);
}

void SimulationVisualisationLayer::WindowResized(const Window::ResizedEvent& event)
{
	particleRenderer.SetProjectionMatrix(Mat4f::PerspectiveProjection(120 * Math::PI / 180, (float)window.GetSize().x / window.GetSize().y, 0.1, 1000));
	basicMeshRenderer.SetProjectionMatrix(Mat4f::PerspectiveProjection(120 * Math::PI / 180, (float)window.GetSize().x / window.GetSize().y, 0.1, 1000));
}
