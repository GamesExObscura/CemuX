// Opt-in private diagnostic. Never loaded or armed by normal launchers.
#pragma once
#include "Cafe/CafeSystem.h"
#include "Cafe/OS/libs/coreinit/HomeSession.h"
#include "Common/RenderDocApp.h"
#include <cstdlib>
#if defined(_WIN32)
#include <Windows.h>
#endif

namespace MarioKartLightingCapture
{
inline RENDERDOC_API_1_6_0* api = nullptr;
inline bool capturing = false;
inline unsigned textures = 0;
inline unsigned saved = 0;

inline bool Enabled()
{
    static const bool armed = std::getenv("DOUBLE_SHOT_MK8_LIGHT_CAPTURE") != nullptr;
    return armed && saved < 12 && coreinit::NativeHomeSession::UsesPhysicalGamePad() &&
        CafeSystem::GetForegroundTitleId() == 0x000500001010ec00ull &&
        CafeSystem::GetForegroundTitleVersion() == 81 && CafeSystem::GetRPXHashUpdated() == 0xcc0c4c33;
}

inline void BeforeTexture(unsigned format, unsigned width, unsigned height, unsigned depth, unsigned levels)
{
    if (!Enabled() || format != 0x816 || (width != 16 && width != 32) || height != width || depth > 6 || levels > 2)
        return;
#if defined(_WIN32)
    if (!api)
    {
        const auto module = GetModuleHandleW(L"renderdoc.dll");
        if (!module) return;
        const auto getAPI = reinterpret_cast<pRENDERDOC_GetAPI>(GetProcAddress(module, "RENDERDOC_GetAPI"));
        if (!getAPI || !getAPI(eRENDERDOC_API_Version_1_6_0, reinterpret_cast<void**>(&api))) return;
    }
    if (!capturing)
    {
        if (api->IsFrameCapturing()) return;
        api->StartFrameCapture(nullptr, nullptr);
        capturing = api->IsFrameCapturing() != 0;
        textures = 0;
    }
    if (capturing) ++textures;
#endif
}

inline void AfterPresent()
{
    if (!capturing || !api) return;
    // Course initialization allocates a batch of character/scene lightmaps.
    // Discard small menu/object batches so the capture budget reaches all GP races.
    if (textures >= 64)
    {
        api->SetCaptureTitle("Mario Kart 8 lighting generation");
        const auto ok = api->EndFrameCapture(nullptr, nullptr);
        cemuLog_log(LogType::Force, "[MK8:LIGHT-CAPTURE] textures={} saved={} capture={}", textures, ok, saved + 1);
        if (ok) ++saved;
    }
    else
        api->DiscardFrameCapture(nullptr, nullptr);
    capturing = false;
    textures = 0;
}
}
