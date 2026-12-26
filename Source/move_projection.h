#pragma once
#include <array>
#include <cmath>

struct MoveProjection {
    float sx = 1, sy = 1, tx = 0, ty = 0;
    static MoveProjection Around(float x,float y,float sx,float sy,float width,float height);
    std::array<float,16> Apply(const std::array<float,16>& matrix) const;
};

extern "C" void dr_move_projection_around(float,float,float,float,float,float,MoveProjection&);
extern "C" void dr_move_projection_apply(const MoveProjection&,const std::array<float,16>&,std::array<float,16>&);

inline MoveProjection MoveProjection::Around(float x,float y,float sx,float sy,float width,float height) {
    MoveProjection result{};
    dr_move_projection_around(x,y,sx,sy,width,height,result);
    return result;
}

inline std::array<float,16> MoveProjection::Apply(const std::array<float,16>& matrix) const {
    std::array<float,16> result{};
    dr_move_projection_apply(*this,matrix,result);
    return result;
}
