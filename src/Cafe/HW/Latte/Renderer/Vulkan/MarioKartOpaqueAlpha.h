// Private GamePad correction, 2026-12-10. No global alpha/depth changes.
#pragma once
#include "MarioKartPositionPrecision.h"
#include <string>
namespace MarioKartOpaqueAlpha {
constexpr bool Enabled(bool physical,bool packs,uint64_t title,uint32_t version,uint32_t rpx,bool fragment,bool game,bool customShader) {
 return fragment&&game&&!customShader&&MarioKartPositionPrecision::Enabled(physical,packs,title,version,rpx);
}
inline bool Apply(std::string& source) {
 // Captured MK8 Z-prepass pixels discard an opaque decal at reference 1.0.
 // A 2^-23 endpoint tolerance restores those pixels in the identical GPU replay.
 // Restrict it to the generated GEQUAL alpha test and exactly reference 1.0:
 // ordinary cutout thresholds, other comparisons and depth tests are unchanged.
 constexpr auto needle=">= uf_alphaTestRef";
 const auto at=source.find(needle);
 if(at==std::string::npos||source.find(needle,at+1)!=std::string::npos)return false;
 source.replace(at,std::char_traits<char>::length(needle),
   ">= ((uf_alphaTestRef == 1.0) ? 0.99999988079071044921875 : uf_alphaTestRef)");
 return true;
}
constexpr uint64_t ShaderKey(uint64_t key,bool enabled){return enabled?key^0x4d4b38414c504832ull:key;}
}
