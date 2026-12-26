static void DrawSallySamMap() {
    const auto& map=sallySamFrame.map;
    const auto display=Ui::GetIO().DisplaySize;
    if (!valueFont || map.screen.x<=0 || map.screen.y<=0 || display.x<=0 || display.y<=0) return;
    const float sx=display.x/map.screen.x,sy=display.y/map.screen.y;
    const auto position=[&](float x,float y) { return UiPoint{x*sx,y*sy}; };
    const auto left=position(map.rect.left,map.rect.top),right=position(map.rect.right,map.rect.bottom);
    const float width=right.x-left.x,height=right.y-left.y;
    const float unit=std::clamp(GameScale().y,.65f,2.5f);
    const float size=valueFont->SizeForEm(14*unit);
    auto* draw=Ui::GetForegroundDrawList();
    const auto text=[&](const std::string& label,UiPoint at,float fontSize,UiColor color) {
        const auto extent=valueFont->CalcTextSizeA(fontSize,FLT_MAX,0,label.c_str());
        draw->AddRectFilled({at.x-3*unit,at.y-unit},{at.x+extent.x+3*unit,at.y+extent.y+unit},UI_COLOR(18,13,8,220));
        draw->AddText(valueFont,fontSize,at,color,label.c_str());
    };
    static constexpr UiColor colors[]={UI_COLOR(226,203,156,255),UI_COLOR(255,211,96,255),UI_COLOR(116,220,233,255),
        UI_COLOR(222,161,255,255),UI_COLOR(155,181,246,255),UI_COLOR(247,158,231,255)};
    if (map.mode==2) {
        std::array<bool,std::size(SallySam::Names)> seen{};
        std::string caption;
        for (const auto& vendor:sallySamFrame.vendors) {
            const auto index=static_cast<unsigned>(vendor.kind);
            if (seen[index]) continue;
            seen[index]=true;
            if (!caption.empty()) caption+='\n';
            caption+=SallySam::Names[index];
        }
        const auto natural=valueFont->CalcTextSizeA(size,FLT_MAX,0,caption.c_str());
        const float fontSize=size*std::min(1.f,(width-8*unit)/std::max(1.f,natural.x));
        if (fontSize>0) {
            const auto extent=valueFont->CalcTextSizeA(fontSize,FLT_MAX,0,caption.c_str());
            text(caption,{left.x+(width-extent.x)*.5f,std::min(right.y+4*unit,display.y-extent.y-2*unit)},fontSize,GoldColor);
        }
    }
    draw->PushClipRect(left,right);
    for (const auto& vendor:sallySamFrame.vendors) {
        bool edge=false;
        const auto projected=SallySam::Project(map,vendor.position,13*unit/std::min(sx,sy),edge);
        const auto at=position(projected.x,projected.y);
        const auto color=colors[static_cast<unsigned>(vendor.kind)];
        const float marker=(edge ? 4.f : 3.f)*unit;
        draw->AddRectFilled({at.x-marker-unit,at.y-marker-unit},{at.x+marker+unit,at.y+marker+unit},UI_COLOR(0,0,0,255));
        draw->AddRectFilled({at.x-marker,at.y-marker},{at.x+marker,at.y+marker},color);
        auto label=SallySam::Label(vendor);
        if (edge) label+=" >";
        const auto extent=valueFont->CalcTextSizeA(size,FLT_MAX,0,label.c_str());
        if (extent.x+8*unit>=width || extent.y+6*unit>=height) continue;
        float x=std::clamp(at.x+8*unit,left.x+4*unit,right.x-extent.x-4*unit);
        float y=std::clamp(at.y-extent.y*.5f, left.y+2*unit,right.y-extent.y-2*unit);
        if (map.mode==2) {
            const float radius=std::min(width,height)*.5f-std::hypot(extent.x*.5f+3*unit,extent.y*.5f+unit)-unit;
            if (radius<=0) continue;
            const float dx=x+extent.x*.5f-(left.x+width*.5f),dy=y+extent.y*.5f-(left.y+height*.5f);
            const float distance=std::hypot(dx,dy);
            if (distance>radius) { x-=dx*(1-radius/distance); y-=dy*(1-radius/distance); }
        }
        text(label,{x,y},size,color);
    }
    draw->PopClipRect();
}
