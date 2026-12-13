#pragma once
#include "Cafe/CafeSystem.h"
#include "Cafe/GraphicPack/GraphicPack2.h"
#include "StarFoxDepthPolicy.h"
#include "MarioKartPositionPrecision.h"
#include "Cafe/OS/libs/coreinit/HomeSession.h"
#include <cstdlib>

namespace StarFoxNativeDepth
{
inline bool deviceEnabled = false;
// Latch the device mode with the renderer, so a setup/reconnect cannot pair
// cached shaders using one clip convention with pipelines using another.
inline bool physicalModeAtDeviceStart = false;

inline bool IsTarget()
{
    return IsTarget(CafeSystem::GetForegroundTitleId(), CafeSystem::GetForegroundTitleVersion(),
        CafeSystem::GetRPXHashUpdated());
}

inline bool MarioKartPhysical()
{
    return physicalModeAtDeviceStart && CafeSystem::GetForegroundTitleId() == 0x000500001010ec00ull &&
        CafeSystem::GetForegroundTitleVersion() == 81 && CafeSystem::GetRPXHashUpdated() == 0xcc0c4c33;
}

inline bool MarioKartCapturedPipeline()
{
    static const bool legacy = std::getenv("DOUBLE_SHOT_MK8_LEGACY_PIPELINE") != nullptr;
    return !legacy && MarioKartPhysical();
}

inline bool MarioKartPrecisePositions()
{
    static const bool legacy=std::getenv("DOUBLE_SHOT_MK8_LEGACY_POSITION")!=nullptr;
    return !legacy && MarioKartPositionPrecision::Enabled(physicalModeAtDeviceStart,
        !GraphicPack2::GetActiveGraphicPacks().empty(),CafeSystem::GetForegroundTitleId(),
        CafeSystem::GetForegroundTitleVersion(),CafeSystem::GetRPXHashUpdated());
}

inline bool Enabled()
{
    // Custom pack shaders may already remap depth; keep their pipeline convention unchanged.
    const bool packs = !GraphicPack2::GetActiveGraphicPacks().empty();
    if(UseNativeDepth(deviceEnabled, packs, CafeSystem::GetForegroundTitleId(),
        CafeSystem::GetForegroundTitleVersion(), CafeSystem::GetRPXHashUpdated()))return true;
    static const bool legacyMarioKart = std::getenv("DOUBLE_SHOT_MK8_LEGACY_DEPTH") != nullptr;
    // Retain the precision experiment for explicit tests; it has not established
    // a fix for the reported artifacts and is not enabled in normal sessions.
    static const bool probeMarioKart = std::getenv("DOUBLE_SHOT_MK8_NATIVE_CLIP") != nullptr;
    return deviceEnabled && !packs && !legacyMarioKart && probeMarioKart && MarioKartPhysical();
}

inline void SaltShaderKey(uint64& key,bool precisePosition=false)
{
    key = ShaderKey(key, Enabled());
    key = MarioKartPositionPrecision::ShaderKey(key,precisePosition);
}
}
