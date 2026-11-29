#include "pch.h"
#include "SPH/OpenCL/OpenCLContext.h"

#include "Scenes/Scene.h"
#include "Scenes/SimulationVisualisationScene/SimulationVisualisationScene.h"
#include "Scenes/ProfilingScene/ProfilingScene.h"

bool PreInitialization()
{
	Debug::Logger::AddOutputFile("log.txt");
	return true;
}

CLIENT_API int Main()
{
	Debug::Logger::AddOutputFile("outputs/log.txt");	
	Debug::Logger::SetLogCallstackPrintMask(Debug::LogType::Warning);

	bool exitApp = false;

	//Setup rendering and window
	Graphics::OpenGL::RenderWindow_OpenGL window{ };
	Graphics::OpenGL::GraphicsContext_OpenGL graphicsContext{ 
		window, Graphics::OpenGL::GraphicsContextProperties_OpenGL{
		.profileType = Graphics::ProfileType::Core,
		.contextFlags = Graphics::OpenGL::ContextFlags::None,
	} };

	window.SetHiddenFlag(false);
	window.Raise();

	//Setup OpenCL
	OpenCLContext clContext{ graphicsContext };
	cl_command_queue clQueue = clContext.GetCommandQueue(true, true);

	auto windowCloseEventSubscription = 
		window.closeEventDispatcher.Subscribe([&](auto event) {
			exitApp = true;
		});

	std::function<SceneBlueprint* ()> sceneCreators[]{
		[&]() { return new SimulationVisualizationScene(clContext, clQueue, window); },
		[&]() { return new ProfilingScene(clContext, clQueue, window); },
	};
	uintMem currentSceneIndex = 0;
	SceneBlueprint* currentScene = nullptr;

	currentScene = sceneCreators[currentSceneIndex]();

	while (!exitApp)
	{
		Input::PollEvents();

		if (currentScene)
		{
			Input::GenericInputEvent event;
			while (window.GetInputEvent(event))
			{
				bool processed = event.Visit<bool>(Visitor{
					[&](Input::KeyDownEvent& event)
					{
						if (event.key == Input::Key::TAB)
						{
							delete currentScene;
							currentSceneIndex = (currentSceneIndex + 1) % 2;
							currentScene = sceneCreators[currentSceneIndex]();
							return true;
						}
						return false;
					},
					[] { return false; }
					});

				if (processed)
					continue;

				currentScene->OnEvent(event);
			}

			currentScene->Update();

			currentScene->Render();
		}

	}

	delete currentScene;

	return 0;
}