// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include <array>
#include <algorithm>
#include <cmath>
#include <cstdint>
namespace gamepad::video_color {
// VK_FORMAT_B10G11R11_UFLOAT_PACK32: unsigned exponent-5 channels,
// R/G mantissa-6, B mantissa-5. Match the display's normalized output range.
inline unsigned UFloatToByte(unsigned bits,unsigned mantissa){
    const unsigned exponent=bits>>mantissa, fraction=bits&((1u<<mantissa)-1);
    if(exponent==31)return fraction?0:255;
    const double value=exponent?std::ldexp(1.0+double(fraction)/(1u<<mantissa),int(exponent)-15):std::ldexp(double(fraction),-14-int(mantissa));
    return unsigned(std::lround(std::clamp(value,0.0,1.0)*255));
}
inline std::array<unsigned,3> UnpackR11G11B10(std::uint32_t bits){
    static const auto r11=[] {std::array<unsigned,2048> v{};for(unsigned i=0;i<v.size();++i)v[i]=UFloatToByte(i,6);return v;}();
    static const auto b10=[] {std::array<unsigned,1024> v{};for(unsigned i=0;i<v.size();++i)v[i]=UFloatToByte(i,5);return v;}();
    return {r11[bits&2047],r11[(bits>>11)&2047],b10[bits>>22]};
}
}
