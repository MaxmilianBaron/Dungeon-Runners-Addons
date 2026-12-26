static void DrawPanelActions(UiPoint origin,UiPoint scale,float width,unsigned columns,bool showAccuracy) {
    auto* draw = Ui::GetWindowDrawList();
    const float contentWidth = width-30;
    const float buttonWidth = (contentWidth-4*(columns-1))/columns;
    const float height = (4/columns)*30.0f+4;
    panelOptionsArea = Rectangle(At(origin,scale,15,60),UiPoint(contentWidth*scale.x,height*scale.y));
    draw->AddLine(At(origin,scale,15,58),At(origin,scale,width-15,58),UI_COLOR(125,92,47,200),std::max(1.0f,scale.y));
    const UiPoint textScale(scale.x*0.62f,scale.y*0.62f);
    Ui::PushID("options");
    auto option = [&](const char* label,unsigned index,RECT& bounds,const char* description) {
        const UiPoint at = At(origin,scale,15+(index%columns)*(buttonWidth+4),60+(index/columns)*30.0f);
        const bool clicked = SkinControl(label,label,at,UiPoint(buttonWidth*scale.x,27*scale.y),textScale,&bounds);
        if (Ui::IsItemHovered()) QueueHelp(description,UiPoint(origin.x+(width+5)*scale.x,at.y),scale,origin.x);
        if (clicked) { panelOptionsOpen=false; help.text.clear(); }
        return clicked;
    };
    if (option("History",0,historyButtonRect,"Last 20 dungeon runs, including the current run. Floors and town visits stay together. Click a run for players and skills.")) { historyOpen=true; historySelected=0; selectedCharacter=0; selectedPet=0; }
    if (option("Report",1,reportButtonRect,"Choose Current, Overall or a saved dungeon and Damage Done or Taken before sending a preview to party chat /g.")) OpenReport();
    const char* resetHelp = showAccuracy ? "Clears Current and Overall accuracy counts for your character." :
        "Immediately clears Current and Overall damage totals for all displayed players.";
    if (option("Reset",2,panelResetRect,resetHelp)) InterlockedOr(&actions,showAccuracy ? MeterResetAccuracy : 1);
    if (option("Hide",3,panelHideRect,"Hides this panel. Measurement continues while enabled. Use your Show / hide shortcut or ESC > Addons > Damage Meter to show it again.")) { visible=false; selectedCharacter=0; selectedPet=0; SavePreferences(); }
    Ui::PopID();
}

static void DrawWellTimer() {
    wellTimerArea = {};
    if (!addonRegistry.WishingWell() || !wellOptions.timerVisible || !nativeSkin.Ready()) return;
    const auto display = Ui::GetIO().DisplaySize;
    const auto scale = FitScale(GameScale(),UiPoint(116,36));
    const UiPoint size(116*scale.x,36*scale.y);
    const bool blocked = addonsOpen || reportOpen || historyOpen || (visible && selectedCharacter);
    Ui::SetNextWindowPos(UiPoint(16*scale.x,display.y*.55f),Ui::FirstUse);
    Ui::SetNextWindowSize(size);
    if (Ui::Begin("##WishingWellTimer",nullptr,SurfaceFlags | Ui::KeepInView | (blocked ? Ui::NoInputs : 0))) {
        const auto origin = MoveSurface(size,scale,116,36,UiPoint(0,0));
        auto* draw = Ui::GetWindowDrawList();
        nativeSkin.Row(draw,origin,size,scale,0,false);
        nativeSkin.WellIcon(draw,graphics,UiPoint(origin.x+6*scale.x,origin.y+5*scale.y),UiPoint(26*scale.x,26*scale.y),wellState.known && wellState.remaining==0);
        draw->AddLine(UiPoint(origin.x+38*scale.x,origin.y+8*scale.y),UiPoint(origin.x+38*scale.x,origin.y+28*scale.y),UI_COLOR(125,98,52,135),scale.x);
        const auto label = WellTimerText(wellState,true);
        const auto extent = MeterTextSize(label.c_str(),scale);
        MeterText(draw,label.c_str(),UiPoint(origin.x+44*scale.x+(66*scale.x-extent.x)/2,origin.y+(size.y-extent.y)/2),scale,wellState.known || wellState.remaining ? BodyColor : MutedColor);
        wellTimerArea = Rectangle(origin,size);
        if (!blocked) RegisterHitArea();
    }
    Ui::End();
}

static void DrawAccuracyRows(const std::array<AccuracyCounts,2>& counts,UiPoint origin,UiPoint scale,UiPoint textScale,
                             float barWidth,float rowHeight,bool available,float panelLeft,float helpRight) {
    static const char* labels[] = {"Melee","Ranged"};
    for (unsigned index=0;index<counts.size();++index) {
        const auto& row = counts[index];
        const auto position = At(origin,scale,0,index*rowHeight);
        const UiPoint size(barWidth*scale.x,(rowHeight-2)*scale.y);
        const bool hovered = available && HoverArea(position,size);
        auto* draw = Ui::GetWindowDrawList();
        nativeSkin.Row(draw,position,size,scale,available ? static_cast<float>(row.Rate()) : 0.0f,hovered);
        const float inset = 10*scale.x, gap = 2*scale.y;
        const float innerHeight = size.y-10*scale.y;
        const float lineHeight = std::min(14*textScale.y,available ? (innerHeight-gap)*0.5f : innerHeight);
        const UiPoint lineScale(lineHeight/14,lineHeight/14);
        char summary[80]{};
        float summaryScale = 0.0f;
        float summaryWidth = 0.0f;
        if (available) {
            std::snprintf(summary,sizeof(summary),"%u %s  /  %u %s  /  %u %s",
                row.hits,row.hits==1 ? "hit" : "hits",row.misses,row.misses==1 ? "miss" : "misses",row.blocks,row.blocks==1 ? "block" : "blocks");
            const float width = valueFont->CalcTextSizeA(lineHeight,FLT_MAX,0,summary).x;
            summaryScale = std::min(0.96f,(size.x-2*inset)/width);
            summaryWidth = width*summaryScale;
        }
        const float textHeight = lineHeight+(available ? gap+lineHeight*summaryScale : 0);
        const float top = position.y+(size.y-textHeight)*0.5f;
        BodyText(draw,labels[index],UiPoint(position.x+inset,top),lineScale,GoldColor);
        const float right = position.x+size.x-inset;
        if (available && row.Attempts()) {
            char percent[24];
            std::snprintf(percent,sizeof(percent),"%.1f%%",100*row.Rate());
            const float width = valueFont->CalcTextSizeA(lineHeight,FLT_MAX,0,percent).x;
            BodyText(draw,percent,UiPoint(right-width,top),lineScale);
        } else {
            const float center = top+lineHeight*0.5f;
            draw->AddLine(UiPoint(right-11*lineScale.x,center),UiPoint(right,center),MutedColor,std::max(1.0f,lineScale.y));
        }
        if (available) {
            const UiPoint center(position.x+(size.x-summaryWidth)*0.5f,top+lineHeight+gap);
            BodyText(draw,summary,center,UiPoint(lineScale.x*summaryScale,lineScale.y*summaryScale));
        }
        if (hovered) QueueHelp("Counts your weapon attacks and weapon skills that roll for accuracy. Blocks passed the accuracy roll. Compare the same enemy type and skill when testing Attack Rating.",
            UiPoint(helpRight,position.y),scale,panelLeft);
    }
}

static void DrawPanel() {
    panelOptionsArea = {};
    if (!addonRegistry.Damage() || !nativeSkin.Ready() || historyOpen) { panelOptionsOpen=false; return; }
    if (addonsOpen || reportOpen) panelOptionsOpen=false;
    const bool optionsExpanded = panelOptionsOpen;
    const bool showAccuracy = accuracyView;
    const auto& accuracy = mode ? packet.accuracy.overall : packet.accuracy.current;
    const MeterView& view = packet.views[mode+direction*2];
    const UiPoint display = Ui::GetIO().DisplaySize;
    const char* status = showAccuracy && !packet.accuracy.available ? "Accuracy unavailable" :
        packet.status[0] ? packet.status : panelSizeSaveFailed ? "Panel size could not be saved." :
        !measurementEnabled ? "Measurement paused" : WindowsCompat::Milliseconds() - lastUpdate > 3000 ? "Waiting for combat data" : "";
    const UiPoint scale = MeterScale(UiPoint(330,300));
    const auto entries = showAccuracy ? std::vector<MeterDisplayRow>{} : DisplayRows(view);
    const unsigned rows = showAccuracy ? static_cast<unsigned>(accuracy.size()) :
        std::max(1u,std::min(12u,static_cast<unsigned>(entries.size())));
    const float footer = status[0] ? 36.0f : 18.0f;
    const float width = std::min(panelWidth,(display.x-8)/scale.x);
    const float contentWidth = width-30;
    const unsigned optionColumns = contentWidth >= 250 ? 4u : 2u;
    const float headerHeight = 60+(optionsExpanded ? (4/optionColumns)*30.0f+4 : 0);
    const float rowExtra = showAccuracy ? 15.0f : 0.0f;
    const float rowHeight = std::min(panelRowHeight+rowExtra,((display.y-8)/scale.y-headerHeight-footer)/rows);
    const float textFactor = std::clamp(showAccuracy ? rowHeight/40.0f : std::min(rowHeight/25,contentWidth/300),0.72f,2.0f);
    const UiPoint textScale(scale.x*textFactor,scale.y*textFactor);
    const UiPoint size(width*scale.x,(headerHeight+rows*rowHeight+footer)*scale.y);
    if (panelPositionPending) { Ui::SetNextWindowPos(panelNextPosition); panelPositionPending=false; }
    else Ui::SetNextWindowPos(UiPoint(display.x-16*scale.x,display.y-155*scale.y),Ui::FirstUse,UiPoint(1,1));
    Ui::SetNextWindowSize(size);
    if (Ui::Begin(packet.flags & 1 ? "Damage meter [DEMO]" : "Damage meter",nullptr,SurfaceFlags | Ui::KeepInView | ((addonsOpen || reportOpen) ? Ui::NoInputs : 0))) {
        const UiPoint origin = MoveSurface(size,scale,width-30,18);
        panelArea = Rectangle(origin,size);
        UiDrawList* draw = Ui::GetWindowDrawList();
        auto point = [origin,scale](float x,float y) { return At(origin,scale,x,y); };
        nativeSkin.Frame(draw,origin,size,scale);
        Heading(draw,"Damage Meter",point(19,9),scale,128,0.62f);
        char summary[48]{};
        if (showAccuracy) {
            if (packet.accuracy.available) {
                const auto rolls = accuracy[0].Attempts()+accuracy[1].Attempts();
                std::snprintf(summary,sizeof(summary),"%llu %s",static_cast<unsigned long long>(rolls),rolls==1 ? "roll" : "rolls");
            }
        } else std::snprintf(summary,sizeof(summary),"%.1f s",view.duration);
        RightMeterText(draw,summary,point(width-19,showAccuracy ? 9.0f : 13.0f),UiPoint(scale.x*0.85f,scale.y*0.85f),MutedColor,(width-158)*scale.x);
        const float controlFactor = 0.64f*std::min(1.0f,contentWidth/300);
        const UiPoint compact(scale.x*controlFactor,scale.y*controlFactor);
        const float modeWidth = (contentWidth-8)*0.26f, directionWidth = (contentWidth-8)*0.46f;
        if (SkinControl("view",mode ? "Overall" : "Current",point(15,31),UiPoint(modeWidth*scale.x,25*scale.y),compact,&panelModeRect)) { mode ^= 1; SavePreferences(); }
        if (Ui::IsItemHovered()) QueueHelp(showAccuracy ?
            "Current keeps your last group of attacks. The next roll after 10 seconds starts a new group. Overall counts all your rolls since reset." :
            "Current starts when anyone in the party deals or takes damage. Done and Taken share the same fight, ending after 10 seconds without either type of hit. Timeout waiting is excluded from DPS. Overall excludes idle gaps.",point(width+5,31),scale,origin.x);
        if (SkinControl("direction",showAccuracy ? "Accuracy" : direction ? "Damage Taken" : "Damage Done",
                        point(19+modeWidth,31),UiPoint(directionWidth*scale.x,25*scale.y),compact,&panelDirectionRect)) {
            if (showAccuracy) { accuracyView=false; direction=0; }
            else if (direction) accuracyView=true;
            else direction=1;
            selectedCharacter=0; selectedPet=0; detailActorName.clear(); detailByActor=true;
            EndPanelResize();
            SavePreferences();
        }
        if (Ui::IsItemHovered()) QueueHelp(showAccuracy ?
            "Accuracy shows your successful rolls, including blocks. Click to switch to Damage Done." :
            "Damage Done includes attacks by you and your pets. Damage Taken shows your HP loss and separate bars for your pets. Click to cycle Damage Done, Damage Taken and Accuracy.",point(width+5,31),scale,origin.x);
        if (SkinControl("options","Menu",point(23+modeWidth+directionWidth,31),UiPoint((contentWidth-modeWidth-directionWidth-8)*scale.x,25*scale.y),compact,&panelOptionsRect)) panelOptionsOpen = !panelOptionsOpen;
        if (Ui::IsItemHovered() && !panelOptionsOpen) QueueHelp("Expand the action bar for history, party report, reset and hide.",point(width+5,31),scale,origin.x);
        if (optionsExpanded) DrawPanelActions(origin,scale,width,optionColumns,showAccuracy);
        double highest=1;
        for (const auto& entry:entries) highest=std::max(highest,entry.data->damage);
        const float barWidth=contentWidth-(entries.size()>rows ? 12.0f : 0.0f);
        const float innerWidth=barWidth-16;
        const float damageWidth=innerWidth*0.28f,dpsWidth=innerWidth*0.32f;
        const float nameWidth=innerWidth-damageWidth-dpsWidth-16;
        const float textY=(rowHeight-2-MeterTextSize("Max",textScale).y/scale.y)*0.5f;
        Ui::SetCursorScreenPos(point(15,headerHeight));
        if (showAccuracy) {
            DrawAccuracyRows(accuracy,point(15,headerHeight),scale,textScale,barWidth,rowHeight,packet.accuracy.available,origin.x,point(width+5,0).x);
        } else {
            if (Ui::BeginChild("meter-bars",UiPoint(contentWidth*scale.x,rows*rowHeight*scale.y))) {
                for (unsigned i=0;i<entries.size();++i) {
                    const auto& entry=entries[i];
                    const PlayerRow& row=*entry.data;
                    const UiPoint position=Ui::GetCursorScreenPos();
                    const UiPoint rowSize(barWidth*scale.x,(rowHeight-2)*scale.y);
                    Ui::PushID(static_cast<int>(row.characterId));
                    Ui::PushID(std::to_string(entry.pet).c_str());
                    if (Ui::InvisibleButton("player",UiPoint(rowSize.x,rowHeight*scale.y))) SelectRow(entry);
                    if (!i) firstRowRect=ItemRectangle();
                    const bool hovered=Ui::IsItemHovered();
                    auto* list=Ui::GetWindowDrawList();
                    nativeSkin.Row(list,position,rowSize,scale,static_cast<float>(row.damage/highest),hovered);
                    const float indent=entry.pet ? 8.0f : 0.0f;
                    const std::string name=MeterName(row.name,textScale,(nameWidth-indent)*scale.x);
                    list->PushClipRect(At(position,scale,5,2),At(position,scale,barWidth-5,rowHeight-4));
                    MeterText(list,name.c_str(),At(position,scale,8+indent,textY),textScale,entry.pet ? BodyColor : GoldColor);
                    char number[64];
                    RightMeterText(list,FormatDamage(row.damage,1).c_str(),At(position,scale,barWidth-16-dpsWidth,textY),textScale,BodyColor,damageWidth*scale.x);
                    std::snprintf(number,sizeof(number),"%.0f DPS",row.dps);
                    RightMeterText(list,number,At(position,scale,barWidth-8,textY),textScale,BodyColor,dpsWidth*scale.x);
                    list->PopClipRect();
                    if (hovered) {
                        char description[384];
                        std::snprintf(description,sizeof(description),"%s%s%s\n%s damage, %.0f DPS, %u hits.\n%sClick for skills, damage components and their share of total damage.",row.name,entry.pet ? " | Owner: " : "",entry.pet ? entry.owner : "",FormatDamage(row.damage).c_str(),row.dps,row.hits,entry.pet ? "Damage received by all summons of this type, including respawns. Excluded from the owner's Damage Taken.\n" : "");
                        QueueHelp(description,UiPoint(origin.x+size.x+5*scale.x,position.y),scale,origin.x);
                    }
                    Ui::PopID();
                    Ui::PopID();
                }
                if (entries.empty()) {
                    const auto waiting=MeterName("Waiting for character / party",textScale,(contentWidth-16)*scale.x);
                    MeterText(Ui::GetWindowDrawList(),waiting.c_str(),point(23,headerHeight+textY),textScale,MutedColor);
                }
            }
            Ui::EndChild();
        }
        if (status[0]) {
            const auto label = MeterName(status,scale,contentWidth*scale.x);
            MeterText(draw,label.c_str(),point(15,headerHeight+3+rows*rowHeight),scale,MutedColor);
            if (HoverArea(point(15,headerHeight+rows*rowHeight),UiPoint(contentWidth*scale.x,18*scale.y))) QueueHelp(status,point(width+5,headerHeight+rows*rowHeight),scale,origin.x);
        }
        ResizePanel(origin,size,scale,rows,rowHeight,headerHeight,footer,rowExtra);
        if (!addonsOpen && !reportOpen) RegisterHitArea();
    }
    Ui::End();
    if (!showAccuracy && selectedCharacter && !historyOpen) DrawDetails(view);
}

static void DrawHistory() {
    if (!historyOpen || addonsOpen || reportOpen || !nativeSkin.Ready()) return;
    const DungeonRecord* record=nullptr;
    for (const auto& entry:historyData.records) if (entry->id==historySelected) record=entry.get();
    if (!record) { historySelected=0; selectedCharacter=0; selectedPet=0; }
    if (record && selectedCharacter) { DrawDetails(direction ? record->taken : record->view,"Dungeon run"); return; }
    const UiPoint scale=MeterScale(UiPoint(700,456));
    const UiPoint size(700*scale.x,456*scale.y),display=Ui::GetIO().DisplaySize;
    Ui::SetNextWindowSize(size);
    Ui::SetNextWindowPos(UiPoint((display.x-size.x)*0.5f,(display.y-size.y)*0.5f));
    bool back=false;
    if (Ui::Begin("##DungeonHistory",nullptr,SurfaceFlags | Ui::NoSavedSettings)) {
        const UiPoint origin=Ui::GetWindowPos();
        auto point=[origin,scale](float x,float y) { return At(origin,scale,x,y); };
        auto* draw=Ui::GetWindowDrawList();
        historyArea=Rectangle(origin,size);
        nativeSkin.Frame(draw,origin,size,scale);
        Heading(draw,"Dungeon History",point(24,17),scale,470);
        back=SkinControl("history-back",record ? "Back" : "Close",point(598,16),UiPoint(78*scale.x,29*scale.y),UiPoint(scale.x*.75f,scale.y*.75f),&historyBackRect);
        if (!record) {
            BodyText(draw,"Last 20 runs. Select a dungeon for players and skill details.",point(24,49),scale,MutedColor);
            Ui::SetCursorScreenPos(point(20,79));
            if (Ui::BeginChild("runs",UiPoint(660*scale.x,319*scale.y),0,0)) {
                unsigned i=0;
                for (const auto& item:historyData.records) {
                    const auto& entry=*item;
                    const UiPoint row=Ui::GetCursorScreenPos();
                    Ui::PushID(static_cast<int>(entry.id));
                    if (Ui::InvisibleButton("run",UiPoint(644*scale.x,48*scale.y))) historySelected=entry.id;
                    if (!i++) historyFirstRect=ItemRectangle();
                    auto* list=Ui::GetWindowDrawList();
                    nativeSkin.Row(list,row,UiPoint(644*scale.x,46*scale.y),scale,0,Ui::IsItemHovered());
                    MeterText(list,entry.title,At(row,scale,8,5),scale,GoldColor,450*scale.x);
                    std::tm time{}; const std::time_t stamp=static_cast<std::time_t>(entry.started); localtime_s(&time,&stamp);
                    char date[48]{}; std::strftime(date,sizeof(date),"%d.%m. %H:%M",&time);
                    RightMeterText(list,date,At(row,scale,636,5),scale,MutedColor);
                    char summary[160];
                    std::snprintf(summary,sizeof(summary),"%s%s | %.1f combat s | %u players",entry.ending,(entry.flags&2)?" (partial)":"",entry.view.duration,entry.view.playerCount);
                    MeterText(list,summary,At(row,scale,8,26),scale,BodyColor);
                    Ui::PopID();
                }
                if (historyData.records.empty()) BodyText(Ui::GetWindowDrawList(),"History starts with your first recorded dungeon combat.",Ui::GetCursorScreenPos(),scale,MutedColor);
            }
            Ui::EndChild();
        } else {
            const auto& runView=direction ? record->taken : record->view;
            BodyText(draw,record->title,point(24,51),scale,GoldColor,630*scale.x);
            char summary[192];
            std::snprintf(summary,sizeof(summary),"%s%s | %.1f combat s | %lld elapsed s",record->ending,(record->flags&2)?" (partial)":"",record->view.duration,static_cast<long long>(record->ended-record->started));
            BodyText(draw,summary,point(24,89),scale,MutedColor,645*scale.x);
            if (SkinControl("history-direction",direction ? "Damage Taken" : "Damage Done",point(470,110),UiPoint(180*scale.x,25*scale.y),UiPoint(scale.x*.65f,scale.y*.65f))) { direction^=1; SavePreferences(); }
            if (direction && !runView.playerCount) BodyText(draw,"Damage Taken was not recorded in this older run.",point(24,147),scale,MutedColor);
            const auto entries=DisplayRows(runView);
            double highest=1;
            for (const auto& entry:entries) highest=std::max(highest,entry.data->damage);
            Ui::SetCursorScreenPos(point(24,135));
            if (Ui::BeginChild("history-players",UiPoint(650*scale.x,202*scale.y))) {
                for (unsigned i=0;i<entries.size();++i) {
                    const auto& entry=entries[i];
                    const auto& player=*entry.data;
                    const UiPoint row=Ui::GetCursorScreenPos();
                    Ui::PushID(static_cast<int>(player.characterId));
                    Ui::PushID(std::to_string(entry.pet).c_str());
                    if (Ui::InvisibleButton("history-player",UiPoint(638*scale.x,35*scale.y))) SelectRow(entry);
                    if (!i) historyPlayerRect=ItemRectangle();
                    auto* list=Ui::GetWindowDrawList();
                    const bool hovered=Ui::IsItemHovered();
                    nativeSkin.Row(list,row,UiPoint(638*scale.x,32*scale.y),scale,static_cast<float>(player.damage/highest),hovered);
                    const auto name=MeterName(player.name,scale,280*scale.x);
                    MeterText(list,name.c_str(),At(row,scale,entry.pet ? 16.0f : 8.0f,9),scale,entry.pet ? BodyColor : GoldColor);
                    char number[96]; std::snprintf(number,sizeof(number),"%s damage | %.0f DPS",FormatDamage(player.damage).c_str(),player.dps);
                    RightMeterText(list,number,At(row,scale,628,9),scale,BodyColor,315*scale.x);
                    if (hovered && entry.pet) {
                        char description[256];
                        std::snprintf(description,sizeof(description),"%s | Owner: %s\nDamage received by all summons of this type, including respawns. Excluded from the owner's Damage Taken.",player.name,entry.owner);
                        QueueHelp(description,UiPoint(origin.x+size.x+5*scale.x,row.y),scale,origin.x);
                    }
                    Ui::PopID();
                    Ui::PopID();
                }
            }
            Ui::EndChild();
            if (DrawSkinControl("Report",point(record->flags&1 ? 365.f : 279.5f,347),scale,&historyReportRect)) OpenReport(record->id);
            if (record->flags&1) {
                if (DrawSkinControl("Finish run",point(180,347),scale,&historyFinishRect)) { InterlockedOr(&actions,2); historySelected=0; selectedCharacter=0; selectedPet=0; }
                if (Ui::IsItemHovered()) QueueHelp("Archives this run manually. Use after resetting an instance when no new floor seed has been observed yet. Does not reset the game or erase history.",point(705,300),scale,origin.x);
            }
        }
        BodyText(draw,historyData.status[0]?historyData.status:"DPS uses combat time. Only damage observed by this client is recorded.",point(24,411),scale,MutedColor,650*scale.x);
        RegisterHitArea();
    }
    Ui::End();
    if (back) { if (historySelected) historySelected=0; else historyOpen=false; selectedCharacter=0; selectedPet=0; }
}
