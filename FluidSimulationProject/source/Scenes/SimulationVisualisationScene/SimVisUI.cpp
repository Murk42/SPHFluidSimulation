#include "pch.h"
#include "SimVisUI.h"
#include "SimulationVisualisationScene.h"

SimVisUI::SimVisUI(UI::Engine& engine, SimulationVisualizationScene& scene)
	: Screen(engine), cameraMouseFocusNode(*this), scene(scene)
{
	textStyle32 = "default32";
	textStyle16 = "default16";
	textStyle12 = "default12";
	controlsTextStyle12 = "controls12";

	titleText.SetTransform({ .position = Vec2f(0, -5), .parentPivot = Vec2f(0.5f, 1.0f), .pivot = Vec2f(0.5f, 1.0f), });
	titleText.SetText("Simulation visualization");
	titleText.SetTextStyleID(textStyle32);

	controlsInfoText.SetTransform({ .position = Vec2f(2, 2), .parentPivot = Vec2f(0, 0), .pivot = Vec2f(0, 0), });
	controlsInfoText.SetTextStyleID(controlsTextStyle12);
	controlsInfoText.SetText(
		"T - change simulation engines\n"
		"I - toggle imaging mode\n"
		"X - start/stop simulation\n"
		"Shift+X - step simulation\n"
		"R - reset simulation\n"
		"\n"
		"Click on the screen to rotate camera.\n"
		"Move with W, A, S, D.\n"
		"Adjust speed with the scroll - wheel.\n"
		"Press TAB to switch scenes.\n"
	);

	simulationInfoText.SetTransform({ .position = Vec2f(2, 0), .parentPivot = Vec2f(0, 0.8), .pivot = Vec2f(0, 0), });
	simulationInfoText.SetTextStyleID(textStyle16);

	runtimeInfoText.SetTransform({ .position = Vec2f(2, -30), .parentPivot = Vec2f(0, 0.0), .pivot = Vec2f(0, 1), });
	runtimeInfoText.SetTextStyleID(textStyle16);
}

SimVisUI::~SimVisUI()
{
}

void SimVisUI::UpdateSimulationExecutionInfo(uintMem stepsPerUpdate, float deltaTime, float executionTime, uint FPS)
{
	u8String text;

	text += Format(
		"Steps per update: {}\n"
		"Delta time: {: 4.1}ms\n"
		"Execution time: {: 4.1}ms\n",
		stepsPerUpdate, deltaTime * 1000.0f, executionTime * 1000.0f, scene.FPS
	);
	text += Format("\nFPS: {: 4}", FPS);

	runtimeInfoText.SetText(text);
}

void SimVisUI::UpdateSimulationEngineInfo(SPH::SimulationEngine* simulationEngine)
{
	u8String text;

	if (simulationEngine != nullptr)
	{
		text += Format("Simulation engine: {}", simulationEngine->SystemImplementationName());
		if (auto manager = simulationEngine->GetDynamicParticlesBufferManager())
			text += Format("\nDynamic particles: {}", manager->GetParticleCount());
		else
			text += Format("\nDynamic particles: No dynamic particle buffer manager");

		if (auto manager = simulationEngine->GetStaticParticlesBufferManager())
			text += Format("\nStatic particles: {}", manager->GetParticleCount());
		else
			text += Format("\nStatic particles: No static particle buffer manager");
	}
	else
	{
		text += "No simulation engine set";
	}

	simulationInfoText.SetText(text);
}