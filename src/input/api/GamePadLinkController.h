// SPDX-License-Identifier: GPL-2.0-only
#pragma once

#include "input/api/Controller.h"
#include "input/motion/MotionHandler.h"

bool VerifyGamePadLinkProfile();

class GamePadLinkProvider final : public ControllerProviderBase
{
public:
	static constexpr auto kAPIType = InputAPI::GamePadLink;
	InputAPI::Type api() const override { return kAPIType; }
	std::vector<std::shared_ptr<ControllerBase>> get_controllers() override;
};

class GamePadLinkController final : public ControllerBase
{
public:
	GamePadLinkController();
	InputAPI::Type api() const override { return InputAPI::GamePadLink; }
	std::string_view api_name() const override { return InputAPI::to_string(api()); }
	bool is_connected() override;
	ControllerState raw_state() override;
	std::string get_button_name(uint64 button) const override;
	bool has_position() override;
	glm::vec2 get_position() override;
	bool has_motion() override { return true; }
	MotionSample get_motion_sample() override;
	bool has_rumble() override { return true; }
	void start_rumble() override;
	void stop_rumble() override;

private:
	std::mutex m_motion_mutex;
	WiiUMotionHandler m_motion;
	uint64 m_generation{}, m_sequence{};
	uint64 m_received_us{};
	bool m_physical{};
	std::chrono::steady_clock::time_point m_previous{};
};
