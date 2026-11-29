#include "pch.h"

#include "MainThread.h"

bool PreInitialization()
{
	Debug::Logger::AddOutputFile("log.txt");
	return true;
}

CLIENT_API int Main()
{
	Debug::Logger::AddOutputFile("outputs/log.txt");	
	Debug::Logger::SetLogCallstackPrintMask(Debug::LogType::Warning);

	App app;
	app.RegisterRuntimeThread(
		AppRuntimeThreadCreationData::New<MainThread>()
		);
	
	app.Start();

	return 0;
}