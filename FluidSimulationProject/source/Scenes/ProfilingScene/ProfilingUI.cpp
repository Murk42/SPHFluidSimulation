#include "pch.h"
#include "ProfilingUI.h"
#include "ProfilingScene.h"

ProfilingUI::ProfilingUI(UI::Engine& engine, ProfilingScene& scene)
	: Screen(engine), scene(scene)
{
	textStyle20 = "default20";
	textStyle28 = "default28";

	titleText.SetTransform({ .position = Vec2f(0, -24), .parentPivot = Vec2f(0.5f, 1.0f), .pivot = Vec2f(0.5f, 1.0f) });
	titleText.SetText("Simulation profiling");
	titleText.SetTextStyleID(textStyle28);

	profilingStateText.SetTransform({ .position = Vec2f(10, -50), .parentPivot = Vec2f(0.0f, 1.0f), .pivot = Vec2f(0.0f, 1.0f) });
	profilingStateText.SetText("Not profiling");
	profilingStateText.SetTextStyleID(textStyle20);

	startProfilingButton.SetTransform({ .position = Vec2f(0, -5), .parentPivot = Vec2f(0.0f, 0.0f), .pivot = Vec2f(0.0f, 1.0f), .size = Vec2f(200, 40) });
	//startProfilingButton.textRenderUnit.SetFont(font);
	//startProfilingButton.textRenderUnit.SetFontHeight(20);
	//startProfilingButton.textRenderUnit.SetText("Start profiling");
	startProfilingButton.SetPressedCallback([&] {
		profilingStateText.SetText("Profiling");
		profilingLog.SetText("");
		startProfilingButton.Disable();
		scene.StartProfiling();
		});

	profilingPercent.SetTransform({ .position = Vec2f(5, 0), .parentPivot = Vec2f(1.0f, 0.5f), .pivot = Vec2f(0.0f, 0.5f), });
	profilingPercent.SetText("");
	profilingPercent.SetTextStyleID(textStyle20);

	profilingLog.SetTransform({ .position = Vec2f(5, 5), .parentPivot = Vec2f(0.0f, 0.0f), .pivot = Vec2f(0.0f, 0.0f), .size = Vec2f(1000, 950), });
}

ProfilingUI::~ProfilingUI()
{
}

void ProfilingUI::ProfilingStopped()
{
	profilingStateText.SetText("Not profiling");
	profilingPercent.SetText("");
	startProfilingButton.Enable();
}

void ProfilingUI::SetProfilingPercent(float percent)
{
	percent = std::clamp(percent, 0.0f, 1.0f);
	profilingPercent.SetText(String::Parse((uint)(percent * 100)) + "%");
}

void ProfilingUI::LogProfiling(String log)
{
	this->log += log;
	profilingLog.SetText(log);
}