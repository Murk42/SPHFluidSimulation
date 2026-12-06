#pragma once
#include "SPH/OpenCL/OpenCLContext.h"

class MainThread : public AppRuntimeThread
{
public:
	Graphics::OpenGL::RenderWindow_OpenGL window;
	Graphics::OpenGL::GraphicsContext_OpenGL graphicsContext;
	OpenCLContext computeContext;

	UI::Engine UIEngine{ window };

	MainThread();

	void Run() override;
private:
	bool windowCloseRequested = false;

	void WindowCloseEvent(const Window::CloseEvent& event);
	EVENT_SUBSCRIPTION(MainThread, WindowCloseEvent, window.closeEventDispatcher);
};
