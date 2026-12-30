// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "button.h"

#include "frame_mgr.h"
#include "log/default_log_levels.h"


namespace mmo
{
	static const std::string ButtonClickedEvent("OnClicked");

	const String Button::Type("Button");

	Button::Button(const std::string & type, const std::string & name)
		: Frame(type, name)
	{
		m_propConnections += AddProperty("Checkable").Changed.connect(this, &Button::OnCheckablePropertyChanged);
		m_propConnections += AddProperty("Checked").Changed.connect(this, &Button::OnCheckedPropertyChanged);

		// Buttons are focusable by default
		m_focusable = true;
	}

	void Button::Copy(Frame& other)
	{
		Frame::Copy(other);

		const auto otherButton = dynamic_cast<Button*>(&other);
		if (!otherButton)
		{
			return;
		}

		otherButton->m_checkable = m_checkable;
		otherButton->m_checked = m_checked;
	}

	bool Button::OnMouseDown(MouseButton button, int32 buttons, const Point& position)
	{
		bool consumed = Frame::OnMouseDown(button, buttons, position);

		SetButtonState(ButtonState::Pushed);

		abort_emission();
		return true;
	}

	bool Button::OnMouseUp(MouseButton button, int32 buttons, const Point & position)
	{
		// Every mouse button pushes the button in OnMouseDown, so every mouse button has to release it again
		SetButtonState(IsHovered() ? ButtonState::Hovered : ButtonState::Normal);

		// Toggle checked state if the button is checkable
		if (button == MouseButton::Left && IsCheckable())
		{
			SetChecked(!IsChecked());
		}

		// Call super class method
		bool consumed = Frame::OnMouseUp(button, buttons, position);
		abort_emission();
		return true;
	}

	void Button::OnMouseEnter()
	{
		FrameManager::Get().NotifyFrameSound(*this, frame_sound_event::Hover);
		Frame::OnMouseEnter();

		if (m_state != button_state::Pushed)
		{
			SetButtonState(button_state::Hovered);
		}
	}

	void Button::OnMouseLeave()
	{
		FrameManager::Get().NotifyFrameSound(*this, frame_sound_event::HoverEnd);
		Frame::OnMouseLeave();

		if (m_state != button_state::Pushed)
		{
			SetButtonState(button_state::Normal);
		}
	}

	bool Button::OnClick(MouseButton button)
	{
		FrameManager::Get().NotifyFrameSound(*this, frame_sound_event::Click);
		return Frame::OnClick(button);
	}

	void Button::SetButtonState(const ButtonState state)
	{
		if (state == m_state)
		{
			return;
		}

		m_state = state;
		Invalidate();
	}

	void Button::OnCheckedPropertyChanged(const Property& property)
	{
		SetChecked(property.GetBoolValue());
	}

	void Button::OnCheckablePropertyChanged(const Property& property)
	{
		SetCheckable(property.GetBoolValue());
	}
}
