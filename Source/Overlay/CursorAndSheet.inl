static const char* CursorColorNames[] = {"Red","Yellow","White","Green","Cyan","Blue","Purple","Pink","Rainbow"};
static const UiColor CursorColors[] = {UI_COLOR(255,32,32,255),UI_COLOR(255,220,32,255),UI_COLOR(255,255,255,255),UI_COLOR(64,255,64,255),UI_COLOR(32,230,255,255),UI_COLOR(80,128,255,255),UI_COLOR(180,80,255,255),UI_COLOR(255,80,180,255)};

static void DrawCursorRing(UiPoint center,float radius,float scale,unsigned choice,bool preview=false) {
    if (choice>=CursorColorCount) return;
    auto& ring = preview ? previewCursorRing : combatCursorRing;
    const bool rainbow=choice==CursorRainbowColor;
    ring.Draw(graphics,Ui::GetForegroundDrawList(),center,radius,scale,rainbow ? UI_WHITE : CursorColors[choice],rainbow);
}

static void DrawCursorSettings(UiPoint origin,UiPoint scale) {
    auto point = [origin,scale](float x,float y) { return At(origin,scale,x,y); };
    auto* draw = Ui::GetWindowDrawList();
    Heading(draw,"Cursor Circle",point(34,20),scale,280);
    if (OptionRow("Cursor circle:",draftCursorOptions.enabled ? "On" : "Off",point(10,58),scale,"Highlights the cursor during your combat, including your pet. Works independently of Damage Meter.",point(355,58),origin.x)) draftCursorOptions.enabled = !draftCursorOptions.enabled;
    const auto size = std::to_string(draftCursorOptions.radius);
    const int step = OptionRow("Ring size:",size.c_str(),point(10,96),scale,"Radius in game UI pixels.",point(355,96),origin.x);
    if (step) draftCursorOptions.radius = static_cast<unsigned>(std::clamp(static_cast<int>(draftCursorOptions.radius) + step * 2,12,40));
    const int shade = OptionRow("Color:",CursorColorNames[draftCursorOptions.color],point(10,134),scale,"Choose a solid color or a rainbow ring.",point(355,134),origin.x);
    if (shade) draftCursorOptions.color = (draftCursorOptions.color + (shade > 0 ? 1 : CursorColorCount-1)) % CursorColorCount;
    DrawCursorRing(point(75,214),draftCursorOptions.radius * scale.y,scale.y,draftCursorOptions.color,true);
    BodyText(draw,"Hides after 10 seconds without damage dealt or received.",point(130,183),UiPoint(scale.x*.85f,scale.y*.85f),BodyColor,185 * scale.x);
    if (!cursorMessage.empty()) BodyText(draw,cursorMessage.c_str(),point(34,265),scale,GoldColor,282 * scale.x);
    if (DrawSkinControl("Okay",point(24,290),scale,&okayRect)) {
        if (SaveCursorSettings()) { cursorOptions = draftCursorOptions; if (!cursorOptions.enabled) cursorCombatUntil = 0; activeAddon = nullptr; }
        else cursorMessage = "Settings could not be saved.";
    }
    if (DrawSkinControl("Back",point(185,290),scale,&cancelRect)) activeAddon = nullptr;
}

static bool CombatCursorPosition(UiPoint& center) {
    if (!addonRegistry.CombatCursor() || !cursorOptions.enabled || !worldVisible || WindowsCompat::Milliseconds() >= cursorCombatUntil || !gameWindow || GetForegroundWindow() != gameWindow) return false;
    POINT pointer{};
    RECT client{};
    if (!GetCursorPos(&pointer) || !ScreenToClient(gameWindow,&pointer) || !GetClientRect(gameWindow,&client) || !PtInRect(&client,pointer) || client.right <= 0 || client.bottom <= 0) return false;
    const auto display = Ui::GetIO().DisplaySize;
    center = {pointer.x * display.x / client.right,pointer.y * display.y / client.bottom};
    return true;
}

static void DrawCharacterSheet() {
    if (!addonRegistry.CharacterSheet() || !characterSheetEnabled || !ValidCharacterSheet(characterSheetFrame)) return;
    const auto& frame = characterSheetFrame;
    const auto display = Ui::GetIO().DisplaySize;
    const auto scale = GameScale();
    const float textSize = valueFont->SizeForEm(14 * scale.y);
    Ui::SetNextWindowPos(UiPoint(0,0));
    Ui::SetNextWindowSize(display);
    if (Ui::Begin("##CharacterSheetStats",nullptr,SurfaceFlags | Ui::NoInputs | Ui::NoSavedSettings)) {
        auto* draw = Ui::GetWindowDrawList();
        const UiColor color = UI_COLOR(255,255,255,static_cast<unsigned>(255 * frame.opacity));
        char crit[32] = "N/A", magicCrit[32] = "N/A", movement[32] = "N/A", stunResist[32] = "N/A";
        if (frame.criticalValid) std::snprintf(crit,sizeof(crit),"%.2f%%",SheetCriticalPercent(frame.critical,frame.pvp));
        if (frame.magicCriticalValid) std::snprintf(magicCrit,sizeof(magicCrit),"%.2f%%",SheetCriticalProbability(frame.magicCritical));
        if (frame.movementValid) std::snprintf(movement,sizeof(movement),"%.0f%%",frame.movement);
        if (frame.stunResistValid) std::snprintf(stunResist,sizeof(stunResist),"%.1f%%",frame.stunResist);
        const char* texts[] = {"Weapon Crit:",crit,"Magic Crit:",magicCrit,"Stun Resist:",stunResist,"Movement:",movement};
        for (unsigned i = 0; i < frame.cells.size(); ++i) {
            const auto& cell = frame.cells[i];
            const auto extent = valueFont->CalcTextSizeA(textSize,FLT_MAX,0,texts[i]);
            const float space = cell.w * display.x - extent.x;
            const float x = cell.x * display.x + (i & 1 ? space : 0);
            const float y = cell.y * display.y;
            draw->PushClipRect(UiPoint(cell.x * display.x,y),UiPoint((cell.x + cell.w) * display.x,(cell.y + cell.h) * display.y),true);
            draw->AddText(valueFont,textSize,UiPoint(std::round(x),std::round(y)),color,texts[i]);
            draw->PopClipRect();
        }
        const auto& section = frame.section;
        const UiPoint a(section.x * display.x,section.y * display.y), b((section.x + section.w) * display.x,(section.y + section.h) * display.y);
        const UiColor line = UI_COLOR(0,0,0,static_cast<unsigned>(135 * frame.opacity));
        draw->AddLine(UiPoint(a.x,a.y + 24 * scale.y),UiPoint(b.x,a.y + 24 * scale.y),line,std::max(1.0f,scale.y * .6f));
        draw->AddLine(UiPoint(a.x,a.y + 46 * scale.y),UiPoint(b.x,a.y + 46 * scale.y),line,std::max(1.0f,scale.y * .6f));
        draw->AddLine(UiPoint((a.x+b.x)*.5f,a.y),UiPoint((a.x+b.x)*.5f,b.y),line,std::max(1.0f,scale.x * .6f));
        const auto mouse = Ui::GetIO().MousePos;
        const float rowTop = frame.cells[0].y * display.y;
        if (mouse.x >= a.x && mouse.x <= b.x && mouse.y >= rowTop && mouse.y <= b.y &&
            (!characterInputTest || characterInputTest(mouse.x / display.x,mouse.y / display.y,false))) {
            const bool left = mouse.x < (a.x+b.x)*.5f;
            const bool top = mouse.y < a.y + 46 * scale.y;
            std::string tooltip = top ? (left ? "Critical hit chance with weapons." : "Critical hit chance with magic skills.") :
                left ? (frame.pvp ? "Chance to resist stun from players." : "Chance to resist stun from equal-level enemies.") : "Current movement speed.\n100% = unmodified speed.";
            if (top && !left && frame.magicSkills[0]) { tooltip += "\n"; tooltip += frame.magicSkills.data(); }
            help.text.clear();
            QueueHelp(tooltip.c_str(),UiPoint(b.x + 8 * scale.x,top ? rowTop : frame.cells[4].y * display.y),scale,a.x,true);
            DrawHelp();
        }
        for (const auto& resistance : frame.resistances) {
            const auto& bounds = resistance.bounds;
            if (bounds.w <= 0 || bounds.h <= 0 || mouse.x < bounds.x * display.x || mouse.x >= (bounds.x + bounds.w) * display.x ||
                mouse.y < bounds.y * display.y || mouse.y >= (bounds.y + bounds.h) * display.y ||
                (characterInputTest && !characterInputTest(mouse.x / display.x,mouse.y / display.y,false))) continue;
            char tooltip[160] = "Chance to resist: N/A";
            const char* reference = frame.pvp ? "Against players." : "Against equal-level enemies.";
            if (resistance.valid) {
                if (resistance.weapon == resistance.magic)
                    std::snprintf(tooltip,sizeof(tooltip),"Chance to resist: %.1f%%\n%s",resistance.weapon / 256.0,reference);
                else
                    std::snprintf(tooltip,sizeof(tooltip),"Chance to resist:\nWeapon: %.1f%%\nMagic: %.1f%%\n%s",resistance.weapon / 256.0,resistance.magic / 256.0,reference);
            }
            help.text.clear();
            QueueHelp(tooltip,UiPoint(b.x + 8 * scale.x,bounds.y * display.y),scale,a.x,true);
            DrawHelp();
            break;
        }
    }
    Ui::End();
}
