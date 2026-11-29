#pragma once
#include "BlazeEngine/UI/Input/InputComponent.h"

class CameraMouseFocusNode : public UI::Node
{
public:
	UI::Signaler<UI::MouseMotionEvent> MouseMotion;
	UI::Signaler<UI::MouseScrollEvent> MouseScroll;
	UI::Signaler<UI::KeyDownEvent> KeyDown;
	UI::Signaler<UI::KeyUpEvent> KeyUp;

	CameraMouseFocusNode(UI::Node& parent);
	~CameraMouseFocusNode();
private:
	UI::InputComponent inputComponent;

	Input::MouseID capturedMouseID;

	
	void Selected(const UI::SelectedEvent& event);
	SIGNAL_SUBSCRIPTION(CameraMouseFocusNode, Selected, inputComponent.Selected)
	void Deselected(const UI::DeselectedEvent& event);
	SIGNAL_SUBSCRIPTION(CameraMouseFocusNode, Deselected, inputComponent.Deselected)

	void KeyDownHandler(const UI::KeyDownEvent& event);
	SIGNAL_SUBSCRIPTION(CameraMouseFocusNode, KeyDownHandler, inputComponent.KeyDown)
	void KeyUpHandler(const UI::KeyUpEvent& event);
	SIGNAL_SUBSCRIPTION(CameraMouseFocusNode, KeyUpHandler, inputComponent.KeyUp)
	void MouseMotionHandler(const UI::MouseMotionEvent& event);
	SIGNAL_SUBSCRIPTION(CameraMouseFocusNode, MouseMotionHandler, inputComponent.MouseMotion)
	void MouseScrollHandler(const UI::MouseScrollEvent& event);
	SIGNAL_SUBSCRIPTION(CameraMouseFocusNode, MouseScrollHandler, inputComponent.MouseScroll)
	void MouseButtonDownHandler(const UI::MouseButtonDownEvent& event);
	SIGNAL_SUBSCRIPTION(CameraMouseFocusNode, MouseButtonDownHandler, inputComponent.MouseButtonDown)

	HitStatus HitTest(Vec2f) override;
};

class CameraControls
{
public:
	CameraControls();
	~CameraControls();

	void SetAsTargetNode(CameraMouseFocusNode* newNode);

	void Update();

	Mat4f GetViewMatrix() const;
	Vec2f GetCameraAngles() const;
	Vec3f GetCameraPos() const;

	void SetCameraAngles(Vec2f newCameraAngles);
	void SetCameraPos(Vec3f pos);
private:
	float cameraSpeed;
	Vec2f cameraAngles;
	Quatf cameraRot;
	Vec3f cameraPos;
	CameraMouseFocusNode* node;

	bool firstFrame : 1;
	bool FORWARD : 1;
	bool LEFT : 1;
	bool BACKWARD : 1;
	bool RIGHT : 1;
	bool UP : 1;
	bool DOWN : 1;

	Stopwatch inputUpdateStopwatch;
	UI::Signaler<UI::KeyDownEvent>::Subscription keyDownSubscription;
	UI::Signaler<UI::KeyUpEvent>::Subscription keyUpSubscription;
	UI::Signaler<UI::MouseMotionEvent>::Subscription mouseMotionSubscription;
	UI::Signaler<UI::MouseScrollEvent>::Subscription mouseScrollSubscription;

	void KeyDown(const UI::KeyDownEvent& event);
	void KeyUp(const UI::KeyUpEvent& event);
	void MouseMotion(const UI::MouseMotionEvent& event);
	void MouseScroll(const UI::MouseScrollEvent& event);
};