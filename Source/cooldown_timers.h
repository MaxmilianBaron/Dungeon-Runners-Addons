#pragma once
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>

struct TimerIcon {
    float x = 0, y = 0, width = 0, height = 0, opacity = 1;
    uint32_t ticks = 0, control = 0, source = 0;
    uint8_t alignment = 0;
};

template<size_t Capacity> struct TimerFrame {
    std::array<TimerIcon,Capacity> icons{};
    unsigned count = 0;
    uint32_t owner = 0, zone = 0;
};

using CooldownFrame = TimerFrame<16>;
using EffectFrame = TimerFrame<64>;

struct TimerTextStyle {
    uint8_t red, green, blue;
    float scale;
};

class CooldownHighlights;
extern "C" void dr_timer_style(uint32_t,TimerTextStyle&);
extern "C" bool dr_valid_timer_frame(const TimerIcon*,uint32_t,uint32_t,uint32_t,size_t);
extern "C" void dr_cooldown_reset(CooldownHighlights&);
extern "C" void dr_cooldown_update(CooldownHighlights&,const CooldownFrame&,uint64_t,bool);
extern "C" float dr_cooldown_strength(const CooldownHighlights&,uint32_t,uint64_t);
extern "C" size_t dr_format_cooldown(uint32_t,bool,uint8_t*,size_t);

inline TimerTextStyle TimerStyle(uint32_t ticks) {
    TimerTextStyle style{};
    dr_timer_style(ticks,style);
    return style;
}

template<size_t Capacity> inline bool ValidTimerFrame(const TimerFrame<Capacity>& frame) {
    return dr_valid_timer_frame(frame.icons.data(),frame.count,frame.owner,frame.zone,Capacity);
}

class CooldownHighlights {
    struct Flash { uint64_t start = 0; bool active = false; };
    CooldownFrame previous;
    std::array<Flash,16> flashes{};
public:
    void Reset() { dr_cooldown_reset(*this); }
    void Update(const CooldownFrame& frame, uint64_t now, bool enabled) {
        dr_cooldown_update(*this,frame,now,enabled);
    }
    float Strength(unsigned index, uint64_t now) const {
        return dr_cooldown_strength(*this,index,now);
    }
};

inline std::string FormatCooldown(uint32_t ticks, bool tenths) {
    char text[16]{};
    const auto length=dr_format_cooldown(ticks,tenths,reinterpret_cast<uint8_t*>(text),sizeof(text));
    return length ? std::string(text,length) : std::string{};
}
