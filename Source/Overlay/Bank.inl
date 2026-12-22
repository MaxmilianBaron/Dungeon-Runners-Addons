static void DrawBankSortingStatus() {
    const auto& frame=bankFrame;
    if (!addonRegistry.Loadouts() || !bankEnabled || !frame.visible || frame.busy || addonsOpen || reportOpen || moveEditing || bankPagePicker ||
        frame.statusWidth<=0 || frame.statusHeight<=0) return;
    const auto& status=frame.message;
    if (status.empty()) return;
    const auto scale=GameScale();
    const UiPoint origin(frame.statusX*scale.x,frame.statusY*scale.y);
    const UiPoint size(frame.statusWidth*scale.x,frame.statusHeight*scale.y);
    const auto display=Ui::GetIO().DisplaySize;
    if (origin.x<0 || origin.y<0 || origin.x+size.x>display.x || origin.y+size.y>display.y) return;
    Ui::SetNextWindowPos(origin); Ui::SetNextWindowSize(size);
    if (Ui::Begin("##BankSortingStatus",nullptr,SurfaceFlags|Ui::NoInputs|Ui::NoSavedSettings)) {
        std::string label=status;
        const float textSize=valueFont->SizeForEm(13*scale.y);
        const float room=size.x-4*scale.x;
        if (valueFont->CalcTextSizeA(textSize,FLT_MAX,0,label.c_str()).x>room) {
            while (!label.empty()) {
                label.pop_back();
                if (valueFont->CalcTextSizeA(textSize,FLT_MAX,0,(label+"...").c_str()).x<=room) break;
            }
            label+="...";
        }
        const auto extent=valueFont->CalcTextSizeA(textSize,FLT_MAX,0,label.c_str());
        auto* draw=Ui::GetWindowDrawList();
        draw->PushClipRect(origin,{origin.x+size.x,origin.y+size.y});
        draw->AddText(valueFont,textSize,{std::round(origin.x+(size.x-extent.x)*.5f),std::round(origin.y+(size.y-extent.y)*.5f)},UI_WHITE,label.c_str());
        draw->PopClipRect();
        if (label!=status && !loadoutOpen && !bankPagePicker && Ui::IsMouseHoveringRect(origin,{origin.x+size.x,origin.y+size.y})) QueueButtonHelp(status.c_str(),origin,size,scale);
    }
    Ui::End();
}

static void DrawBankSort() {
    const auto& frame=bankFrame;
    auto& action=bankAction;
    auto& area=bankArea;
    area = {};
    if (!addonRegistry.Loadouts() || (!bankEnabled && !frame.busy) || !frame.visible || addonsOpen || reportOpen) return;
    const auto scale = GameScale();
    const float width = frame.width, height = frame.height;
    const UiPoint size(width*scale.x,height*scale.y);
    const UiPoint origin(frame.x*scale.x,frame.y*scale.y);
    const float half=(width-8)*.5f;
    Ui::SetNextWindowPos(origin); Ui::SetNextWindowSize(size);
    if (Ui::Begin("##BankSort",nullptr,SurfaceFlags | Ui::NoSavedSettings)) {
        RegisterHitArea(); area = Rectangle(origin,size);
        const auto button = [&](const char* id,const char* label,float x,float buttonWidth) {
            const auto position = At(origin,scale,x,0);
            const UiPoint extent(buttonWidth*scale.x,height*scale.y);
            Ui::SetCursorScreenPos(position);
            const bool clicked = Ui::InvisibleButton(id,extent);
            nativeSkin.CompactButton(Ui::GetWindowDrawList(),position,extent,scale,Ui::IsItemHovered(),Ui::IsItemActive(),label);
            if (Ui::IsItemHovered() && !bankPagePicker) QueueButtonHelp(frame.busy ? "Cancel bank sorting." : x ? "Choose which bank pages to sort." : "Sort the current bank page.",position,extent,scale);
            return clicked;
        };
        if (frame.busy) {
            const auto progress = frame.total ? "Sorting " + std::to_string(frame.completed) + " / " + std::to_string(frame.total) : std::string("Planning...");
            BodyText(Ui::GetWindowDrawList(),progress.c_str(),At(origin,scale,2,3),UiPoint(scale.x*.85f,scale.y*.85f));
            if (button("CancelSort","Cancel",width-108,108)) action = 3;
        } else {
            Ui::BeginDisabled(!frame.available || loadoutFrame.busy || inventoryFrame.busy || loadoutCommand.kind==LoadoutCommand::Kind::Equip);
            if (button("SortPage","Sort Page",0,half)) action = 1;
            if (button("SortPages","Sort Pages",half+8,half)) {
                if (bankAvailable!=frame.pages) { bankAvailable=frame.pages; bankSelected={frame.pages.begin(),frame.pages.end()}; }
                bankPagePicker=!bankPagePicker;
            }
            Ui::EndDisabled();
        }
    }
    Ui::End();
}

static void DrawBankPagePicker() {
    bankPickerArea={};
    if (!bankPagePicker || !bankFrame.visible || bankFrame.busy || !bankEnabled || !addonRegistry.Loadouts() || addonsOpen || reportOpen) return;
    if (bankAvailable!=bankFrame.pages) { bankPagePicker=false; return; }
    const auto display=Ui::GetIO().DisplaySize;
    const unsigned columns=4,rows=static_cast<unsigned>((bankAvailable.size()+columns-1)/columns);
    const float width=360,height=104+rows*30.0f;
    const auto scale=FitScale(GameScale(),{width,height});
    const UiPoint size(width*scale.x,height*scale.y);
    const auto game=GameScale();
    const UiPoint origin(std::clamp(bankFrame.x*game.x,0.0f,std::max(0.0f,display.x-size.x)),std::clamp((bankFrame.y+26)*game.y,0.0f,std::max(0.0f,display.y-size.y)));
    Ui::SetNextWindowPos(origin); Ui::SetNextWindowSize(size);
    if (Ui::Begin("##BankPageSelection",nullptr,SurfaceFlags|Ui::NoSavedSettings)) {
        RegisterHitArea(); bankPickerArea=Rectangle(origin,size);
        nativeSkin.Frame(Ui::GetWindowDrawList(),origin,size,scale);
        BodyText(Ui::GetWindowDrawList(),"Select bank pages",At(origin,scale,18,12),scale,GoldColor);
        for (size_t i=0;i<bankAvailable.size();++i) {
            const auto id=bankAvailable[i];
            const auto at=At(origin,scale,18+static_cast<float>(i%columns)*82,42+static_cast<float>(i/columns)*30);
            Ui::SetCursorScreenPos(at); Ui::PushID(static_cast<int>(id));
            Ui::BeginDisabled(!bankFrame.available || inventoryFrame.busy || loadoutFrame.busy);
            if (Ui::InvisibleButton("Page",{78*scale.x,26*scale.y})) { if (!bankSelected.erase(id)) bankSelected.insert(id); }
            const auto label=std::string(bankSelected.count(id) ? "[x] " : "[ ] ")+std::to_string(i+1);
            nativeSkin.CompactButton(Ui::GetWindowDrawList(),at,{78*scale.x,26*scale.y},scale,Ui::IsItemHovered(),Ui::IsItemActive(),label.c_str());
            Ui::EndDisabled(); Ui::PopID();
        }
        const auto button=[&](const char* id,const char* label,float x) {
            const auto at=At(origin,scale,x,height-40); const UiPoint extent(100*scale.x,26*scale.y);
            Ui::SetCursorScreenPos(at); const bool clicked=Ui::InvisibleButton(id,extent);
            nativeSkin.CompactButton(Ui::GetWindowDrawList(),at,extent,scale,Ui::IsItemHovered(),Ui::IsItemActive(),label); return clicked;
        };
        if (button("SelectAll","All",18)) bankSelected={bankAvailable.begin(),bankAvailable.end()};
        Ui::BeginDisabled(bankSelected.empty() || !bankFrame.available || inventoryFrame.busy || loadoutFrame.busy);
        if (button("StartSort","Sort selected",130)) { bankAction=2; bankPagePicker=false; }
        Ui::EndDisabled();
        if (button("ClosePages","Cancel",242)) bankPagePicker=false;
    }
    Ui::End();
}
