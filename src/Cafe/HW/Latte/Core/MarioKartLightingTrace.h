#pragma once
#include "Cafe/CafeSystem.h"
#include "Cafe/OS/libs/coreinit/HomeSession.h"
#include <cstdlib>
namespace MarioKartLightingTrace
{
inline bool Enabled(const LatteTexture* t)
{
    static const bool trace = std::getenv("DOUBLE_SHOT_MK8_LIGHT_TRACE") != nullptr;
    return trace && coreinit::NativeHomeSession::UsesPhysicalGamePad() &&
        CafeSystem::GetForegroundTitleId() == 0x000500001010ec00ull &&
        CafeSystem::GetForegroundTitleVersion() == 81 && CafeSystem::GetRPXHashUpdated() == 0xcc0c4c33 &&
        t->format == Latte::E_GX2SURFFMT::R11_G11_B10_FLOAT &&
        (t->width == 16 || t->width == 32) && t->width == t->height && t->depth <= 6;
}
inline void Write(LatteTexture* t, unsigned slice, unsigned mip, uint64 event)
{
    static unsigned count=0;
    if (!Enabled(t) || count++ >= 16000) return;
    auto* i=t->GetSliceMipArrayEntry(slice,mip);
    cemuLog_log(LogType::Force,"[MK8:LIGHT-WRITE] frame={} event={} id={} base={:08x} mipbase={:08x} size={}x{} depth={} levels={} slice={} mip={} addr={:08x}-{:08x} pitch={} tm={} sw={:x}",
        LatteGPUState.frameCounter,event,t->globalListIndex,t->physAddress,t->physMipAddress,t->width,t->height,t->depth,t->mipLevels,slice,mip,i->addrStart,i->addrEnd,i->pitch,(uint32)i->tileMode,t->swizzle);
}
inline void Sync(LatteTexture* s,int ss,int sm,LatteTexture* d,int ds,int dm)
{
    static unsigned count=0;
    if ((!Enabled(s)&&!Enabled(d)) || count++>=16000) return;
    auto* si=s->GetSliceMipArrayEntry(ss,sm);auto* di=d->GetSliceMipArrayEntry(ds,dm);
    cemuLog_log(LogType::Force,"[MK8:LIGHT-SYNC] frame={} src={}/{:08x}:s{}:m{}:w{}:u{}:a{:08x} dst={}/{:08x}:s{}:m{}:w{}:u{}:a{:08x} sw={:x}/{:x} shape={}x{}/{}x{}",
        LatteGPUState.frameCounter,s->globalListIndex,s->physAddress,ss,sm,si->lastDynamicUpdate,s->lastUpdateEventCounter,si->addrStart,
        d->globalListIndex,d->physAddress,ds,dm,di->lastDynamicUpdate,d->lastUpdateEventCounter,di->addrStart,s->swizzle,d->swizzle,s->width,s->height,d->width,d->height);
}
}
