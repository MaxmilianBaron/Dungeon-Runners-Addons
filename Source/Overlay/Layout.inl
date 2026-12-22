static void RegisterHitArea() {
    if (hitCount >= std::size(hitRects)) return;
    const UiPoint pos = Ui::GetWindowPos();
    const UiPoint size = Ui::GetWindowSize();
    hitRects[hitCount++] = RECT{static_cast<LONG>(pos.x), static_cast<LONG>(pos.y), static_cast<LONG>(pos.x + size.x), static_cast<LONG>(pos.y + size.y)};
}

static constexpr UiColor BodyColor = UI_COLOR(244, 238, 216, 255);
static constexpr UiColor MutedColor = UI_COLOR(185, 172, 143, 255);
static constexpr UiColor GoldColor = UI_COLOR(251, 187, 6, 255);
static constexpr int SurfaceFlags = 0;

struct HelpRequest {
    std::string text;
    UiPoint position, scale;
    float otherEdge = 0;
    bool native = false;
    RECT anchor{};
    bool attached = false;
};
static HelpRequest help;

static RECT Rectangle(UiPoint a, UiPoint size) {
    return RECT{static_cast<LONG>(a.x), static_cast<LONG>(a.y), static_cast<LONG>(a.x + size.x), static_cast<LONG>(a.y + size.y)};
}

static RECT ItemRectangle() {
    const UiPoint a = Ui::GetItemRectMin(), b = Ui::GetItemRectMax();
    return Rectangle(a, UiPoint(b.x - a.x, b.y - a.y));
}

static UiPoint GameScale() {
    const UiPoint display = Ui::GetIO().DisplaySize;
    if (logicalUiSize.x > 0 && logicalUiSize.y > 0)
        return UiPoint(display.x / logicalUiSize.x, display.y / logicalUiSize.y);
    if (menuBounds[2] > 0 && menuBounds[3] > 0)
        return UiPoint(menuBounds[2] * display.x / 141, menuBounds[3] * display.y / 39);
    const float scale = std::clamp(display.y / 1080.0f, 1.0f, 2.0f);
    return UiPoint(scale, scale);
}

static UiPoint FitScale(UiPoint scale, UiPoint logicalSize) {
    const UiPoint display = Ui::GetIO().DisplaySize;
    const float factor = std::min({scale.x, scale.y, (display.x - 16) / logicalSize.x, (display.y - 16) / logicalSize.y});
    return UiPoint(factor, factor);
}

static UiPoint MeterScale(UiPoint logicalSize) {
    const auto scale = GameScale();
    const float zoom = meterScalePercent / 100.0f;
    return FitScale(UiPoint(scale.x * zoom, scale.y * zoom), logicalSize);
}

static UiPoint At(UiPoint origin, UiPoint scale, float x, float y) {
    return UiPoint(origin.x + x * scale.x, origin.y + y * scale.y);
}

static void BodyText(UiDrawList* draw, const char* text, UiPoint position, UiPoint scale, UiColor color = BodyColor, float wrap = 0) {
    draw->AddText(valueFont, 14 * scale.y, UiPoint(position.x + scale.x * 0.6f, position.y + scale.y * 0.6f), UI_COLOR(0,0,0,220), text, nullptr, wrap);
    draw->AddText(valueFont, 14 * scale.y, position, color, text, nullptr, wrap);
}

static UiPoint MeterTextSize(const char* text,UiPoint scale,float wrap=0) {
    return meterFont->CalcTextSizeA(14*scale.y,FLT_MAX,wrap,text);
}

static void MeterText(UiDrawList* draw,const char* text,UiPoint position,UiPoint scale,UiColor color=BodyColor,float wrap=0) {
    draw->AddText(meterFont.get(),14*scale.y,UiPoint(std::round(position.x),std::round(position.y)),color,text,nullptr,wrap);
}

static void RightMeterText(UiDrawList* draw,const char* text,UiPoint right,UiPoint scale,UiColor color=BodyColor,float width=0) {
    const float actual=MeterTextSize(text,scale).x;
    if (width>0 && actual>width) { const float factor=width/actual; scale.x*=factor; scale.y*=factor; }
    MeterText(draw,text,UiPoint(right.x-MeterTextSize(text,scale).x,right.y),scale,color);
}

static std::string FitTextLine(UiFont& font,float size,const char* text,float width) {
    auto fits=[&](const char* value) { return font.CalcTextSizeA(size,FLT_MAX,0,value).x<=width; };
    std::string name(text);
    if (fits(text)) return name;
    while (!name.empty()) {
        size_t end=name.size()-1;
        while (end && (static_cast<unsigned char>(name[end])&0xc0)==0x80) --end;
        name.resize(end);
        if (fits((name+"...").c_str())) break;
    }
    return name+"...";
}

static std::string MeterName(const char* text,UiPoint scale,float width) {
    return FitTextLine(*meterFont,14*scale.y,text,width);
}

static void Heading(UiDrawList* draw, const char* text, UiPoint position, UiPoint scale, float width, float factor = 1) {
    const float textWidth = nativeSkin.TextWidth(text,1);
    if (textWidth > 0) factor = std::min(factor,width/textWidth);
    nativeSkin.Text(draw, text, position, UiPoint(width * scale.x, 24 * scale.y), UiPoint(scale.x * factor, scale.y * factor));
}

static bool HoverArea(UiPoint a, UiPoint size) {
    return Ui::IsWindowHovered(0) && Ui::IsMouseHoveringRect(a, UiPoint(a.x + size.x, a.y + size.y));
}

static void QueueHelp(const char* text, UiPoint right, UiPoint scale, float left, bool native = false) {
    help = {text, right, scale, left, native};
}
static void QueueButtonHelp(const char* text,UiPoint position,UiPoint size,UiPoint scale) {
    QueueHelp(text,position,scale,position.x,true);
    help.anchor=Rectangle(position,size); help.attached=true;
}

static void DrawHelp() {
    helpRect = {};
    if (help.text.empty()) return;
    const UiPoint display = Ui::GetIO().DisplaySize;
    const UiPoint scale = FitScale(help.scale, UiPoint(205, 300));
    const float padding = (help.native ? 11 : 24) * scale.x;
    const float textSize = help.native ? valueFont->SizeForEm(14 * scale.y) : 14 * scale.y;
    const float naturalWidth=valueFont->CalcTextSizeA(textSize,FLT_MAX,0,help.text.c_str()).x+padding*2;
    const float width=help.attached ? std::clamp(naturalWidth,84*scale.x,190*scale.x) : (help.native ? 190 : 205)*scale.x;
    const UiPoint extent = valueFont->CalcTextSizeA(textSize, FLT_MAX, width - padding * 2, help.text.c_str());
    const UiPoint size(width, extent.y + (help.native ? 12 : 36) * scale.y);
    UiPoint position = help.position;
    if (help.attached) {
        position.x=(help.anchor.left+help.anchor.right)*.5f-size.x*.5f;
        position.y=help.anchor.top-size.y-6*scale.y;
        if (position.y<8) position.y=help.anchor.bottom+6*scale.y;
    } else if (position.x + size.x > display.x - 8) position.x = help.otherEdge - size.x - 5 * scale.x;
    position.x = std::clamp(position.x, 8.0f, std::max(8.0f, display.x - size.x - 8));
    position.y = std::clamp(position.y, 8.0f, std::max(8.0f, display.y - size.y - 8));
    UiDrawList* draw = Ui::GetForegroundDrawList();
    if (help.native) {
        nativeSkin.Tooltip(draw, position, size, scale);
        if (help.attached) {
            const bool below=position.y>=help.anchor.bottom;
            if (below || position.y+size.y<=help.anchor.top) {
                const float tip=std::clamp((help.anchor.left+help.anchor.right)*.5f,position.x+10*scale.x,position.x+size.x-10*scale.x);
                const float edge=below ? position.y : position.y+size.y;
                const float point=below ? help.anchor.bottom+1.0f : help.anchor.top-1.0f;
                draw->AddLine({tip-5*scale.x,edge},{tip,point},UI_COLOR(112,82,34,255),std::max(1.0f,scale.y));
                draw->AddLine({tip,point},{tip+5*scale.x,edge},UI_COLOR(112,82,34,255),std::max(1.0f,scale.y));
            }
        }
        draw->AddText(valueFont,textSize,At(position,scale,11,6),UI_WHITE,help.text.c_str(),nullptr,width - padding * 2);
    } else {
        nativeSkin.Frame(draw, position, size, scale);
        BodyText(draw, help.text.c_str(), At(position, scale, 24, 18), scale, UI_WHITE, width - padding * 2);
    }
    helpRect = Rectangle(position, size);
}

static bool SkinControl(const char* id, const char* label, UiPoint position, UiPoint size, UiPoint textScale, RECT* bounds = nullptr) {
    Ui::SetCursorScreenPos(position);
    const bool clicked = Ui::InvisibleButton(id, size);
    if (bounds) *bounds = ItemRectangle();
    nativeSkin.ButtonScaled(Ui::GetWindowDrawList(), position, size, textScale, Ui::IsItemHovered(), Ui::IsItemActive(), label);
    return clicked;
}

static bool DrawSkinControl(const char* label, UiPoint position, UiPoint scale, RECT* bounds = nullptr) {
    return SkinControl(label, label, position, UiPoint(141 * scale.x, 39 * scale.y), scale, bounds);
}

static UiPoint MoveSurface(UiPoint size, UiPoint scale, float titleWidth, float titleHeight = 25, UiPoint inset = UiPoint(15,10)) {
    UiPoint position = Ui::GetWindowPos();
    Ui::SetCursorScreenPos(At(position, scale, inset.x, inset.y));
    Ui::InvisibleButton("##move", UiPoint(titleWidth * scale.x, titleHeight * scale.y));
    if (Ui::IsItemActive() && Ui::IsMouseDragging(0, 0)) {
        position.x += Ui::GetIO().MouseDelta.x;
        position.y += Ui::GetIO().MouseDelta.y;
    }
    const UiPoint display = Ui::GetIO().DisplaySize;
    position.x = std::clamp(position.x, 0.0f, std::max(0.0f, display.x - size.x));
    position.y = std::clamp(position.y, 0.0f, std::max(0.0f, display.y - size.y));
    Ui::SetWindowPos(position);
    return position;
}

static void ResizePanel(UiPoint origin,UiPoint size,UiPoint scale,unsigned rows,float rowHeight,float headerHeight,float footer,float rowExtra) {
    const UiPoint corner(std::max(8.0f,12*scale.x),std::max(8.0f,12*scale.y));
    const UiPoint edge(std::max(5.0f,7*scale.x),std::max(5.0f,7*scale.y));
    const UiInput& io = Ui::GetIO();
    if (panelResizing && resizeRows != rows) EndPanelResize();
    bool handleActive = false;
    HCURSOR cursor = nullptr;
    auto handle = [&](const char* id,UiPoint at,UiPoint extent,unsigned axes,RECT& bounds) {
        Ui::SetCursorScreenPos(at);
        Ui::InvisibleButton(id,extent);
        bounds = ItemRectangle();
        const bool hovered = Ui::IsItemHovered(), active = Ui::IsItemActive();
        const bool left = (axes & 4) != 0, top = (axes & 8) != 0;
        handleActive |= active;
        if (hovered && Ui::IsMouseDoubleClicked(0)) {
            panelWidth = 330;
            panelRowHeight = 25;
            panelSizeDirty = true;
            EndPanelResize();
        } else if (Ui::IsItemActivated()) {
            panelResizing = true;
            resizeAxes = axes;
            resizeRows = rows;
            resizeStartMouse = io.MousePos;
            resizeStartOrigin = origin;
            resizeStartSize = size;
            resizeStartRowHeight = rowHeight;
        }
        if (panelResizing && active && resizeAxes == axes) {
            const float roomX = left ? resizeStartOrigin.x+resizeStartSize.x : io.DisplaySize.x-resizeStartOrigin.x;
            const float roomY = top ? resizeStartOrigin.y+resizeStartSize.y : io.DisplaySize.y-resizeStartOrigin.y;
            const float widthLimit = std::max(240.0f,std::min(1200.0f,roomX/scale.x));
            const float rowLimit = std::max(18.0f,std::min(160.0f,(roomY/scale.y-headerHeight-footer)/rows-rowExtra));
            UiPoint nextPosition = resizeStartOrigin;
            if (axes & 1) {
                const float delta = (io.MousePos.x-resizeStartMouse.x)*(left ? -1.0f : 1.0f);
                const float next = std::clamp((resizeStartSize.x+delta)/scale.x,240.0f,widthLimit);
                if (panelWidth != next) { panelWidth = next; panelSizeDirty = true; }
                if (left) nextPosition.x += resizeStartSize.x-next*scale.x;
            }
            if (axes & 2) {
                const float delta = (io.MousePos.y-resizeStartMouse.y)*(top ? -1.0f : 1.0f);
                const float next = std::clamp(resizeStartRowHeight-rowExtra+delta/(scale.y*resizeRows),18.0f,rowLimit);
                if (panelRowHeight != next) { panelRowHeight = next; panelSizeDirty = true; }
                if (top) nextPosition.y += resizeStartSize.y-(headerHeight+(next+rowExtra)*rows+footer)*scale.y;
            }
            if (left || top) { panelNextPosition = nextPosition; panelPositionPending = true; }
        }
        if (hovered || active) {
            const unsigned dimensions = axes & 3;
            cursor = LoadCursorW(nullptr,dimensions == 1 ? IDC_SIZEWE : dimensions == 2 ? IDC_SIZENS : left == top ? IDC_SIZENWSE : IDC_SIZENESW);
            QueueHelp(dimensions == 1 ? "Drag to change width only. Double-click to restore the default size." : dimensions == 2 ? "Drag to change player bar height. The panel still follows party size. Double-click to restore the default size." : "Drag to change width and height independently. Text fits the player bars. Double-click to restore the default size.",UiPoint(origin.x+size.x+5*scale.x,at.y),scale,origin.x);
        }
    };
    RECT unused{};
    handle("##resize-top-left",origin,corner,15,unused);
    handle("##resize-top-right",UiPoint(origin.x+size.x-corner.x,origin.y),corner,11,unused);
    handle("##resize-bottom-left",UiPoint(origin.x,origin.y+size.y-corner.y),corner,7,unused);
    handle("##resize-panel",UiPoint(origin.x+size.x-corner.x,origin.y+size.y-corner.y),corner,3,panelResizeRect);
    handle("##resize-width",UiPoint(origin.x+size.x-edge.x,origin.y+corner.y),UiPoint(edge.x,size.y-2*corner.y),1,panelWidthRect);
    handle("##resize-left",UiPoint(origin.x,origin.y+corner.y),UiPoint(edge.x,size.y-2*corner.y),5,panelLeftRect);
    handle("##resize-height",UiPoint(origin.x+corner.x,origin.y+size.y-edge.y),UiPoint(size.x-2*corner.x,edge.y),2,panelHeightRect);
    handle("##resize-top",UiPoint(origin.x+corner.x,origin.y),UiPoint(size.x-2*corner.x,edge.y),10,panelTopRect);
    if (panelResizing && (!handleActive || !io.MouseDown[0])) EndPanelResize();
    if (cursor) {
        if (!panelCursor) previousCursor = GetCursor();
        panelCursor = cursor;
        SetCursor(cursor);
    } else RestoreResizeCursor();
}
