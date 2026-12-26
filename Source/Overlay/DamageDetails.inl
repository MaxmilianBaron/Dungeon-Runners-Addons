static UiColor DamageColor(const char* type) {
    if (!std::strcmp(type,"Fire")) return UI_COLOR(255,169,104,255);
    if (!std::strcmp(type,"Ice")) return UI_COLOR(158,219,255,255);
    if (!std::strcmp(type,"Poison")) return UI_COLOR(173,227,123,255);
    if (!std::strcmp(type,"Shadow")) return UI_COLOR(209,176,255,255);
    if (!std::strcmp(type,"Divine")) return UI_COLOR(255,235,150,255);
    return BodyColor;
}

struct MeterDisplayRow {
    const PlayerRow* data;
    uint64_t pet;
    const char* owner;
};

static std::vector<MeterDisplayRow> DisplayRows(const MeterView& view) {
    std::vector<MeterDisplayRow> rows;
    rows.reserve(view.playerCount+view.petCount);
    for (unsigned i=0;i<view.playerCount;++i) {
        const auto& owner=view.players[i];
        rows.push_back({&owner,0,owner.name});
        for (unsigned j=0;j<view.petCount;++j) {
            const auto& pet=view.pets[j];
            if (pet.data.characterId==owner.characterId) rows.push_back({&pet.data,pet.key,owner.name});
        }
    }
    return rows;
}

static void SelectRow(const MeterDisplayRow& row) {
    detailSkill = 0;
    selectedCharacter=row.data->characterId;
    selectedPet=row.pet;
    detailByActor=direction!=0;
    detailActor=0;
    detailActorName.clear();
}

static void BackFromDetails() {
    if (detailSkill) { detailSkill = 0; return; }
    if (detailByActor || (!direction && detailActorName.empty())) { selectedCharacter = 0; selectedPet = 0; }
    detailByActor = true;
    detailActor = 0;
    detailActorName.clear();
}

static void CriticalRateText(char* text,size_t capacity,const char* label,uint32_t critical,uint32_t hits) {
    if (hits) std::snprintf(text,capacity,"%s: %u/%u (%.1f%%)",label,critical,hits,100.0*critical/hits);
    else std::snprintf(text,capacity,"%s: 0/0 (-)",label);
}

static void DrawDetails(const MeterView& view,const char* period=nullptr) {
    const PlayerRow* player = nullptr;
    if (selectedPet) {
        for (unsigned i=0;i<view.petCount;++i) if (view.pets[i].key==selectedPet && view.pets[i].data.characterId==selectedCharacter) player=&view.pets[i].data;
    } else {
        for (unsigned i=0;i<view.playerCount;++i) if (view.players[i].characterId==selectedCharacter) player=&view.players[i];
    }
    if (!player) { selectedCharacter = 0; selectedPet = 0; detailSkill = 0; return; }
    const UiPoint display = Ui::GetIO().DisplaySize;
    const float detailHeight = detailSkill ? 516.0f : 446.0f;
    const UiPoint scale = MeterScale(UiPoint(720,detailHeight));
    const UiPoint size(720 * scale.x, detailHeight * scale.y);
    Ui::SetNextWindowSize(size);
    Ui::SetNextWindowPos(UiPoint(display.x * 0.5f, display.y * 0.5f), Ui::FirstUse, UiPoint(0.5f,0.5f));
    bool back = false, close = false;
    const bool showView = !detailSkill && (detailByActor || (!direction && detailActorName.empty()));
    const bool showBack = !showView || historyOpen;
    detailBackRect = detailViewRect = {};
    if (Ui::Begin("Damage details", nullptr, SurfaceFlags | Ui::KeepInView | ((addonsOpen || reportOpen) ? Ui::NoInputs : 0))) {
        const UiPoint origin = MoveSurface(size, scale, showBack && showView ? 350.0f : 450.0f);
        detailsArea = Rectangle(origin, size);
        auto point = [origin,scale](float x, float y) { return At(origin,scale,x,y); };
        UiDrawList* draw = Ui::GetWindowDrawList();
        nativeSkin.Frame(draw, origin, size, scale);
        Heading(draw, direction ? "Damage Taken" : "Damage Done", point(23,17), scale, 350);
        if (showBack) {
            back = SkinControl("detail-back","Back",point(showView ? 372.0f : 472.0f,16),UiPoint((showView ? 90.0f : 142.0f) * scale.x,29.25f * scale.y),UiPoint(scale.x * 0.72f,scale.y * 0.72f),&detailBackRect);
            if (Ui::IsItemHovered()) QueueHelp(detailSkill ? "Returns to the skill list. Escape does the same." : showView ? "Returns to this dungeon's players. Escape does the same." : "Returns to the attacker or target list. Escape does the same.",point(725,10),scale,origin.x);
        }
        if (showView) {
            const bool showSkills = detailByActor;
            if (SkinControl("detail-view",showSkills ? "Skills" : "Targets",point(472,16),UiPoint(142 * scale.x,29.25f * scale.y),UiPoint(scale.x * 0.72f,scale.y * 0.72f),&detailViewRect)) { detailByActor=!detailByActor; detailActor=0; detailActorName.clear(); }
            if (Ui::IsItemHovered()) QueueHelp(showSkills ? "Shows skills across all attackers or targets in the selected view." : "Shows targets in the selected view. Click a target for its skill breakdown.",point(725,10),scale,origin.x);
        }
        close = SkinControl("close", "Close", point(624,16), UiPoint(72 * scale.x,29.25f * scale.y), UiPoint(scale.x * 0.75f,scale.y * 0.75f), &detailCloseRect);
        if (Ui::IsItemHovered()) QueueHelp("Closes this window and returns to the damage meter.",point(725,10),scale,origin.x);
        char summary[192];
        std::snprintf(summary,sizeof(summary),"%s  |  %s damage  |  %.0f DPS",player->name,FormatDamage(player->damage).c_str(),player->dps);
        MeterText(draw,summary,point(23,49),scale);
        std::snprintf(summary,sizeof(summary),"%s  |  %.1f seconds  |  %u hits",period ? period : mode ? "Overall" : "Current fight",view.duration,player->hits);
        MeterText(draw,summary,point(23,69),scale,MutedColor);
        const auto& crit = player->critical;
        const uint64_t samples = uint64_t(crit.weaponHits)+crit.magicHits+crit.otherHits;
        const bool ratesKnown = crit.known == player->hits && samples+crit.reflectedHits == crit.known;
        if (ratesKnown) {
            CriticalRateText(summary,sizeof(summary),"Critical hits",crit.total,static_cast<uint32_t>(samples));
            MeterText(draw,summary,point(23,89),scale,MutedColor);
            if (crit.otherHits) {
                CriticalRateText(summary,sizeof(summary),"Other",crit.total-crit.weapon-crit.magic,crit.otherHits);
                MeterText(draw,summary,point(370,89),scale,MutedColor);
            }
            CriticalRateText(summary,sizeof(summary),"Weapon",crit.weapon,crit.weaponHits);
            MeterText(draw,summary,point(23,109),scale,MutedColor);
            CriticalRateText(summary,sizeof(summary),"Magic",crit.magic,crit.magicHits);
            MeterText(draw,summary,point(370,109),scale,MutedColor);
        } else {
            if (crit.known == player->hits) std::snprintf(summary,sizeof(summary),"Critical hits: %u | Rates not recorded in this history",crit.total);
            else std::snprintf(summary,sizeof(summary),"Critical hits: not fully recorded");
            MeterText(draw,summary,point(23,89),scale,MutedColor);
        }
        if (HoverArea(point(23,86),UiPoint(670*scale.x,40*scale.y)))
            QueueHelp("Critical hits / damaging hits, per category. Reflection excluded. Other = unclassified. Damage components count separately.",point(725,89),scale,origin.x);
        if (detailSkill) {
            MeterDetailRow skill;
            if (MeterSkillDetail(view,*player,detailSkill,detailActor,detailActorName,skill)) {
                const auto& c = skill.critical;
                draw->AddRectFilled(point(15,135),point(705,179),UI_COLOR(60,38,8,195));
                Heading(draw,skill.name,point(23,143),scale,655,0.82f);
                std::snprintf(summary,sizeof(summary),"%s / %s",skill.component,skill.damageType);
                MeterText(draw,summary,point(23,188),scale,DamageColor(skill.damageType));
                std::snprintf(summary,sizeof(summary),"%s damage  |  %.0f DPS  |  %u hits",FormatDamage(skill.damage).c_str(),skill.dps,skill.hits);
                MeterText(draw,summary,point(23,214),scale);
                const uint64_t count = uint64_t(c.weaponHits)+c.magicHits+c.otherHits;
                if (c.known == skill.hits && count+c.reflectedHits == c.known) {
                    CriticalRateText(summary,sizeof(summary),"Critical hits",c.total,static_cast<uint32_t>(count));
                    MeterText(draw,summary,point(23,247),scale,GoldColor);
                    CriticalRateText(summary,sizeof(summary),"Weapon",c.weapon,c.weaponHits);
                    MeterText(draw,summary,point(23,282),scale);
                    CriticalRateText(summary,sizeof(summary),"Magic",c.magic,c.magicHits);
                    MeterText(draw,summary,point(370,282),scale);
                    CriticalRateText(summary,sizeof(summary),"Other",c.total-c.weapon-c.magic,c.otherHits);
                    MeterText(draw,summary,point(23,312),scale);
                    if (c.reflectedHits) {
                        std::snprintf(summary,sizeof(summary),"Reflection: %u hits (excluded)",c.reflectedHits);
                        MeterText(draw,summary,point(370,312),scale,MutedColor);
                    }
                } else MeterText(draw,"Critical hits: not recorded for this skill",point(23,247),scale,MutedColor);
                draw->AddRectFilled(point(15,337),point(705,364),UI_COLOR(60,38,8,195));
                Heading(draw,"Hit",point(23,342),scale,130,0.72f);
                const float valueColumns[] = {228,389,550};
                const char* valueLabels[] = {"Average","Lowest","Highest"};
                for (unsigned column=0;column<3;++column)
                    Heading(draw,valueLabels[column],point(valueColumns[column],342),scale,143,0.72f);
                const bool valuesKnown = uint64_t(skill.values.normal.hits)+skill.values.critical.hits == skill.hits;
                const HitValues combined = CombinedHitValues(skill.values);
                const char* labels[] = {"Damage Hit","Non-Crit","Crit"};
                const HitValues* groups[] = {&combined,&skill.values.normal,&skill.values.critical};
                for (unsigned row=0;row<3;++row) {
                    const float y = 372.0f+row*27.0f;
                    MeterText(draw,labels[row],point(23,y),scale,row ? MutedColor : GoldColor);
                    for (unsigned column=0;column<3;++column) {
                        const auto& values = *groups[row];
                        if (!valuesKnown) std::snprintf(summary,sizeof(summary),"Not recorded");
                        else if (!values.hits) std::snprintf(summary,sizeof(summary),"-");
                        else {
                            const double value = column == 0 ? static_cast<double>(values.amount)/values.hits : column == 1 ? values.lowest : values.highest;
                            std::snprintf(summary,sizeof(summary),"%.2f",value/256.0);
                        }
                        MeterText(draw,summary,point(valueColumns[column],y),scale);
                    }
                }
                if (HoverArea(point(23,369),UiPoint(175*scale.x,25*scale.y)))
                    QueueHelp("All recorded hits, including non-critical and critical hits. Average uses total damage divided by total hits.",point(725,372),scale,origin.x);
            } else MeterText(draw,"No damage recorded for this skill in the selected fight.",point(23,188),scale,MutedColor);
        } else {
        draw->AddRectFilled(point(15,135),point(705,162),UI_COLOR(60,38,8,195));
        const float columns[] = {23,232,376,465,545,626};
        const char* headers[] = {detailByActor ? (direction ? "Attacker" : "Target") : "Attack / Skill",detailByActor ? "Source" : "Component","Type","Damage","DPS","Share"};
        for (unsigned i=0;i<6;++i) Heading(draw,headers[i],point(columns[i],141),scale,100,0.72f);
        Ui::SetCursorScreenPos(point(17,163));
        if (Ui::BeginChild("damage-sources",UiPoint(686 * scale.x,223 * scale.y),0,0 | ((addonsOpen || reportOpen) ? Ui::NoInputs : 0))) {
            if (cachedDetailRevision!=detailRevision || cachedDetailPlayer!=player || cachedDetailView!=&view || cachedDetailActors!=detailByActor || cachedDetailActor!=detailActor || cachedDetailName!=detailActorName || cachedDetailScale.x!=scale.x || cachedDetailScale.y!=scale.y) {
                MeterDetailRows(view,*player,detailByActor,detailActor,detailActorName,detailRows);
                detailHasLimit=std::any_of(detailRows.begin(),detailRows.end(),[](const auto& row) { return row.limited; });
                detailOffsets.clear(); detailOffsets.push_back(0);
                for (const auto& entry:detailRows) {
                    const float textHeight=std::max(MeterTextSize(entry.name,scale,194*scale.x).y,MeterTextSize(entry.component,scale,134*scale.x).y);
                    detailOffsets.push_back(detailOffsets.back()+std::max(25*scale.y,textHeight+9*scale.y));
                }
                cachedDetailRevision=detailRevision; cachedDetailPlayer=player; cachedDetailView=&view; cachedDetailActors=detailByActor;
                cachedDetailActor=detailActor; cachedDetailName=detailActorName; cachedDetailScale=scale;
            }
            const auto& rows=detailRows;
            const UiPoint listStart=Ui::GetCursorScreenPos(),clipTop=Ui::GetWindowPos(),clipSize=Ui::GetWindowSize();
            size_t first=static_cast<size_t>(std::upper_bound(detailOffsets.begin(),detailOffsets.end(),clipTop.y-listStart.y)-detailOffsets.begin());
            if (first) --first;
            first=std::min(first,rows.size());
            size_t last=static_cast<size_t>(std::lower_bound(detailOffsets.begin(),detailOffsets.end(),clipTop.y+clipSize.y-listStart.y)-detailOffsets.begin());
            last=std::min(last,rows.size());
            Ui::Dummy(UiPoint(0,detailOffsets[first]));
            for (size_t i=first;i<last;++i) {
                const MeterDetailRow& skill = rows[i];
                const float height=detailOffsets[i+1]-detailOffsets[i];
                const UiPoint row = Ui::GetCursorScreenPos();
                Ui::PushID(static_cast<int>(i));
                if (Ui::InvisibleButton("source",UiPoint(673 * scale.x,height)) && !skill.limited) {
                    if (detailByActor) { detailByActor=false; detailActor=skill.counterpartId; detailActorName=skill.counterpart; }
                    else detailSkill=skill.key;
                }
                UiDrawList* list = Ui::GetWindowDrawList();
                const bool hovered = Ui::IsItemHovered();
                const float fraction = player->damage > 0 ? static_cast<float>(std::min(1.0,skill.damage / player->damage)) : 0;
                nativeSkin.Row(list,row,UiPoint(673*scale.x,height-scale.y),scale,fraction,hovered);
                MeterText(list,skill.name,UiPoint(origin.x+25 * scale.x,row.y+5 * scale.y),scale,BodyColor,192 * scale.x);
                MeterText(list,skill.component,UiPoint(origin.x+232 * scale.x,row.y+5 * scale.y),scale,MutedColor,134 * scale.x);
                MeterText(list,skill.damageType,UiPoint(origin.x+376 * scale.x,row.y+5 * scale.y),scale,DamageColor(skill.damageType));
                char number[64];
                RightMeterText(list,FormatDamage(skill.damage).c_str(),UiPoint(origin.x+530 * scale.x,row.y+5 * scale.y),scale,BodyColor,76*scale.x);
                std::snprintf(number,sizeof(number),"%.0f",skill.dps);
                RightMeterText(list,number,UiPoint(origin.x+607 * scale.x,row.y+5 * scale.y),scale,BodyColor,68*scale.x);
                std::snprintf(number,sizeof(number),"%.1f%%",100 * fraction);
                RightMeterText(list,number,UiPoint(origin.x+681 * scale.x,row.y+5 * scale.y),scale,GoldColor,65*scale.x);
                if (hovered) {
                    char description[512];
                    const char* identity = skill.limited ? "The detail capacity was reached. Total damage and hits are preserved; these individual sources were not recorded.\n" : !std::strcmp(skill.name,"Other effects") ? "This is a combined row from older history. Its original skill breakdown was not recorded.\n" : !std::strcmp(skill.name,"Additional damage") ? "No named skill is attached to this damage event. It is not classified as a melee/ranged weapon hit or reflection; the exact item or effect is unknown.\n" : "";
                    char critical[160]{};
                    const auto& c = skill.critical;
                    const uint64_t count = uint64_t(c.weaponHits)+c.magicHits+c.otherHits;
                    if (!detailByActor && !skill.limited) {
                        if (c.known == skill.hits && count+c.reflectedHits == c.known)
                            CriticalRateText(critical,sizeof(critical),"Critical hits",c.total,static_cast<uint32_t>(count));
                        else std::snprintf(critical,sizeof(critical),"Critical hits: not recorded");
                    }
                    std::snprintf(description,sizeof(description),"%s\n%s / %s\n%u hits, %s damage.\n%s%s%s%s",skill.name,skill.component,skill.damageType,skill.hits,FormatDamage(skill.damage).c_str(),identity,critical,critical[0] ? "\n" : "",skill.limited ? "" : detailByActor ? "Click for skills." : "Click for hit details.");
                    QueueHelp(description,UiPoint(origin.x+size.x+5 * scale.x,row.y),scale,origin.x);
                }
                Ui::PopID();
            }
            Ui::Dummy(UiPoint(0,detailOffsets.back()-detailOffsets[last]));
            if (rows.empty()) BodyText(Ui::GetWindowDrawList(),"No damage recorded in this view.",Ui::GetCursorScreenPos(),scale,MutedColor);
        }
        Ui::EndChild();
        }
        draw->AddLine(point(23,390),point(694,390),UI_COLOR(109,79,33,200),scale.y);
        draw->PushClipRect(point(23,detailHeight-47),point(697,detailHeight-18));
        BodyText(draw,detailHasLimit ? "Detail limit reached; total damage is preserved" : detailActorName.empty() ? (selectedPet ? "Pet damage received, grouped across all summons of this type" : "Effective HP damage observed by this client") : detailActorName.c_str(),point(23,detailHeight-47),scale,detailHasLimit ? GoldColor : MutedColor,674*scale.x);
        draw->PopClipRect();
        if (HoverArea(point(23,391),UiPoint(570 * scale.x,20 * scale.y)))
            QueueHelp("Counts actual HP removed, capped at the target's remaining HP. Only combat simulated by this client is visible. Distant party damage and pet ownership may be unavailable.",point(725,320),scale,origin.x);
        if (!addonsOpen && !reportOpen) RegisterHitArea();
    }
    Ui::End();
    if (close) { detailSkill = 0; selectedCharacter = 0; selectedPet = 0; historyOpen = false; historySelected = 0; detailActor = 0; detailActorName.clear(); detailByActor = true; }
    else if (back) BackFromDetails();
}
