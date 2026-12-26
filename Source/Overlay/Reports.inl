static void SelectReport() {
    reportPreview=reportChoices.empty() ? MeterReport{} : reportChoices[reportChoice].reports[reportType];
    reportMessage.clear();
}

static void OpenReport(uint64_t dungeon) {
    reportChoices.clear();
    reportChoices.reserve(22);
    for (unsigned view=0;view<2;++view)
        reportChoices.push_back({view ? "Overall" : "Current fight",{BuildPartyReport(packet.views[view],view!=0),BuildPartyReport(packet.views[view+2],view!=0,false,true)}});
    reportChoice=mode;
    reportType=direction;
    for (const auto& item:historyData.records) {
        const auto& entry=*item;
        if (reportChoices.size()==22) break;
        std::tm time{};
        const std::time_t stamp=static_cast<std::time_t>(entry.started);
        localtime_s(&time,&stamp);
        char date[48]{};
        std::strftime(date,sizeof(date),"%d.%m. %H:%M",&time);
        if (entry.id==dungeon) reportChoice=reportChoices.size();
        reportChoices.push_back({std::string(date)+" | "+entry.title,{BuildPartyReport(entry.view,false,true,false,entry.title),BuildPartyReport(entry.taken,false,true,true,entry.title)}});
    }
    SelectReport();
    reportOpen=true;
}

static int ReportSelector(const char* id,const char* label,const char* value,UiPoint at,UiPoint scale,std::array<RECT,2>& bounds) {
    auto* draw=Ui::GetWindowDrawList();
    draw->AddRectFilled(at,At(at,scale,584,32),UI_COLOR(0,0,0,120));
    Heading(draw,label,At(at,scale,10,8),scale,100,0.72f);
    int step=0;
    Ui::PushID(id);
    for (unsigned arrow=0;arrow<2;++arrow) {
        const UiPoint position=At(at,scale,arrow ? 554.0f : 122.0f,6);
        Ui::SetCursorScreenPos(position);
        if (Ui::InvisibleButton(arrow ? "next" : "previous",UiPoint(20*scale.x,20*scale.y))) step=arrow ? 1 : -1;
        bounds[arrow]=ItemRectangle();
        nativeSkin.Arrow(draw,position,scale,arrow!=0,Ui::IsItemActive());
    }
    Ui::PopID();
    const auto clipped=MeterName(value,scale,397*scale.x);
    MeterText(draw,clipped.c_str(),At(at,scale,149,10),scale,BodyColor,397*scale.x);
    return step;
}

static void DrawReport() {
    if (!reportOpen || addonsOpen || !nativeSkin.Ready()) return;
    const UiPoint display = Ui::GetIO().DisplaySize;
    const UiPoint scale = MeterScale(UiPoint(640,540));
    std::array<float,6> rowY{};
    float afterRows = 151;
    for (unsigned i=0;i<reportPreview.count;++i) {
        rowY[i] = afterRows;
        afterRows += std::max(25.0f,valueFont->CalcTextSizeA(14 * scale.y,FLT_MAX,584 * scale.x,reportPreview.lines[i]).y / scale.y + 7);
    }
    afterRows = std::max(301.0f,afterRows);
    const UiPoint size(640 * scale.x,(afterRows+103) * scale.y);
    Ui::SetNextWindowSize(size);
    Ui::SetNextWindowPos(UiPoint((display.x-size.x)*0.5f,(display.y-size.y)*0.5f));
    if (Ui::Begin("##PartyDamageReport",nullptr,SurfaceFlags | Ui::NoSavedSettings)) {
        const UiPoint origin = Ui::GetWindowPos();
        auto point = [origin,scale](float x,float y) { return At(origin,scale,x,y); };
        auto* draw = Ui::GetWindowDrawList();
        nativeSkin.Frame(draw,origin,size,scale);
        Heading(draw,"Party Report",point(28,20),scale,560);
        Ui::BeginDisabled(reportBusy || reportPending);
        const char* selected=reportChoices.empty() ? "No reports" : reportChoices[reportChoice].label.c_str();
        const int sourceStep=ReportSelector("report-source","Source:",selected,point(28,55),scale,reportSourceRects);
        if (HoverArea(point(28,55),UiPoint(584*scale.x,32*scale.y))) QueueHelp("Selects Current fight, Overall or one of the last 20 dungeon runs. Reports use the snapshot captured when this window opened.",point(645,55),scale,origin.x);
        const int typeStep=ReportSelector("report-type","Damage:",reportType ? "Damage Taken" : "Damage Done",point(28,97),scale,reportTypeRects);
        if (HoverArea(point(28,97),UiPoint(584*scale.x,32*scale.y))) QueueHelp("Selects damage dealt to targets or damage received from attackers. This changes only the report, not the meter's active view.",point(645,97),scale,origin.x);
        Ui::EndDisabled();
        for (unsigned i=0;i<reportPreview.count;++i) BodyText(draw,reportPreview.lines[i],point(28,rowY[i]),scale,i ? BodyColor : GoldColor,584 * scale.x);
        const char* message = !reportPreview.count ? "No damage recorded in the selected view." : !reportParty ? "Join a party to send a report." : reportMessage.empty() ? "Preview is frozen. Send posts these lines to party chat /g." : reportMessage.c_str();
        BodyText(draw,message,point(28,afterRows+8),scale,MutedColor,584 * scale.x);
        const bool canSend = reportPreview.count && reportParty && !reportBusy && !reportPending;
        Ui::BeginDisabled(!canSend);
        if (DrawSkinControl("Send to /g",point(160,afterRows+51),scale,&reportSendRect) && canSend) {
            reportRequest = reportPreview;
            reportRequest.recipient = reportDestination;
            reportPending = true;
        }
        Ui::EndDisabled();
        if (HoverArea(point(160,afterRows+51),UiPoint(141 * scale.x,39 * scale.y))) QueueHelp("Sends one heading and one line per player to party /g, spaced 1.5 seconds apart. A 15-second cooldown prevents repeated reports. Leaving the party or changing maps cancels remaining lines.",point(645,afterRows),scale,origin.x);
        if (DrawSkinControl("Close",point(340,afterRows+51),scale,&reportCloseRect)) reportOpen = false;
        if (!reportChoices.empty() && (sourceStep || typeStep)) {
            if (sourceStep) reportChoice=static_cast<size_t>((static_cast<int>(reportChoice)+sourceStep+static_cast<int>(reportChoices.size()))%static_cast<int>(reportChoices.size()));
            if (typeStep) reportType^=1;
            SelectReport();
        }
        RegisterHitArea();
    }
    Ui::End();
}
