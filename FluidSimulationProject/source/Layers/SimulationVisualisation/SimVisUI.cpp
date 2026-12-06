#include "pch.h"
#include "SimVisUI.h"
#include "SimulationVisualisationLayer.h"
#include "SPH/SimulationEngines/SimulationEngineCPU.h"
#include "SPH/SimulationEngines/SimulationEngineGPU.h"

InfoSection::InfoSection(UI::Node& parent, u8String titleText, UI::StyleID bodyStyle) :
	node(parent),
	title(node, {}, styles.sectionTitle16, std::move(titleText)),
	body(node, {}, bodyStyle),
	layout(node, {
		.direction = UI::StackLayout::Direction::Vertical,
		.spacing = 4,
		.xSizing = UI::LayoutSizing::FitContent,
		.ySizing = UI::LayoutSizing::FitContent,
	}, {
		{ title, 0.0f },
		{ body, 0.0f },
	})
{
}

SimVisUI::SimVisUI(UI::Engine& engine)
	: Screen(engine), cameraMouseFocusNode(*this)
{
	styles.Setup(engine);

	infoPanel.SetClipChildrenFlag(true);
	controlsPanel.SetClipChildrenFlag(true);

	titleText.SetTransform({ .position = Vec2f(0, -5), .parentPivot = Vec2f(0.5f, 1.0f), .pivot = Vec2f(0.5f, 1.0f), });
	titleText.SetText("Simulation visualization");
	titleText.SetTextStyleID(styles.text32);

	controlsSection.body.SetText(
		"T          change simulation engine\n"
		"I          toggle imaging mode\n"
		"X          start/stop simulation\n"
		"Shift+X    step simulation\n"
		"R          reset simulation\n"
		"TAB        switch scene\n"
		"\n"
		"Mouse      click to rotate camera\n"
		"W A S D    move camera\n"
		"Scroll     camera speed"
	);
}

SimVisUI::~SimVisUI()
{
}

//Rows are written as "key  value" with the keys padded to one width so the values line up (the font is monospace)

void SimVisUI::SetEngineInfo(SPH::SimulationEngine* engine)
{
	u8String text;

	if (auto cpuEngine = dynamic_cast<SPH::SimulationEngineCPU*>(engine))
	{
		text += Format("{<16}{}\n", "Type", "CPU");
		text += Format("{<16}{}\n", "Device", cpuEngine->GetDeviceName());
		text += Format("{<16}{}", "Threads", cpuEngine->GetThreadCount());
	}
	else if (auto gpuEngine = dynamic_cast<SPH::SimulationEngineGPU*>(engine))
	{
		text += Format("{<16}{}\n", "Type", "GPU (OpenCL)");
		text += Format("{<16}{}\n", "Device", gpuEngine->GetDeviceName());
		text += Format("{<16}{}", "Compute units", gpuEngine->GetProcessorsCount());
	}
	else
		text = u8String("No simulation");

	engineSection.body.SetText(text);

	//Only the GPU engine is profiled. The first report arrives after a second of running
	const bool isGPU = dynamic_cast<SPH::SimulationEngineGPU*>(engine) != nullptr;
	profilingSection.node.SetEnabledFlag(isGPU);
	if (isGPU)
		profilingSection.body.SetText("Waiting for the simulation to run...");
}

void SimVisUI::SetSimulationInfo(SPH::SimulationEngine* engine)
{
	auto particleCount = [](SPH::ParticleBufferManager* manager) -> String {
		return manager != nullptr ? Format("{}", manager->GetParticleCount()) : String("-");
	};

	u8String text;
	text += Format("{<20}{}\n", "Dynamic particles", particleCount(engine != nullptr ? engine->GetDynamicParticlesBufferManager() : nullptr));
	text += Format("{<20}{}", "Static particles", particleCount(engine != nullptr ? engine->GetStaticParticlesBufferManager() : nullptr));

	simulationSection.body.SetText(text);
}

void SimVisUI::SetProfilingInfo(SPH::SimulationEngine* engine)
{
	using Type = SPH::SimulationEngineGPU::MeasurementType;
	constexpr uintMem stageCount = static_cast<uintMem>(Type::COUNT);

	auto gpuEngine = dynamic_cast<SPH::SimulationEngineGPU*>(engine);
	if (gpuEngine == nullptr)
		return;

	auto report = gpuEngine->GetSummarizedProfilingReport(false);

	// Nothing measured since the last call (e.g. paused), keep showing the previous values
	if (report.stepCount == 0)
		return;

	u8StringView names[stageCount]
	{
		"Pressure",
		"Dynamics",
		"Clear hash map",
		"Compute hash",
		"Prefix sum",
		"Particle map",
	};

	// Widths fit the clamped maximums, so columns never shift
	auto ms = [](float ns) { return std::clamp(ns / 1000000.0f, 0.0f, 9999.999f); };
	auto percent = [&](uint64 ns) { return std::clamp(100.0f * static_cast<float>(ns) / static_cast<float>(report.updateTime), 0.0f, 100.0f); };

	uint64 stagesTime = 0;
	for (uintMem i = 0; i < stageCount; ++i)
		stagesTime += report.stageTime[i];
	uint64 idleTime = report.updateTime > stagesTime ? report.updateTime - stagesTime : 0;

	u8String text;
	text += Format("{<18}{>9}{>8}", "Stage", "ms/step", "%");
	for (uintMem i = 0; i < stageCount; ++i)
		text += Format("\n{<18}{>9.3f}{>8.1f}", names[i], ms(static_cast<float>(report.stageTime[i]) / report.stepCount), percent(report.stageTime[i]));

	text += Format("\n\n{<18}{>9.3f}", "Stages per step", ms(static_cast<float>(stagesTime) / report.stepCount));
	text += Format("\n{<18}{>9.3f}", "GPU per update", ms(static_cast<float>(report.updateTime) / report.updateCount));
	text += Format("\n{<18}{>9.3f}{>8.1f}", "Idle / overhead", ms(static_cast<float>(idleTime) / report.updateCount), percent(idleTime));
	text += Format("\n\n{<18}{} updates, {} steps", "Sampled", report.updateCount, report.stepCount);

	profilingSection.body.SetText(text);
}

void SimVisUI::SetExecutionInfo(uintMem stepsPerUpdate, float deltaTime, uint FPS)
{
	u8String text;
	text += Format("{<20}{}\n", "FPS", FPS);
	text += Format("{<20}{}\n", "Frame time", FPS != 0 ? Format("{.1f} ms", 1000.0f / FPS) : String("-"));
	text += Format("{<20}{}\n", "Steps per update", stepsPerUpdate);
	text += Format("{<20}{.2f} ms", "Time step", deltaTime * 1000.0f);

	runtimeSection.body.SetText(text);
}

Styles styles;

void Styles::Setup(UI::Engine& engine)
{
	ResourceRef<UI::FontFace> fontFace = resourceManager.LoadResource<UI::FontFace>("assets/fonts/Hack-Regular.ttf", 0);
	auto fontDataResolver = engine.GetFontManager().AddFontFace("default", fontFace);
	fontDataResolver->SetAtlasSizes({ 16, 32, 64 });

	engine.GetStyleManager().AddStyle(text32, UI::TextStyle{ fontDataResolver, 32 });
	engine.GetStyleManager().AddStyle(text16, UI::TextStyle{ fontDataResolver, 16 });
	engine.GetStyleManager().AddStyle(text12, UI::TextStyle{ fontDataResolver, 12 });
	engine.GetStyleManager().AddStyle(sectionTitle16, UI::TextStyle{ fontDataResolver, 16, 0x8cc8ffff_rgba });
	engine.GetStyleManager().AddStyle(controlsText12, UI::TextStyle{ fontDataResolver, 12, 0xf5f5f580_rgba });
	engine.GetStyleManager().AddStyle(panelStyle, UI::PanelStyle{ 0x202020D0_rgba, 0x401010D0_rgba, 3, 10 });
}
