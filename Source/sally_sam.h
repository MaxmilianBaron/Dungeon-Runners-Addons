#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace SallySam {
enum class Kind : unsigned { Sally, NormalSally, KcSally, MythicSally, UniqueSam, MythicSam };
inline constexpr const char* Names[]={"Sally","Normal Sally","KC Sally","Mythic Sally","Unique Sam","Mythic Sam"};
struct Point { float x=0,y=0; };
struct Rect {
    float left=0,top=0,right=0,bottom=0;
    float Width() const { return right-left; }
    float Height() const { return bottom-top; }
    bool Valid() const;
};
struct Vendor {
    Kind kind=Kind::Sally;
    uint16_t offers=0;
    Point position;
};
struct Map {
    uintptr_t zone=0,manager=0;
    uint32_t character=0,seed=0,mode=0,zoom=0;
    Rect rect,bounds;
    Point player,screen;
    bool SameArea(const Map& other) const;
};
struct Frame { Map map; std::vector<Vendor> vendors; };

extern "C" bool dr_sally_rect_valid(const Rect&);
extern "C" bool dr_sally_same_area(const Map&,const Map&);
extern "C" void dr_sally_project(const Map&,Point,float,bool&,Point&);
extern "C" size_t dr_sally_label(const Vendor&,uint8_t*,size_t);

inline bool Rect::Valid() const { return dr_sally_rect_valid(*this); }
inline bool Map::SameArea(const Map& other) const { return dr_sally_same_area(*this,other); }

inline Point Project(const Map& map,Point position,float inset,bool& edge) {
    Point projected{};
    dr_sally_project(map,position,inset,edge,projected);
    return projected;
}

inline std::string Label(const Vendor& vendor) {
    char text[128]{};
    const auto length=dr_sally_label(vendor,reinterpret_cast<uint8_t*>(text),sizeof(text));
    return length ? std::string(text,length) : std::string{};
}
}
