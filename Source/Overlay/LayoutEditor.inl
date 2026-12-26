static MoveRect EditorMoveRect(unsigned panel) {
    auto rect = moveFrame.natural[panel].Valid() ? moveFrame.natural[panel] : moveFrame.panels[panel];
    const float width = logicalUiSize.x, height = logicalUiSize.y;
    if (!rect.Valid()) {
        const std::array<MoveRect,MovePanelCount> fallback = {{{12,12,195,63},{8,98,150,120},{width*0.5f-70,14,140,25},{5,height-300,390,210},{width-208,8,200,200},{209,11,480,76}}};
        rect = fallback[panel];
    }
    return draftMoveOptions.enabled ? ResolveMoveRect(panel,draftMoveOptions.panels[panel],rect,width,height) : rect;
}

static void DrawMoveOutline(UiDrawList* draw,UiPoint origin,UiPoint size,float scale,bool active) {
    static constexpr UiColor colors[] = {0xffff6767,0xffffbc53,0xffeeed63,0xff70e477,0xff64e5e7,0xff719aff,0xffbb7dff,0xffff79cf};
    const UiPoint points[] = {{origin.x,origin.y},{origin.x+size.x/2,origin.y},{origin.x+size.x,origin.y},{origin.x+size.x,origin.y+size.y/2},
        {origin.x+size.x,origin.y+size.y},{origin.x+size.x/2,origin.y+size.y},{origin.x,origin.y+size.y},{origin.x,origin.y+size.y/2}};
    for (unsigned i = 0; i < 8; ++i) for (unsigned step = 0; step < 8; ++step) {
        const auto from = colors[i], to = colors[(i+1)%8];
        const auto channel = [from,to,step](unsigned shift) { return (((from>>shift)&255)*(8-step)+((to>>shift)&255)*step)/8; };
        const auto& a = points[i]; const auto& b = points[(i+1)%8];
        const UiPoint first(a.x+(b.x-a.x)*step/8,a.y+(b.y-a.y)*step/8),last(a.x+(b.x-a.x)*(step+1)/8,a.y+(b.y-a.y)*(step+1)/8);
        draw->AddLine(first,last,UI_COLOR(channel(16),channel(8),channel(0),active ? 105 : 60),7*scale);
        draw->AddLine(first,last,UI_COLOR(channel(16),channel(8),channel(0),255),2*scale);
    }
}

static void DrawMoveEditor() {
    if (!moveEditing || !addonsOpen || !worldVisible || !nativeSkin.Ready() || logicalUiSize.x < 320 || logicalUiSize.y < 200) return;
    const auto display = Ui::GetIO().DisplaySize, scale = GameScale();
    const float toolbarHeight = moveMessage.empty() ? 132.f : 156.f;
    const auto toolbarScale = FitScale(scale,UiPoint(480,toolbarHeight));
    const UiPoint size(480*toolbarScale.x,toolbarHeight*toolbarScale.y), origin((display.x-size.x)*0.5f,std::max(0.0f,display.y-size.y-12*toolbarScale.y));
    Ui::SetNextWindowPos(UiPoint(0,0)); Ui::SetNextWindowSize(display);
    if (Ui::Begin("##Moveeverything",nullptr,SurfaceFlags | Ui::NoSavedSettings)) {
        auto* draw = Ui::GetWindowDrawList();
        RegisterHitArea();
        moveToolbar = Rectangle(origin,size);
        nativeSkin.Frame(draw,origin,size,toolbarScale);
        nativeSkin.AlignedText(draw,"Moveeverything",At(origin,toolbarScale,24,18),UiPoint(310*toolbarScale.x,24*toolbarScale.y),toolbarScale);
        if (SkinControl("MoveToggle",draftMoveOptions.enabled ? "On" : "Off",At(origin,toolbarScale,361,18),UiPoint(95*toolbarScale.x,29*toolbarScale.y),toolbarScale,&moveToggle)) draftMoveOptions.enabled = !draftMoveOptions.enabled;
        BodyText(draw,"Drag the highlighted panels. Drag a corner to resize.",At(origin,toolbarScale,24,50),UiPoint(toolbarScale.x*.86f,toolbarScale.y*.86f),BodyColor,432*toolbarScale.x);
        if (SkinControl("MoveOkay","Okay",At(origin,toolbarScale,24,78),UiPoint(136*toolbarScale.x,34*toolbarScale.y),toolbarScale,&moveOkay)) {
            if (SaveMoveSettings()) { moveOptions = draftMoveOptions; moveEditing = false; moveSelected = -1; activeAddon = nullptr; }
            else moveMessage = "Settings could not be saved.";
        }
        if (SkinControl("MoveReset","Reset",At(origin,toolbarScale,172,78),UiPoint(136*toolbarScale.x,34*toolbarScale.y),toolbarScale,&moveReset)) { draftMoveOptions.panels = {}; moveSelected = -1; }
        if (SkinControl("MoveBack","Back",At(origin,toolbarScale,320,78),UiPoint(136*toolbarScale.x,34*toolbarScale.y),toolbarScale,&moveBack)) BackFromAddons();
        if (!moveMessage.empty()) BodyText(draw,moveMessage.c_str(),At(origin,toolbarScale,24,119),UiPoint(toolbarScale.x*.85f,toolbarScale.y*.85f),GoldColor,432*toolbarScale.x);
        if (moveEditing) {
            static constexpr std::array<const char*,MovePanelCount> names = {"Player HP / Mana","Party UI","Target","Chat","Minimap","Buffs / Curses"};
            auto& io = Ui::GetIO();
            if (!io.MouseDown[0]) moveSelected = -1;
            for (unsigned panel = 0; panel < MovePanelCount; ++panel) {
                Ui::PushID(static_cast<int>(panel));
                auto rect = EditorMoveRect(panel);
                if (moveSelected == static_cast<int>(panel) && io.MouseDown[0]) {
                    const float dx = (io.MousePos.x-moveDragMouse.x)/scale.x, dy = (io.MousePos.y-moveDragMouse.y)/scale.y;
                    rect = moveDragStart;
                    if (moveResizing) {
                        if (panel == unsigned(MovePanel::Minimap)) rect.width = rect.height = moveDragStart.width+std::max(dx,dy);
                        else if (MoveFixedAspect(panel)) {
                            const float delta = std::abs(dx/moveDragStart.width) >= std::abs(dy/moveDragStart.height) ? dx/moveDragStart.width : dy/moveDragStart.height;
                            rect.width *= std::max(.1f,1+delta); rect.height *= std::max(.1f,1+delta);
                            rect = FitMoveAspect(panel,rect,moveDragStart,logicalUiSize.x,logicalUiSize.y);
                        } else { rect.width += dx; rect.height += dy; }
                        rect.width = std::max(1.0f,rect.width); rect.height = std::max(1.0f,rect.height);
                    } else { rect.x += dx; rect.y += dy; }
                    rect = ClampMoveRect(panel,rect,logicalUiSize.x,logicalUiSize.y);
                    draftMoveOptions.panels[panel] = StoreMoveRect(panel,rect,logicalUiSize.x,logicalUiSize.y);
                }
                const UiPoint a(rect.x*scale.x,rect.y*scale.y), extent(rect.width*scale.x,rect.height*scale.y), b(a.x+extent.x,a.y+extent.y);
                draw->AddRectFilled(a,b,UI_COLOR(0,0,0,moveFrame.visible[panel] ? 22 : 80));
                DrawMoveOutline(draw,a,extent,scale.y,moveSelected == static_cast<int>(panel));
                const auto title = std::string(names[panel])+(moveFrame.visible[panel] ? "" : " (not visible)");
                const UiPoint label(a.x+5*scale.x,std::max(0.0f,a.y-20*scale.y));
                const auto labelSize = valueFont->CalcTextSizeA(13*scale.y,FLT_MAX,0,title.c_str());
                draw->AddRectFilled(label,UiPoint(std::min(display.x,label.x+labelSize.x+8*scale.x),label.y+19*scale.y),UI_COLOR(0,0,0,215));
                BodyText(draw,title.c_str(),At(label,scale,4,1),UiPoint(scale.x*.9f,scale.y*.9f),BodyColor);
                const POINT mouse{static_cast<LONG>(io.MousePos.x),static_cast<LONG>(io.MousePos.y)};
                Ui::BeginDisabled(!draftMoveOptions.enabled || PtInRect(&moveToolbar,mouse));
                if (MoveResizable(panel)) {
                    const UiPoint handle(b.x-18*scale.x,b.y-18*scale.y);
                    Ui::SetCursorScreenPos(handle); Ui::InvisibleButton("Resize",UiPoint(18*scale.x,18*scale.y));
                    if (Ui::IsItemActivated()) { moveSelected = static_cast<int>(panel); moveResizing = true; moveDragStart = rect; moveDragMouse = io.MousePos; }
                    draw->AddRectFilled(handle,b,UI_COLOR(0,0,0,180));
                    for (unsigned j = 0; j < 3; ++j) draw->AddLine(UiPoint(b.x-(5+j*4)*scale.x,b.y-3*scale.y),UiPoint(b.x-3*scale.x,b.y-(5+j*4)*scale.y),UI_WHITE,scale.y);
                }
                Ui::SetCursorScreenPos(a); Ui::InvisibleButton("Move",extent);
                if (Ui::IsItemActivated()) { moveSelected = static_cast<int>(panel); moveResizing = false; moveDragStart = rect; moveDragMouse = io.MousePos; }
                Ui::EndDisabled(); Ui::PopID();
            }
        }
    }
    Ui::End();
}
