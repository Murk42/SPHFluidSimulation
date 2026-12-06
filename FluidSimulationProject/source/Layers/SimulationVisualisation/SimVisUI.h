#pragma once
#include "CameraControls.h"
#include "SPH/Core/SimulationEngine.h"

class SimulationVisualisationLayer;
class SimulationVisualizationScene;

struct Styles
{
	ResourceManager resourceManager;
	UI::StyleID text32 = "text32";
	UI::StyleID text16 = "text16";
	UI::StyleID text12 = "text12";
	UI::StyleID sectionTitle16 = "sectionTitle16";
	UI::StyleID controlsText12 = "controlsText12";
	UI::StyleID panelStyle = "panelStyle";

	void Setup(UI::Engine& engine);
} extern styles;

//A titled block of text inside a panel: an accent coloured title above a body
struct InfoSection
{
	UI::Nodes::EmptyNode node;
	UI::Nodes::Label title;
	UI::Nodes::Label body;
	UI::StackLayout layout;

	InfoSection(UI::Node& parent, u8String titleText, UI::StyleID bodyStyle = styles.text16);
};

class SimVisUI :
	public UI::Screen
{
public:
	CameraMouseFocusNode cameraMouseFocusNode;

	UI::Nodes::Label titleText{ *this };

	//Anchored at the top so it doesn't move when its content changes height
	UI::Nodes::Panel infoPanel{ *this, { .position = { 10, -10 }, .parentPivot = { 0, 1 }, .pivot = { 0, 1 } }, styles.panelStyle };
	InfoSection engineSection{ infoPanel, "Engine" };
	InfoSection simulationSection{ infoPanel, "Simulation" };
	InfoSection runtimeSection{ infoPanel, "Runtime" };
	InfoSection profilingSection{ infoPanel, "GPU profile (1 s average)" };
	UI::StackLayout infoLayout{ infoPanel, {
		.direction = UI::StackLayout::Direction::Vertical,
		.spacing = 14,
		.xSizing = UI::LayoutSizing::FitContent,
		.ySizing = UI::LayoutSizing::FitContent,
		.padding = { 10, 10, 10, 10 },
	}, {
		{ engineSection.node, 0.0f },
		{ simulationSection.node, 0.0f },
		{ runtimeSection.node, 0.0f },
		{ profilingSection.node, 0.0f },
	} };

	UI::Nodes::Panel controlsPanel{ *this, { .position = { -10, 10 }, .parentPivot = { 1, 0 }, .pivot = { 1, 0 } }, styles.panelStyle };
	InfoSection controlsSection{ controlsPanel, "Controls", styles.controlsText12 };
	UI::StackLayout controlsLayout{ controlsPanel, {
		.direction = UI::StackLayout::Direction::Vertical,
		.xSizing = UI::LayoutSizing::FitContent,
		.ySizing = UI::LayoutSizing::FitContent,
		.padding = { 10, 10, 10, 10 },
	}, {
		{ controlsSection.node, 0.0f },
	} };

	SimVisUI(UI::Engine& engine);
	~SimVisUI();

	void SetEngineInfo(SPH::SimulationEngine* engine);
	void SetSimulationInfo(SPH::SimulationEngine* engine);
	void SetProfilingInfo(SPH::SimulationEngine* engine);
	void SetExecutionInfo(uintMem stepsPerUpdate, float deltaTime, uint FPS);
private:
};