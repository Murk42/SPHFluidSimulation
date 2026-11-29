#pragma once

class ProfilingScene;

class ProfilingUI : public UI::Screen
{
public:
	ProfilingScene& scene;

	UI::StyleID textStyle28;
	UI::StyleID textStyle20;

	UI::Nodes::Label titleText{ *this };
	UI::Nodes::Label profilingLog{ *this };
	UI::Nodes::Label profilingStateText{ *this };
	UI::Nodes::PanelButton startProfilingButton{ profilingStateText };
	UI::Nodes::Label profilingPercent{ startProfilingButton };

	String log;

	ProfilingUI(UI::Engine& engine, ProfilingScene& scene);
	~ProfilingUI();

	void ProfilingStopped();

	void SetProfilingPercent(float percent);
	void LogProfiling(String log);
};