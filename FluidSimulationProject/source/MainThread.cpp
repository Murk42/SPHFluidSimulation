#include "pch.h"
#include "MainThread.h"

#include "Layers/SimulationVisualisation/SimulationVisualisationLayer.h"

constexpr Graphics::OpenGL::GraphicsContextProperties_OpenGL graphicsContextProperties{
		.profileType = Graphics::ProfileType::Core,
		.contextFlags = Graphics::OpenGL::ContextFlags::None,
};

MainThread::MainThread() :
	graphicsContext(window, graphicsContextProperties),
	computeContext(graphicsContext)
{
	window.SetHiddenFlag(false);
	AddLayer<SimulationVisualisationLayer>(computeContext, window, UIEngine);

}

void MainThread::Run()
{
	while (!windowCloseRequested)
	{
		Input::GenericInputEvent event;
		while (window.GetInputEvent(event))
		{
			if (SendInputEventToLayers(event))
				continue;
		}

		
		ForEachLayer([](AppLayer& layer)
			{
				layer.Update();
			});
	}
}

void MainThread::WindowCloseEvent(const Window::CloseEvent& event)
{
	windowCloseRequested = true;
}
