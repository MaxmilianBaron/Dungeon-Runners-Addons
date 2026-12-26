#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>

inline constexpr int32_t CharacterSheetExtraHeight = 44;

struct SheetRect { float x = 0, y = 0, w = 0, h = 0; };
struct SheetQuad { int32_t left = 0, top = 0, right = 0, bottom = 0; };
struct SheetVisualPart { SheetQuad source, destination; };
struct SheetResistance {
    SheetRect bounds;
    bool valid = false;
    int32_t weapon = 0, magic = 0;
};

extern "C" bool dr_sheet_visual_parts(const SheetQuad&,std::array<SheetVisualPart,3>&);

inline bool SheetVisualParts(const SheetQuad& area,std::array<SheetVisualPart,3>& parts) {
    return dr_sheet_visual_parts(area,parts);
}

struct CharacterSheetFrame {
    bool visible = false, criticalValid = false, magicCriticalValid = false, movementValid = false, stunResistValid = false, pvp = false;
    std::array<SheetRect,8> cells{};
    SheetRect section;
    float opacity = 1;
    int32_t critical = 0, magicCritical = 0;
    double movement = 0, stunResist = 0;
    std::array<char,1536> magicSkills{};
    std::array<SheetResistance,5> resistances{};
};

extern "C" bool dr_sheet_critical(int32_t,int32_t,int32_t,int32_t,int32_t,uint8_t,int32_t&);
extern "C" double dr_sheet_critical_probability(int32_t);
extern "C" double dr_sheet_critical_percent(int32_t,bool);
extern "C" bool dr_sheet_magic_critical(int32_t,int32_t,bool,int32_t&,int32_t);
extern "C" bool dr_sheet_stun_resist(int32_t,bool,double&);
extern "C" bool dr_sheet_damage_resist(int32_t,int32_t,int32_t,uint16_t,bool,bool,bool,bool,int32_t&);
extern "C" bool dr_valid_character_sheet(const CharacterSheetFrame&);

inline bool SheetCritical(int32_t base,int32_t melee,int32_t ranged,int32_t oneHand,int32_t twoHand,uint8_t type,int32_t& result) {
    return dr_sheet_critical(base,melee,ranged,oneHand,twoHand,type,result);
}

inline double SheetCriticalProbability(int32_t threshold) {
    return dr_sheet_critical_probability(threshold);
}

inline double SheetCriticalPercent(int32_t critical,bool pvp = false) {
    return dr_sheet_critical_percent(critical,pvp);
}

inline bool SheetMagicCritical(int32_t base,int32_t bonus,bool pvp,int32_t& result,int32_t multiplier = 256) {
    return dr_sheet_magic_critical(base,bonus,pvp,result,multiplier);
}

inline bool SheetStunResist(int32_t aggregate,bool pvp,double& percent) {
    return dr_sheet_stun_resist(aggregate,pvp,percent);
}

inline bool SheetDamageResist(int32_t elemental,int32_t general,int32_t magic,uint16_t level,bool pvp,bool spell,bool spellFloor,bool immune,int32_t& result) {
    return dr_sheet_damage_resist(elemental,general,magic,level,pvp,spell,spellFloor,immune,result);
}

inline bool ValidCharacterSheet(const CharacterSheetFrame& frame) {
    return dr_valid_character_sheet(frame);
}
