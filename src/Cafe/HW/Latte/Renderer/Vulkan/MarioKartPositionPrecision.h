// Private GamePad renderer correction, 2026-12-10.
#pragma once
#include <cstdint>
#include <vector>
#include <unordered_set>
#include <utility>

namespace MarioKartPositionPrecision
{
constexpr bool Enabled(bool physicalGamePad,bool hasCustomPacks,uint64_t title,uint32_t version,uint32_t rpx)
{
    return physicalGamePad && !hasCustomPacks && title==0x000500001010ec00ull &&
        version==81 && rpx==0xcc0c4c33;
}
// SPIR-V arithmetic is otherwise eligible for host contraction. MK8 replays
// the same surfaces in a Z prepass and an EQUAL material pass. Different host
// contractions can leave different depths for the same guest vertex.
inline bool Apply(std::vector<uint32_t>& code)
{
    if(code.size()<5 || code[0]!=0x07230203u)return false;
    std::unordered_set<uint32_t> precise;
    std::unordered_set<uint64_t> invariant;
    std::vector<uint32_t> arithmetic;
    std::vector<std::pair<uint32_t,uint32_t>> positions;
    size_t insertion=0;
    for(size_t at=5;at<code.size();)
    {
        const uint32_t size=code[at]>>16,op=code[at]&0xffff;
        if(!size || size>code.size()-at)return false;
        if(!insertion && op>=19 && op<=39)insertion=at;
        if(op==71 && size>=3 && code[at+2]==42)precise.insert(code[at+1]); // NoContraction
        if(op==72 && size==4 && code[at+3]==18)
            invariant.insert((uint64_t(code[at+1])<<32)|code[at+2]);
        if(op==72 && size==5 && code[at+3]==11 && code[at+4]==0)
            positions.emplace_back(code[at+1],code[at+2]); // BuiltIn Position member
        switch(op)
        {
        case 127:case 129:case 131:case 133:case 136:case 140:case 141:
        case 142:case 143:case 144:case 145:case 146:case 147:case 148:
            if(size<3)return false;
            arithmetic.push_back(code[at+2]);break;
        default:break;
        }
        at+=size;
    }
    if(!insertion)return false;
    std::vector<uint32_t> annotations;
    for(auto id:arithmetic)if(precise.insert(id).second)
        annotations.insert(annotations.end(),{(3u<<16)|71u,id,42u});
    for(auto [type,member]:positions)if(invariant.insert((uint64_t(type)<<32)|member).second)
        annotations.insert(annotations.end(),{(4u<<16)|72u,type,member,18u});
    code.insert(code.begin()+insertion,annotations.begin(),annotations.end());
    return true;
}
inline uint64_t ShaderKey(uint64_t key,bool enabled)
{
    return enabled?key^0x4d4b385052454332ull:key;
}
}
