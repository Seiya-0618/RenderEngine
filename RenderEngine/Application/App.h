#pragma once

#include <cstdint>
#include "Application/Window.h"
#include "Renderer/DXRenderer.h"
#include "Scene/Scene.h"
#include "Resource/ResourceManager.h"

class App
{
public:
	//method
	App(uint32_t width, uint32_t height);
	~App();
	void Run();
	uint32_t m_width;
	uint32_t m_height;

	std::vector<Scene*> scenes;

private:
	Window* m_window;
	DXRenderer* m_renderer;
	Scene* mainScene;
	ResourceManager* m_resourceManager;
	bool InitApp();
	void InitSceneLights();
	void TermApp();
	void MainLoop();
	void UpdateObjects();
};