#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iomanip>
#include <istream>
#include <iterator>
#include <ostream>
#include <string>

enum class MovePanel : unsigned { Player, Party, Target, Chat, Minimap, Buffs, Count };
constexpr unsigned MovePanelCount = static_cast<unsigned>(MovePanel::Count);

struct MoveRect {
    float x = 0, y = 0, width = 0, height = 0;
    bool Valid() const;
};

struct MovePlacement {
    bool custom = false;
    float x = 0, y = 0, width = 0, height = 0;
    bool Valid() const;
};

struct MoveLayoutSettings {
    bool enabled = true;
    std::array<MovePlacement,MovePanelCount> panels{};
    bool Load(std::istream& input);
    bool Write(std::ostream& output) const;
};

struct MoveLayoutFrame {
    float width = 0, height = 0;
    std::array<MoveRect,MovePanelCount> panels{};
    std::array<MoveRect,MovePanelCount> natural{};
    std::array<bool,MovePanelCount> visible{};
};

extern "C" bool dr_move_rect_valid(const MoveRect&);
extern "C" bool dr_move_placement_valid(const MovePlacement&);
extern "C" bool dr_move_resizable(unsigned);
extern "C" bool dr_move_fixed_aspect(unsigned);
extern "C" void dr_fit_move_aspect(unsigned,MoveRect,const MoveRect&,float,float,MoveRect&);
extern "C" void dr_clamp_move_rect(unsigned,MoveRect,float,float,MoveRect&);
extern "C" void dr_resolve_move_rect(unsigned,const MovePlacement&,MoveRect,float,float,MoveRect&);
extern "C" void dr_store_move_rect(unsigned,MoveRect,float,float,MovePlacement&);
extern "C" bool dr_layout_load(MoveLayoutSettings&,const uint8_t*,size_t);
extern "C" size_t dr_layout_write(const MoveLayoutSettings&,uint8_t*,size_t);

inline bool MoveRect::Valid() const { return dr_move_rect_valid(*this); }
inline bool MovePlacement::Valid() const { return dr_move_placement_valid(*this); }
inline bool MoveResizable(unsigned panel) { return dr_move_resizable(panel); }
inline bool MoveFixedAspect(unsigned panel) { return dr_move_fixed_aspect(panel); }

inline MoveRect FitMoveAspect(unsigned panel,MoveRect rect,const MoveRect& native,float width,float height) {
    MoveRect result{};
    dr_fit_move_aspect(panel,rect,native,width,height,result);
    return result;
}

inline MoveRect ClampMoveRect(unsigned panel,MoveRect rect,float width,float height) {
    MoveRect result{};
    dr_clamp_move_rect(panel,rect,width,height,result);
    return result;
}

inline MoveRect ResolveMoveRect(unsigned panel,const MovePlacement& placement,MoveRect native,float width,float height) {
    MoveRect result{};
    dr_resolve_move_rect(panel,placement,native,width,height,result);
    return result;
}

inline MovePlacement StoreMoveRect(unsigned panel,MoveRect rect,float width,float height) {
    MovePlacement result{};
    dr_store_move_rect(panel,rect,width,height,result);
    return result;
}

inline bool MoveLayoutSettings::Load(std::istream& input) {
    if (!input.good()) return false;
    std::string bytes;
    bytes.reserve(600);
    for (std::istreambuf_iterator<char> it(input),end;it!=end;++it) {
        if (bytes.size()>=65536) return false;
        bytes.push_back(*it);
    }
    return dr_layout_load(*this,reinterpret_cast<const uint8_t*>(bytes.data()),bytes.size());
}

inline bool MoveLayoutSettings::Write(std::ostream& output) const {
    char text[600]{};
    const auto length=dr_layout_write(*this,reinterpret_cast<uint8_t*>(text),sizeof(text));
    if (!length) return false;
    output << std::setprecision(9);
    output.write(text,length);
    return output.good();
}
