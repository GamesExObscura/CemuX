// SPDX-License-Identifier: GPL-2.0-only
#include "input/api/GamePadLinkController.h"
#include "input/GamePadLinkSession.h"
#include "input/InputManager.h"
#include "input/emulated/VPADController.h"
#include <cstdlib>
#include <fstream>
#include "LiveDrcInput.h"
#include "InputReport.h"
#include "LinkButtons.h"
#include "LinkMic.h"
#include "LinkSkylanderTest.h"
#include "LinkDimensionsTest.h"
#include "LinkInfinityTest.h"
#include "LinkCaptureCadence.h"
#include "Cafe/OS/libs/nsyshid/Skylander.h"
#include "Cafe/OS/libs/nsyshid/Dimensions.h"
#include "Cafe/OS/libs/nsyshid/Infinity.h"

namespace
{
constexpr std::array<uint32, 16> kWireButtons{
	0x8000, 0x4000, 0x2000, 0x1000, 0x20, 0x10, 0x80, 0x40, 8, 4,
	0x0200, 0x0100, 0x0800, 0x0400, 0x00040000, 0x00020000};
constexpr std::array<std::string_view, 16> kButtonNames{
	"Cross / South", "Circle / East", "Square / West", "Triangle / North",
	"L1", "R1", "L2", "R2", "Options", "Share", "D-pad Up", "D-pad Down",
	"D-pad Left", "D-pad Right", "L3", "R3"};
constexpr std::array<std::string_view, 7> kExtraNames{
	"Guide / PS", "Touchpad Click", "Capture / Share (Extra)", "Paddle 1", "Paddle 2", "Paddle 3", "Paddle 4"};
}

std::vector<std::shared_ptr<ControllerBase>> GamePadLinkProvider::get_controllers()
{
	return {std::make_shared<GamePadLinkController>()};
}

GamePadLinkController::GamePadLinkController() : ControllerBase("gamepad-link", "Remote GamePad")
{
	m_is_calibrated = true;
	m_settings.axis.deadzone = 0.0f;
	m_settings.rotation.deadzone = 0.0f;
	m_settings.motion = true;
	m_settings.rumble = 1.0f;
}

bool GamePadLinkController::is_connected()
{
	return gamepad::live_input::ReadRemote().has_value();
}

ControllerState GamePadLinkController::raw_state()
{
	ControllerState result;
	if (const auto sample = gamepad::live_input::ReadRemote())
	{
		result.axis = {sample->sticks[0], sample->sticks[1]};
		result.rotation = {sample->sticks[2], sample->sticks[3]};
		for (uint32 i = 0; i < kWireButtons.size(); ++i)
			if (sample->hold & kWireButtons[i])
				result.buttons.SetButtonState(i, true);
		for (uint32 i = gamepad::link_buttons::Guide; i < gamepad::link_buttons::End; ++i)
			if (sample->link_buttons & gamepad::link_buttons::Bit(i))
				result.buttons.SetButtonState(i, true);
	}
	return result;
}

std::string GamePadLinkController::get_button_name(uint64 button) const
{
	if (button < kButtonNames.size())
		return std::string(kButtonNames[button]);
	if (button < kButtonNames.size() + kExtraNames.size())
		return std::string(kExtraNames[button - kButtonNames.size()]);
	return ControllerBase::get_button_name(button);
}

bool GamePadLinkController::has_position()
{
	const auto sample = gamepad::live_input::ReadRemote();
	return sample && sample->touching;
}

glm::vec2 GamePadLinkController::get_position()
{
	const auto sample = gamepad::live_input::ReadRemote();
	return sample ? glm::vec2{sample->touch[0], sample->touch[1]} : glm::vec2{};
}

MotionSample GamePadLinkController::get_motion_sample()
{
	std::scoped_lock lock(m_motion_mutex);
	const auto sample = gamepad::live_input::ReadRemote();
	if (!sample)
	{
		if (m_physical) { m_motion = {}; m_received_us = m_sequence = 0; }
		return {};
	}
	const auto now = std::chrono::steady_clock::now();
	if (sample->generation != m_generation || sample->physical != m_physical)
	{
		m_motion = {};
		m_generation = sample->generation;
		m_sequence = 0;
		m_previous = now;
		m_received_us = 0;
		m_physical = sample->physical;
	}
	if (sample->sequence != m_sequence)
	{
		float dt = std::clamp(std::chrono::duration<float>(now - m_previous).count(), 0.001f, 0.025f);
		if (sample->physical)
		{
			// Integrate elapsed report time, independently of guest polling jitter.
			dt = m_received_us && sample->received_us > m_received_us ?
				std::clamp(float(sample->received_us - m_received_us) / 1'000'000.0f, 0.001f, 0.1f) : 1.0f/120;
		}
		m_motion.processMotionSample(dt, sample->gyro[0], sample->gyro[1], sample->gyro[2],
			sample->acceleration[0], sample->acceleration[1], sample->acceleration[2], sample->physical);
		m_previous = now;
		m_received_us = sample->received_us;
		m_sequence = sample->sequence;
	}
	return m_motion.getMotionSample(false);
}

void GamePadLinkController::start_rumble()
{
	gamepad::live_input::SetRemoteRumble(get_settings().rumble > 0.0f);
}

void GamePadLinkController::stop_rumble()
{
	gamepad::live_input::SetRemoteRumble(false);
}

bool VerifyGamePadLinkProfile()
{
	const auto stage = [](const char* name) { std::fputs(name, stderr); std::fputc('\n', stderr); std::fflush(stderr); };
	if (!gamepad::capture_cadence::Verify()) return false;
	stage("profile check: 16 independent native Skylanders slots");
	{
		nsyshid::SkylanderUSB portal;
		if (!gamepad::link_amiibo::VerifySkylanderSlots(portal, [&](auto& data) {
			return portal.LoadSkylander(data.data(), nullptr);
		})) return false;
	}
	stage("profile check: microphone queue");
	{
		nsyshid::InfinityUSB base;
		stage("profile check: Infinity nine native character/disc positions");
		if (!gamepad::link_amiibo::VerifyInfinitySlots(base)) return false;
	}
	{
		nsyshid::DimensionsUSB portal;
		stage("profile check: LEGO seven positions and live writer-preserving moves");
		if (!gamepad::link_amiibo::VerifyDimensionsPortal(portal)) return false;
	}
	{
		gamepad::link_mic::Buffer buffer;
		std::array<uint8, gamepad::link_mic::Bytes> wire{};
		wire[0] = 0xfe; wire[1] = 0xff;
		const auto time = gamepad::link_mic::Buffer::Clock::now();
		std::array<sint16, 96> block{};
		buffer.Push(wire, time);
		buffer.Push(wire, time);
		if (!buffer.Read(block, time) || block[0] != -2 || block[1] ||
		    buffer.Read(block, time + std::chrono::milliseconds(121))) return false;
		buffer.Push(wire, time);
		buffer.Clear();
		if (buffer.Read(block, time)) return false;
	}
	stage("profile check: controller mapping");
	using namespace gamepad::live_input;
	using Pad = VPADController;
	GamePadLinkProvider provider;
	auto source = provider.get_controllers().front();
	Pad pad(0);
	{
		input::gamepad_link::Session<Pad> ownership;
		auto physical = std::make_shared<Pad>(0);
		auto sibling = std::make_shared<Pad>(1);
		unsigned created = 0;
		for (unsigned cycle = 0; cycle < 10000; ++cycle)
		{
			if (!ownership.Reconcile(true, [&] { ++created; return std::make_shared<Pad>(0); }) ||
				!ownership.Get() || ownership.Get(1) || ownership.Get() == physical || sibling->player_index() != 1) return false;
			if (!ownership.Reconcile(false, [] { return std::shared_ptr<Pad>{}; }) || ownership.Get()) return false;
		}
		if (created != 1 || physical->player_index() != 0) return false;
	}
	pad.add_controller(source);
	if (!pad.set_default_mapping(source) || source->is_connected()) return false;
	Open(true);
	struct CloseSession { ~CloseSession() { Close(); } } close;
	std::array<uint8, gamepad::InputReportSize> raw{};
	raw[2] = 0x80; // Cross / south
	raw[7] = 12; // Left X = 3072
	raw[9] = raw[11] = 8;
	raw[13] = 12; // Right Y = 3072
	gamepad::link_buttons::Write(raw.data(), gamepad::link_buttons::Bit(gamepad::link_buttons::Guide));
	if (!Begin(1) || !RemoteReport(raw) || !source->is_connected()) return false;
	stage("profile check: mapped state");
	const auto values = pad.ReadMappedState();
	if (!pad.is_home_down() || !pad.is_b_down() || pad.is_a_down() || values[Pad::kButtonId_StickL_Right] < 0.5f ||
	    values[Pad::kButtonId_StickR_Up] < 0.5f) return false;
	pad.set_mapping(Pad::kButtonId_A, source, kButton0);
	if (!pad.is_a_down()) return false;
	gamepad::link_buttons::Write(raw.data(), gamepad::link_buttons::Bit(gamepad::link_buttons::DigitalHome));
	if (!RemoteReport(raw)) return false;
	source->update_state();
	if (source->get_state().buttons.GetButtonState(kButton16) || !pad.is_home_down()) return false;
	source->start_rumble();
	if (!MotorOn()) return false;
	stage("profile check: release and reconnect");
	Disconnect();
	source->update_state();
	if (source->is_connected()) { stage("profile failure: source remains connected"); return false; }
	if (pad.is_home_down()) { stage("profile failure: HOME remains held"); return false; }
	if (pad.is_a_down()) { stage("profile failure: A remains held"); return false; }
	if (MotorOn()) { stage("profile failure: motor remains on"); return false; }
	if (!Release()) { stage("profile failure: release rejected"); return false; }
	if (!Begin(2)) { stage("profile failure: reconnect begin rejected"); return false; }
	if (!RemoteReport(raw)) { stage("profile failure: reconnect report rejected"); return false; }
	if (!source->is_connected()) { stage("profile failure: reconnect not attached"); return false; }
	if (MotorOn()) { stage("profile failure: reconnect motor unexpectedly on"); return false; }
	if (const auto path = std::getenv("DOUBLE_SHOT_CEMU_MAPPING_TEST_REPORT"))
	{
		std::ifstream input(path, std::ios::binary);
		if (!input.read(reinterpret_cast<char*>(raw.data()), raw.size()) || !RemoteReport(raw)) return false;
		// This report came from the receiver's actual remapping and swap controls.
		pad.set_mapping(Pad::kButtonId_A, source, kButton1);
		pad.ReadMappedState();
		if (!pad.is_a_down() || pad.is_b_down() || !source->has_position()) return false;
		const auto point = source->get_position();
		if (point.x < 0.999f || point.y < 0.999f) return false;
		VPADStatus_t touch{};pad.ReadTouchOnly(touch);
		if (touch.tpData.touch != kTpTouchOn || touch.tpData.x < 3970 || touch.tpData.y > 155) return false;
		stage("profile check: receiver remap -> native GamePad A/touch calibration passed");
	}
	if (const auto directory = std::getenv("DOUBLE_SHOT_CEMU_PHYSICAL_REPORT_DIR"))
	{
		const auto report = [&](const char* name) {
			std::ifstream file(std::filesystem::path(directory) / name, std::ios::binary);
			return bool(file.read(reinterpret_cast<char*>(raw.data()), raw.size())) && RemoteReport(raw);
		};
		if (!report("physical-home.bin")) return false;
		source->update_state();
		if (!PhysicalRemoteAttached() || !pad.is_home_down() || source->get_state().buttons.GetButtonState(kButton16)) return false;
		if (!report("physical-motion.bin") || !PhysicalRemoteAttached()) return false;
		source->update_state();
		const auto sample=ReadRemote();
		if (!sample || sample->acceleration[2]<0.99f || sample->gyro[0]<1.30f || sample->gyro[0]>1.32f ||
		    sample->gyro[1]>-1.30f || sample->gyro[1]<-1.32f || pad.is_home_down() || !pad.has_motion()) return false;
		auto& manager=InputManager::instance();
		struct StopInput { InputManager& value; ~StopInput(){value.Shutdown();} } stopInput{manager};
		VPADStatus_t status{};pad.VPADRead(status,{});
		if (!std::isfinite(float(status.gyroChange.x)) || std::abs(float(status.gyroChange.x))<0.01f ||
		    !std::isfinite(float(status.accMagnitude)) || float(status.accMagnitude)<0.9f) return false;
		stage("profile check: physical C5 raw HOME/IMU -> receiver report -> native HOME and guest VPAD motion passed");
		std::ifstream traces(std::filesystem::path(directory)/"physical-motion-traces.bin",std::ios::binary);
		for (unsigned scenario=0;scenario<8;++scenario)
		{
			unsigned axis{},frames{};float rate{};
			if (!traces.read(reinterpret_cast<char*>(&axis),4) || !traces.read(reinterpret_cast<char*>(&rate),4) ||
			    !traces.read(reinterpret_cast<char*>(&frames),4) || axis>2 || frames>600) return false;
			WiiUMotionHandler fusion;
			float worst=0;
			for (unsigned frame=0;frame<=frames;++frame)
			{
				if (!traces.read(reinterpret_cast<char*>(raw.data()),raw.size()) || !RemoteReport(raw)) return false;
				const auto input=ReadRemote();if (!input || !input->physical) return false;
				fusion.processMotionSample(1.0f/120,input->gyro[0],input->gyro[1],input->gyro[2],
					input->acceleration[0],input->acceleration[1],input->acceleration[2],input->physical);
				auto motion=fusion.getMotionSample(false);
				float matrix[9],change[3];motion.getVPADAttitudeMatrix(matrix);motion.getVPADGyroChange(change);
				const float angle=rate*frame/120, c=std::cos(angle), s=std::sin(angle);
				// Independently derived VPAD matrices for a level pad rotated about
				// pitch, yaw and roll. Neutral is identity in the guest's basis.
				const std::array<float,9> expected=axis==0?std::array<float,9>{1,0,0,0,c,-s,0,s,c}:
					axis==1?std::array<float,9>{c,0,s,0,1,0,-s,0,c}:std::array<float,9>{c,s,0,-s,c,0,0,0,1};
				for (unsigned i=0;i<9;++i){if (!std::isfinite(matrix[i])) return false;worst=std::max(worst,std::abs(matrix[i]-expected[i]));}
				for (unsigned i=0;i<3;++i)
				{
					const float wanted=frame && i==axis?rate*(axis==2?1:-1)/(2*3.14159265359f):0;
					if (std::abs(change[i]-wanted)>0.0001f) return false;
				}
			}
			std::fprintf(stderr,"physical motion trace %u: axis=%u rate=%.5f frames=%u max_matrix_error=%.6f\n",scenario,axis,rate,frames,worst);
			if (worst>0.015f) return false;
		}
		stage("profile check: +/-90-degree pitch/yaw/roll, slow yaw and stationary VPAD matrices passed");
	}
	return true;
}
