#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace aardvark::input {
enum Button : uint16_t {
    Up=0x0001, Down=0x0002, Left=0x0004, Right=0x0008,
    Start=0x0010, Back=0x0020, LS=0x0040, RS=0x0080,
    LB=0x0100, RB=0x0200, A=0x1000, B=0x2000, X=0x4000, Y=0x8000
};
struct Pad {
    bool connected=false;
    uint16_t buttons=0;
    int16_t lx=0,ly=0,rx=0,ry=0;
    uint8_t lt=0,rt=0;
    bool playstation=false;
};
struct Stick { float x=0,y=0; };
inline Stick Normalize(int16_t x,int16_t y,unsigned deadzone) {
    const float fx=x/32768.f,fy=y/32768.f,length=std::sqrt(fx*fx+fy*fy),zone=deadzone/100.f;
    if (deadzone>=100 || length<=zone) return {};
    const float scale=((std::min)(length,1.f)-zone)/((1.f-zone)*length);
    return {fx*scale,fy*scale};
}
}
