#pragma once
#include "CameraControls.h"
#include "SPH/Core/SimulationEngine.h"

class SimulationVisualisationLayer;
class SimulationVisualizationScene;

class SimVisUI :
	public UI::Screen
{
public:
	CameraMouseFocusNode cameraMouseFocusNode;

	UI::StyleID textStyle32;
	UI::StyleID textStyle16;
	UI::StyleID textStyle12;
	UI::StyleID controlsTextStyle12;

	UI::Nodes::Label titleText{ *this };
	UI::Nodes::Label controlsInfoText{ *this };
	UI::Nodes::Label simulationInfoText{ *this };
	UI::Nodes::Label runtimeInfoText{ static_cast<UI::Node&>(simulationInfoText) };

	SimVisUI(UI::Engine& engine, SimulationVisualisationLayer& scene);
	~SimVisUI();

	void UpdateSimulationExecutionInfo(uintMem stepsPerUpdate, float deltaTime, float executionTime, uint FPS);
	void UpdateSimulationEngineInfo(SPH::SimulationEngine* simulationEngine);
private:
	SimulationVisualisationLayer& scene;
};