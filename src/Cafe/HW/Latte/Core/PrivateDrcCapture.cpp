// SPDX-License-Identifier: GPL-2.0-only
#include "Cafe/HW/Latte/Core/PrivateDrcCapture.h"
#include "Cafe/HW/Latte/Core/PrivateVideoColor.h"
#ifdef CEMUX_ALLY_DOUBLE_SHOT_TUNED
#include "LinkCaptureCadence.h"
#endif
#include "Cafe/HW/Latte/Core/Latte.h"
#include "Cafe/HW/Latte/Renderer/Vulkan/VulkanRenderer.h"
#include "Cafe/HW/Latte/Renderer/Vulkan/VulkanTextureReadback.h"
#include "Cafe/HW/Latte/Renderer/Vulkan/LatteTextureVk.h"
#include "DrhEncoder.h"
#include "PhysicalCaptureMailbox.h"
#ifdef CEMUX_PRIVATE_DRC_LIVE
#include "LiveDrcPreview.h"
#endif
#ifdef CEMUX_PRIVATE_CAFEPAD_HOME
#include "CafePadHomeStream.h"
#include "Cafe/OS/libs/coreinit/HomeSession.h"
#endif
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <thread>

namespace PrivateDrcCapture
{
namespace
{
using namespace gamepad::drh_record;
using Clock = std::chrono::steady_clock;
constexpr unsigned kDefaultFrames = 12;
#ifdef CEMUX_PRIVATE_DRC_BIDI
constexpr unsigned kMaxFrames = 1600;
#else
constexpr unsigned kMaxFrames = 240;
#endif
constexpr unsigned kMaxWidth = 1920, kMaxHeight = 1080;
constexpr std::size_t kMaxBytes = kMaxWidth * kMaxHeight * 4;

enum class Gamma { None, ToLinear, ToSRGB };
struct Frame
{
	unsigned width, height;
	bool osScreen, padWindow, packed10, packed11;
	Gamma gamma;
	bool physical{};
	std::int64_t timeUs;
	std::size_t Size() const { return std::size_t(width) * height * 4; }
};

struct CaptureMetrics {
	struct Event {std::int64_t time,captured;const char* stage;};
	std::array<Event,65536> events{};std::atomic_uint eventCount{};
	void Note(const char* stage,std::int64_t captured=0){const auto i=eventCount.fetch_add(1);if(i<events.size())events[i]={std::chrono::duration_cast<std::chrono::microseconds>(Clock::now().time_since_epoch()).count(),captured,stage};}
	std::atomic_uint64_t observeLast{},observeGapMax{},readbackAgeMax{},conversionMax{},submitAgeMax{},mailboxReplaced{};
	static void Max(std::atomic_uint64_t& value,std::uint64_t sample){auto old=value.load();while(sample>old&&!value.compare_exchange_weak(old,sample)){};}
	void Save(const std::filesystem::path& dir){
		if(!observeLast)return;
		std::ofstream out(dir/"physical-capture-stages.txt");
		out<<"observe_gap_max_us="<<observeGapMax<<"\nreadback_age_max_us="<<readbackAgeMax
		   <<"\nconversion_max_us="<<conversionMax<<"\nsubmit_age_max_us="<<submitAgeMax
		   <<"\npending_replacements="<<mailboxReplaced<<"\nphysical_only=1\n";
		std::ofstream trace(dir/"physical-capture-stages.csv");trace<<"stage,time_us,captured_us\n";
		for(unsigned i=0;i<std::min<unsigned>(eventCount,events.size());++i)trace<<events[i].stage<<','<<events[i].time<<','<<events[i].captured<<'\n';
	}
} s_captureMetrics;

void Convert(const uint8* rgba, const Frame& frame, std::span<uint8> yuv)
{
	constexpr unsigned visible = 854;
	std::array<int, 256> color{};
	for (unsigned i = 0; i < color.size(); ++i)
	{
		const double v = i / 255.0;
		if (frame.gamma == Gamma::ToLinear)
			color[i] = std::lround(255.0 * (v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4)));
		else if (frame.gamma == Gamma::ToSRGB)
			color[i] = std::lround(255.0 * (v <= 0.0031308 ? v * 12.92 : 1.055 * std::pow(v, 1.0 / 2.4) - 0.055));
		else
			color[i] = i;
	}
	auto* yPlane = yuv.data();
	auto* uPlane = yPlane + Width * Height;
	auto* vPlane = uPlane + Width * Height / 4;
	for (unsigned y = 0; y < Height; y += 2)
	{
		for (unsigned x = 0; x < visible; x += 2)
		{
			int sumR = 0, sumG = 0, sumB = 0;
			for (unsigned dy = 0; dy < 2; ++dy)
				for (unsigned dx = 0; dx < 2; ++dx)
				{
					const auto* p = rgba + ((y + dy) * frame.height / Height * frame.width + (x + dx) * frame.width / visible) * 4;
					unsigned red = p[0], green = p[1], blue = p[2];
					if (frame.packed10)
					{
						uint32 bits;
						std::memcpy(&bits, p, sizeof(bits));
						const auto to8 = [](uint32 component) { return ((component & 1023) * 255 + 511) / 1023; };
						red = to8(bits); green = to8(bits >> 10); blue = to8(bits >> 20);
					}
					else if(frame.packed11){uint32 bits;std::memcpy(&bits,p,sizeof(bits));const auto rgb=gamepad::video_color::UnpackR11G11B10(bits);red=rgb[0];green=rgb[1];blue=rgb[2];}
					const int r = color[red], g = color[green], b = color[blue];
					yPlane[(y + dy) * Width + x + dx] = 16 + ((66 * r + 129 * g + 25 * b + 128) >> 8);
					sumR += r; sumG += g; sumB += b;
				}
			const auto chroma = (y / 2) * (Width / 2) + x / 2;
			uPlane[chroma] = 128 + ((-38 * sumR - 74 * sumG + 112 * sumB + 512) >> 10);
			vPlane[chroma] = 128 + ((112 * sumR - 94 * sumG - 18 * sumB + 512) >> 10);
		}
		for (auto* row : {yPlane + y * Width, yPlane + (y + 1) * Width})
			std::fill(row + visible, row + Width, row[visible - 1]);
		for (auto* row : {uPlane + (y / 2) * (Width / 2), vPlane + (y / 2) * (Width / 2)})
			std::fill(row + visible / 2, row + Width / 2, row[visible / 2 - 1]);
	}
}

class Recorder
{
public:
	Recorder(const wchar_t* path, unsigned limit, bool live) : m_live(live),m_thread([this, dir = std::filesystem::path(path), limit, live] { Run(dir, limit, live); m_ready=false; m_exited=true; }) {}
#ifdef CEMUX_PRIVATE_CAFEPAD_HOME
	explicit Recorder(gamepad::home_stream::Channel applet) : m_thread([this, applet = std::move(applet)] { RunApplet(applet); }) {}
#endif
	~Recorder()
	{
		{ std::lock_guard lock(m_lock); m_stop = true; }
		m_wake.notify_one();
		m_thread.join();
	}
	bool Cancelled() const { return m_live && m_ticket.Cancelled(); }
	bool Retired() const { return Cancelled() && m_exited; }
	bool Available() const { return m_ready && !m_busy && !Cancelled(); }
	void Push(const Frame& frame, const uint8* rgba)
	{
		if(frame.physical&&m_live){
			if(!m_ready)return;
			if(m_physical.Pending())++s_captureMetrics.mailboxReplaced;
			if(m_physical.Push(frame,std::span(rgba,frame.Size())))m_wake.notify_one();
			return;
		}
		std::unique_lock lock(m_lock, std::try_to_lock);
		if (!lock || !Available())
			return;
		m_busy = true;
		std::memcpy(m_rgba.data(), rgba, frame.Size());
		m_frame = frame;
		lock.unlock();
		m_wake.notify_one();
	}
private:
#ifdef CEMUX_PRIVATE_CAFEPAD_HOME
	void RunApplet(const gamepad::home_stream::Channel& applet)
	{
		try
		{
			std::vector<uint8> yuv(PictureBytes);
			m_rgba.resize(kMaxBytes);
			m_ready = true;
			for (;;)
			{
				std::unique_lock lock(m_lock);
				m_wake.wait(lock, [&] { return m_stop || m_frame.has_value(); });
				if (m_stop) break;
				const auto frame = *std::exchange(m_frame, {});
				lock.unlock();
				if (applet->view->requested.load())
				{
					Convert(m_rgba.data(), frame, yuv);
					applet->view->Write(yuv);
				}
				m_busy = false;
			}
		}
		catch (const std::exception& e) { cemuLog_log(LogType::Force, "CafePad HOME scanout stopped: {}", e.what()); }
		m_ready = false;
	}
#endif
#ifdef CEMUX_PRIVATE_DRC_LIVE
	void RunLive(const std::filesystem::path& dir, unsigned limit)
	{
		struct SaveMetrics {const std::filesystem::path& path;~SaveMetrics(){try{s_captureMetrics.Save(path);}catch(...){}}} saveMetrics{dir};
		std::ofstream progress(dir / "live-progress.csv");
		if (!progress) throw std::runtime_error("Cannot open live progress log");
		progress << "received,wall_us\n" << std::flush;
#ifdef CEMUX_PRIVATE_DRC_BIDI
		if (Cancelled()) return;
		const auto enabled = [](const wchar_t* key) {
			wchar_t* p{}; size_t n{};
			_wdupenv_s(&p, &n, key);
			const bool result = p && n == 2 && p[0] == L'1';
			std::free(p);
			return result;
		};
		const bool bidi = enabled(L"CEMUX_OFFLINE_DRC_BIDI");
		const bool faults = enabled(L"CEMUX_OFFLINE_DRC_FAULTS");
		std::filesystem::path lan;
#ifdef CEMUX_PRIVATE_DRC_ALLY
		if (_wgetenv(L"CEMUX_ALLY_BIND")) lan = dir;
#endif
		if (Cancelled()) return;
		gamepad::LiveDrcPreview preview(limit, true, bidi, faults, lan);
#elif defined(CEMUX_PRIVATE_DRC_LIVE_AUDIO)
		gamepad::LiveDrcPreview preview(limit, true);
#else
		gamepad::LiveDrcPreview preview(limit);
#endif
		std::vector<uint8> yuv(PictureBytes);
		m_rgba.resize(kMaxBytes);
		m_ready = true;
		unsigned published = 0;
		for (;;)
		{
			// Unwind the preview on this worker. Its input/audio leases and
			// listener close here, never on wx or the GPU submission thread.
			if (Cancelled()) return;
			const bool finished = preview.Done();
			if (const auto received = preview.Received(); received != published)
			{
				published = received;
				progress << received << ',' << std::chrono::duration_cast<std::chrono::microseconds>(
					Clock::now().time_since_epoch()).count() << '\n' << std::flush;
				if (!progress) throw std::runtime_error("Could not write live progress");
			}
			if (finished) break;
#ifdef CEMUX_PRIVATE_CAFEPAD_HOME
			if (const auto applet = gamepad::home_stream::host.load())
			{
				std::unique_lock lock(m_lock);
				if (m_stop) return;
					if (std::exchange(m_frame, {})) m_busy = false;
					m_physical.Clear();
				lock.unlock();
				if (applet->view->Read(yuv))
				{
					if (preview.Submit(yuv, std::chrono::duration_cast<std::chrono::microseconds>(Clock::now().time_since_epoch()).count()) && !m_appletFrame)
					{
						m_appletFrame = true;
						cemuLog_log(LogType::Force, "CafePad HOME: native GamePad frame entered the stream");
					}
				}
				std::this_thread::sleep_for(std::chrono::milliseconds(3));
				continue;
			}
#endif
			std::optional<Frame> frame;
			{
				std::unique_lock lock(m_lock);
				m_wake.wait_for(lock, std::chrono::milliseconds(20), [&] { return m_stop || m_frame.has_value() || m_physical.Pending(); });
				if (m_stop) return;
				Frame latest{};
				if(m_physical.Take(latest))frame=latest;else frame = std::exchange(m_frame, {});
			}
			if (!frame) continue;
			const auto conversionBegin=Clock::now();
			if(frame->physical!=m_priority){SetThreadPriority(GetCurrentThread(),frame->physical?THREAD_PRIORITY_ABOVE_NORMAL:THREAD_PRIORITY_NORMAL);m_priority=frame->physical;}
			Convert(frame->physical?m_physical.Working().data():m_rgba.data(), *frame, yuv);
			if(frame->physical){
				s_captureMetrics.Note("converted",frame->timeUs);
				CaptureMetrics::Max(s_captureMetrics.conversionMax,std::chrono::duration_cast<std::chrono::microseconds>(Clock::now()-conversionBegin).count());
				CaptureMetrics::Max(s_captureMetrics.submitAgeMax,std::chrono::duration_cast<std::chrono::microseconds>(Clock::now().time_since_epoch()).count()-frame->timeUs);
			}
#ifdef CEMUX_PRIVATE_CAFEPAD_HOME
			if (preview.Submit(yuv, frame->timeUs) && std::exchange(m_appletFrame, false))
				cemuLog_log(LogType::Force, "CafePad HOME: game GamePad frame returned to the stream");
#else
			preview.Submit(yuv, frame->timeUs);
#endif
			m_busy = false;
		}
		m_ready = false;
		preview.Save(dir);
		std::ofstream(dir / "complete.txt") << limit << '\n';
	}
#endif
	void Run(std::filesystem::path dir, unsigned limit, bool live)
	{
		try
		{
			if (!dir.is_absolute()) throw std::runtime_error("Capture directory must be absolute");
			bool created = std::filesystem::create_directory(dir);
#ifdef CEMUX_ALLY_DOUBLE_SHOT_TUNED
			if (!created && live && _wgetenv(L"CEMUX_ALLY_BIND"))
			{
				// The game-list replacement and later titles inherit the same private host settings.
				dir += fmt::format("-{}-{}", GetCurrentProcessId(), GetTickCount64());
				created = std::filesystem::create_directory(dir);
				if (created) cemuLog_log(LogType::Force, "Double Shot: restarted listener evidence in {}", _pathToUtf8(dir));
			}
#endif
			if (!created)
				throw std::runtime_error("Capture directory must be absolute and not already exist");
#ifdef CEMUX_PRIVATE_DRC_LIVE
			if (live) return RunLive(dir, limit);
#else
			(void)live;
#endif
			std::ofstream encoded(dir / "gamepad.gpe1", std::ios::binary);
			std::ofstream input(dir / "input.i420", std::ios::binary);
			std::ofstream reference(dir / "encoder.i420", std::ios::binary);
			std::ofstream frames(dir / "frames.csv");
			if (!encoded || !input || !reference || !frames)
				throw std::runtime_error("Cannot open capture outputs");
			frames << "picture,source,width,height,pad_window,steady_us,idr\n";
			gamepad::DrhEncoder encoder;
			std::vector<uint8> yuv(PictureBytes);
			m_rgba.resize(kMaxBytes);
			m_ready = true;
			unsigned count = 0;
			while (count < limit)
			{
				Frame frame;
				{
					std::unique_lock lock(m_lock);
					m_wake.wait(lock, [&] { return m_stop || m_frame.has_value(); });
					if (!m_frame)
						break;
					frame = *std::exchange(m_frame, {});
				}
				Convert(m_rgba.data(), frame, yuv);
				const auto picture = count + 1;
				const auto result = encoder.Encode(yuv, picture, count);
				Write(encoded, result.record.idr, result.record.View());
				input.write(reinterpret_cast<const char*>(yuv.data()), yuv.size());
				encoder.WriteReconstruction(reference);
				frames << picture << ',' << (frame.osScreen ? "OSScreen" : "GX2") << ',' << frame.width << ','
					<< frame.height << ',' << frame.padWindow << ',' << frame.timeUs << ',' << result.record.idr << '\n';
				if (!input || !frames)
					throw std::runtime_error("Could not write capture evidence");
				if (++count == limit)
					m_ready = false;
				m_busy = false;
			}
			m_ready = false;
			encoded.close(); input.close(); reference.close(); frames.close();
			if (!encoded || !input || !reference || !frames)
				throw std::runtime_error("Could not close capture outputs");
			if (count == limit)
				std::ofstream(dir / "complete.txt") << count << '\n';
		}
		catch (const std::exception& e)
		{
			m_ready = false;
			cemuLog_log(LogType::Force, "Private DRC capture stopped: {}", e.what());
		}
	}
	std::mutex m_lock;
	std::condition_variable m_wake;
	std::vector<uint8> m_rgba;
	std::optional<Frame> m_frame;
	std::atomic_bool m_ready{}, m_busy{};
	bool m_stop{};
	const bool m_live{};
	const LiveTicket m_ticket{};
	std::atomic_bool m_exited{};
	bool m_priority{};
	doubleshot::capture::LatestRgba<Frame> m_physical{kMaxBytes};
#ifdef CEMUX_PRIVATE_CAFEPAD_HOME
	bool m_appletFrame{};
#endif
	std::thread m_thread;
};

std::unique_ptr<Recorder> s_recorder;
std::unique_ptr<LatteTextureReadbackInfoVk> s_readback;
Frame s_frame{};
VkBuffer s_buffer{};
VkDeviceMemory s_memory{};
void* s_mapped{};
Clock::time_point s_next{};
bool s_attempted{};

unsigned CaptureSetting(const wchar_t* key, unsigned fallback, unsigned minimum, unsigned maximum)
{
	const auto* value = _wgetenv(key);
	if (!value)
		return fallback;
	unsigned number = 0;
	for (const auto* p = value; *p; ++p)
	{
		if (*p < L'0' || *p > L'9' || number > maximum / 10)
			throw std::runtime_error("Invalid private DRC capture setting");
		number = number * 10 + (*p - L'0');
	}
	if (!*value || number < minimum || number > maximum)
		throw std::runtime_error("Private DRC capture setting out of range");
	return number;
}

bool AllocateStaging(VulkanRenderer& renderer)
{
	const auto device = renderer.GetLogicalDevice();
	VkBufferCreateInfo bufferInfo{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
	bufferInfo.size = kMaxBytes;
	bufferInfo.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
	bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
	VkBuffer buffer{};
	if (vkCreateBuffer(device, &bufferInfo, nullptr, &buffer) != VK_SUCCESS)
		return false;
	VkMemoryRequirements requirements;
	vkGetBufferMemoryRequirements(device, buffer, &requirements);
	VkMemoryAllocateInfo allocation{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
	allocation.allocationSize = requirements.size;
	VkDeviceMemory memory{};
	if (!renderer.GetMemoryManager()->FindMemoryType(requirements.memoryTypeBits,
		VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, allocation.memoryTypeIndex) ||
		vkAllocateMemory(device, &allocation, nullptr, &memory) != VK_SUCCESS)
	{
		vkDestroyBuffer(device, buffer, nullptr);
		return false;
	}
	void* mapped{};
	if (vkBindBufferMemory(device, buffer, memory, 0) != VK_SUCCESS ||
		vkMapMemory(device, memory, 0, VK_WHOLE_SIZE, 0, &mapped) != VK_SUCCESS)
	{
		vkDestroyBuffer(device, buffer, nullptr);
		vkFreeMemory(device, memory, nullptr);
		return false;
	}
	s_buffer = buffer;
	s_memory = memory;
	s_mapped = mapped;
	return true;
}
}

void Poll()
{
	if (!s_readback)
	{
		if (s_recorder && s_recorder->Retired())
		{
			s_recorder.reset();
			s_attempted = false;
		}
		return;
	}
	if (!s_readback->IsFinished())
		VulkanRenderer::GetInstance()->ProcessFinishedCommandBuffers();
	if (!s_readback->IsFinished())
		return;
	if(s_frame.physical){s_captureMetrics.Note("ready",s_frame.timeUs);CaptureMetrics::Max(s_captureMetrics.readbackAgeMax,std::chrono::duration_cast<std::chrono::microseconds>(Clock::now().time_since_epoch()).count()-s_frame.timeUs);}
	if (s_recorder && !s_recorder->Cancelled()) s_recorder->Push(s_frame, s_readback->GetData());
	s_readback.reset();
}

std::wstring CapturePath(const wchar_t* name)
{
	wchar_t* value{};
	size_t size{};
	if (_wdupenv_s(&value, &size, name)) return {};
	std::unique_ptr<wchar_t, decltype(&std::free)> owned(value, &std::free);
	return value ? std::wstring(value) : std::wstring{};
}

void Observe(LatteTextureView* view, bool osScreen)
{
	const auto capturePath = CapturePath(L"CEMUX_OFFLINE_DRC_CAPTURE");
#ifdef CEMUX_PRIVATE_DRC_LIVE
	const auto livePath = CapturePath(L"CEMUX_OFFLINE_DRC_LIVE");
#else
	const std::wstring livePath;
#endif
	const bool live = !livePath.empty();
	const auto& path = live ? livePath : capturePath;
#ifdef CEMUX_PRIVATE_CAFEPAD_HOME
	const auto applet = gamepad::home_stream::applet.load();
	if (!applet && (path.empty() || gamepad::home_stream::host.load()))
		return;
	if (applet && !applet->view->requested.load())
		return;
	if (g_renderer->GetType() != RendererAPI::Vulkan)
		return;
#else
	if (path.empty() || g_renderer->GetType() != RendererAPI::Vulkan)
		return;
#endif
	auto* renderer = VulkanRenderer::GetInstance();
	bool physical=false;
#ifdef CEMUX_PRIVATE_CAFEPAD_HOME
	physical=coreinit::NativeHomeSession::UsesPhysicalGamePad();
#endif
	if(physical){
		const auto at=std::chrono::duration_cast<std::chrono::microseconds>(Clock::now().time_since_epoch()).count();
		const auto before=s_captureMetrics.observeLast.exchange(at);if(before)CaptureMetrics::Max(s_captureMetrics.observeGapMax,at-before);
		s_captureMetrics.Note("observe");
	}
	Poll();
	if (!s_attempted)
	{
		s_attempted = true;
		try
		{
#ifdef CEMUX_PRIVATE_CAFEPAD_HOME
			if (applet) s_recorder = std::make_unique<Recorder>(applet);
			else
#endif
			{
			if (live && !capturePath.empty()) throw std::runtime_error("Live and recorded modes are mutually exclusive");
			const auto count = CaptureSetting(L"CEMUX_OFFLINE_DRC_FRAMES", kDefaultFrames, 1, kMaxFrames);
			const auto warmup = CaptureSetting(L"CEMUX_OFFLINE_DRC_WARMUP_MS", 0, 0, 300000);
			s_next = Clock::now() + std::chrono::milliseconds(warmup);
			s_recorder = std::make_unique<Recorder>(path.c_str(), count, live);
			}
		}
		catch (const std::exception& e) { cemuLog_log(LogType::Force, "Private DRC capture unavailable: {}", e.what()); }
	}
	const auto now = Clock::now();
	const auto nowUs = std::chrono::duration_cast<std::chrono::microseconds>(now.time_since_epoch()).count();
	const auto nextUs = std::chrono::duration_cast<std::chrono::microseconds>(s_next.time_since_epoch()).count();
	std::int64_t capturePeriod=33333;
#ifdef CEMUX_PRIVATE_CAFEPAD_HOME
	if(coreinit::NativeHomeSession::UsesPhysicalGamePad())capturePeriod=16683;
#endif
#ifdef CEMUX_ALLY_DOUBLE_SHOT_TUNED
	const bool captureDue = gamepad::capture_cadence::Due(nowUs, nextUs);
#else
	const bool captureDue = now >= s_next;
#endif
	// Poll hands a completed staging buffer to the conversion thread. Start the
	// next GPU transfer immediately; waiting for conversion here skips another
	// scanout and turns a 60-Hz source into roughly 30-Hz capture.
	if (!s_recorder || s_recorder->Cancelled() || s_readback || !captureDue)
		return;
	auto* texture = static_cast<LatteTextureVk*>(view->baseTexture);
	if (texture->isDepth ||
		texture->dim != Latte::E_DIM::DIM_2D || view->firstMip || view->firstSlice ||
		!texture->width || !texture->height || texture->width > kMaxWidth || texture->height > kMaxHeight)
		return;
	const bool srgb = view->format == Latte::E_GX2SURFFMT::R8_G8_B8_A8_SRGB;
	const bool packed10 = view->format == Latte::E_GX2SURFFMT::R10_G10_B10_A2_UNORM;
	const bool packed11 = view->format == Latte::E_GX2SURFFMT::R11_G11_B10_FLOAT;
	const auto expected = packed11 ? VK_FORMAT_B10G11R11_UFLOAT_PACK32 : packed10 ? VK_FORMAT_A2B10G10R10_UNORM_PACK32 :
		(srgb ? VK_FORMAT_R8G8B8A8_SRGB : VK_FORMAT_R8G8B8A8_UNORM);
	if ((!packed10 && !packed11 && !srgb && view->format != Latte::E_GX2SURFFMT::R8_G8_B8_A8_UNORM) || texture->GetFormat() != expected)
		return;
	sint32 width, height;
	texture->GetEffectiveSize(width, height, 0);
	if (width != texture->width || height != texture->height)
		return;
	// Presentation resolves newer aliased data even when the source view already exists.
	LatteTexture_UpdateDataToLatest(texture);
	if(physical)s_captureMetrics.Note("resolved");
	if (!texture->GetImageObj() || !texture->GetImageObj()->m_image)
		return;
	LatteTC_MarkTextureStillInUse(texture);
	if (!s_mapped && !AllocateStaging(*renderer))
	{
		cemuLog_log(LogType::Force, "Private DRC capture could not map staging memory");
		return Finish(*renderer);
	}
	s_frame = {unsigned(width), unsigned(height), osScreen, renderer->IsPadWindowActive(), packed10,packed11,
		srgb == LatteGPUState.drcBufferUsesSRGB ? Gamma::None : (srgb ? Gamma::ToLinear : Gamma::ToSRGB),physical,
		std::chrono::duration_cast<std::chrono::microseconds>(now.time_since_epoch()).count()};
#ifdef CEMUX_ALLY_DOUBLE_SHOT_TUNED
	s_next = Clock::time_point(std::chrono::microseconds(gamepad::capture_cadence::Advance(nowUs, nextUs,capturePeriod)));
#else
	s_next = now + std::chrono::microseconds(33333);
#endif
	s_readback = std::make_unique<LatteTextureReadbackInfoVk>(renderer->GetLogicalDevice(), view, uint32(s_frame.Size()));
	s_readback->SetBuffer(s_buffer, static_cast<uint8*>(s_mapped), 0);
	s_readback->StartTransfer();
	if(physical)s_captureMetrics.Note("queued",s_frame.timeUs);
	// Queue submission does not wait for the GPU. Finish this frame's capture
	// commands before the emulation thread can enter a long transition workload.
	if(physical)renderer->SubmitCommandBuffer();
}

void ObserveTv(){if(s_captureMetrics.observeLast)s_captureMetrics.Note("tv");}

void Finish(VulkanRenderer& renderer)
{
	// Normal teardown calls this after the renderer's existing queue drain.
	Poll();
	s_readback.reset();
	if (s_mapped)
		vkUnmapMemory(renderer.GetLogicalDevice(), s_memory);
	if (s_buffer)
		renderer.GetMemoryManager()->DeleteBuffer(s_buffer, s_memory);
	s_mapped = nullptr;
	s_recorder.reset();
	s_buffer = {}; s_memory = {}; s_attempted = false;
}
}
