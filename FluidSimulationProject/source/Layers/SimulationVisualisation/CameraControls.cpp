#include "pch.h"
#include "CameraControls.h"
#include "BlazeEngine/UI/Core/Screen.h"

CameraMouseFocusNode::CameraMouseFocusNode(UI::Node& parent) :
	UI::Node(parent), inputComponent(*this), capturedMouseID(0)
{
	inputComponent.SetSelectableFlag(true);
}

CameraMouseFocusNode::~CameraMouseFocusNode() = default;

void CameraMouseFocusNode::Selected(const UI::SelectedEvent&)
{
	inputComponent.CaptureMouse(capturedMouseID);
	Input::ShowCursor(false);
	if (auto window = GetScreen().GetEngine().GetGraphicsSystem().GetGraphicsContext().GetRenderWindow())
		window->SetRelativeMouseModeFlag(true);
}

void CameraMouseFocusNode::Deselected(const UI::DeselectedEvent& event)
{
	inputComponent.FreeMouse();
	Input::ShowCursor(true);
	if (auto window = GetScreen().GetEngine().GetGraphicsSystem().GetGraphicsContext().GetRenderWindow())
		window->SetRelativeMouseModeFlag(false);
}

void CameraMouseFocusNode::KeyDownHandler(const UI::KeyDownEvent& event)
{
	if (event.key == Input::Key::ESCAPE)
		inputComponent.Deselect();
	else
		(void)KeyDown.Call(event);
}

void CameraMouseFocusNode::KeyUpHandler(const UI::KeyUpEvent& event)
{
	if (event.key != Input::Key::ESCAPE)
		(void)KeyUp.Call(event);
}

void CameraMouseFocusNode::MouseMotionHandler(const UI::MouseMotionEvent& event)
{
	if (inputComponent.IsSelected())
		(void)MouseMotion.Call(event);
}

void CameraMouseFocusNode::MouseScrollHandler(const UI::MouseScrollEvent& event)
{
	if (inputComponent.IsSelected())
		(void)MouseScroll.Call(event);
}

void CameraMouseFocusNode::MouseButtonDownHandler(const UI::MouseButtonDownEvent& event)
{
	capturedMouseID = event.mouseID;
	event.inputSubSystem.Select(inputComponent);
}

UI::Node::HitStatus CameraMouseFocusNode::HitTest(Vec2f)
{
	return HitStatus::HitBlocking;
}

CameraControls::CameraControls() :
	cameraSpeed(4.0f), node(nullptr), firstFrame(false), cameraAngles(0, 0), cameraPos(0, 0, 0),
	FORWARD(false), LEFT(false), BACKWARD(false), RIGHT(false), UP(false), DOWN(false)
{
}
CameraControls::~CameraControls()
= default;

void CameraControls::SetAsTargetNode(CameraMouseFocusNode* newNode)
{
	if (node != nullptr)
	{
		keyDownSubscription.Unsubscribe();
		keyUpSubscription.Unsubscribe();
		mouseMotionSubscription.Unsubscribe();
		mouseScrollSubscription.Unsubscribe();
	}

	node = newNode;

	if (node != nullptr)
	{
		keyDownSubscription = node->KeyDown.Subscribe<&CameraControls::KeyDown>(this);
		keyUpSubscription = node->KeyUp.Subscribe<&CameraControls::KeyUp>(this);
		mouseMotionSubscription = node->MouseMotion.Subscribe<&CameraControls::MouseMotion>(this);
		mouseScrollSubscription = node->MouseScroll.Subscribe<&CameraControls::MouseScroll>(this);
		firstFrame = true;
	}
}
void CameraControls::Update()
{
	float dt = static_cast<float>(inputUpdateStopwatch.Reset());

	if (firstFrame)
	{
		dt = 0;
		firstFrame = false;
	}
	else
	{
		if (FORWARD)
			cameraPos += cameraRot * Vec3f(0, 0, dt) * cameraSpeed;
		if (BACKWARD)
			cameraPos += cameraRot * Vec3f(0, 0, -dt) * cameraSpeed;
		if (RIGHT)
			cameraPos += cameraRot * Vec3f(dt, 0, 0) * cameraSpeed;
		if (LEFT)
			cameraPos += cameraRot * Vec3f(-dt, 0, 0) * cameraSpeed;
		if (UP)
			cameraPos += cameraRot * Vec3f(0, dt, 0) * cameraSpeed;
		if (DOWN)
			cameraPos += cameraRot * Vec3f(0, -dt, 0) * cameraSpeed;
	}
}
Mat4f CameraControls::GetViewMatrix() const
{
    return Mat4f::RotationMatrix(cameraRot.Conjugated()) * Mat4f::TranslationMatrix(-cameraPos);
}
Vec2f CameraControls::GetCameraAngles() const
{
	return cameraAngles;
}
Vec3f CameraControls::GetCameraPos() const
{
	return cameraPos;
}
void CameraControls::SetCameraAngles(Vec2f newCameraAngles)
{
	cameraAngles = newCameraAngles;
	cameraRot = Quatf(Vec3f(0, 1, 0), newCameraAngles.y) * Quatf(Vec3f(1, 0, 0), newCameraAngles.x);
}
void CameraControls::SetCameraPos(Vec3f pos)
{
	this->cameraPos = pos;
}
void CameraControls::MouseMotion(const UI::MouseMotionEvent& event)
{
	cameraAngles.x += static_cast<float>(event.delta.y) / 500;
	cameraAngles.y += static_cast<float>(event.delta.x) / 500;
	cameraRot = Quatf(Vec3f(0, 1, 0), cameraAngles.y) * Quatf(Vec3f(1, 0, 0), cameraAngles.x);
}
void CameraControls::MouseScroll(const UI::MouseScrollEvent& event)
{
	cameraSpeed *= std::pow(0.9f, -event.amount.y);
	cameraSpeed = std::clamp(cameraSpeed, 0.01f, 20.0f);
}
void CameraControls::KeyDown(const UI::KeyDownEvent& event)
{
	using namespace Input;
	using enum Key;

	if (event.repeat)
		return;

	switch (event.key)
	{
	case W: this->FORWARD = true; this->BACKWARD = false; break;
	case A: this->LEFT = true; this->RIGHT = false; break;
	case S: this->BACKWARD = true; this->FORWARD = false; break;
	case D: this->RIGHT = true; this->LEFT = false; break;
	case SPACE:
		if (static_cast<bool>(event.modifier & KeyModifier::SHIFT))
			this->DOWN = true;
		else
			this->UP = true;
		break;
	default:
		break;
	}
}
void CameraControls::KeyUp(const UI::KeyUpEvent& event)
{
	using namespace Input;
	using enum Key;

	switch (event.key)
	{
	case W: this->FORWARD = false; break;
	case A: this->LEFT = false; break;
	case S: this->BACKWARD = false; break;
	case D: this->RIGHT = false; break;
	case SPACE:
			this->DOWN = false;
			this->UP = false;
		break;
	default:
		break;
	}
}
