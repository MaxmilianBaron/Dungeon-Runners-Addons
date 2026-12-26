static bool SetSheetGeometry(uintptr_t node,const NativeCharacterSheet::Geometry& bounds) {
    NativeReader reader(image,CopyMemoryChecked,LookupLabel);
    const uintptr_t type = reader.Pointer(node);
    if ((type != image + 0x4ba0c0 && type != image + 0x449ee8) || reader.Pointer(type + 0xa4) != image + 0x27fc60 || reader.Pointer(type + 0xac) != image + 0x27fed0) return false;
    using Setter = void (__thiscall*)(void*,const int32_t*,bool);
    __try {
        reinterpret_cast<Setter>(image + 0x27fc60)(reinterpret_cast<void*>(node),bounds.data(),false);
        reinterpret_cast<Setter>(image + 0x27fed0)(reinterpret_cast<void*>(node),bounds.data() + 2,false);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

static bool MovePendingLayout(uintptr_t node) {
    NativeReader reader(image,CopyMemoryChecked,LookupLabel);
    const auto function = reader.Pointer(reader.Pointer(node)+0xf8);
    if (function < image+0x1000 || function >= image+0x430000) return false;
    using Layout = void (__thiscall*)(void*);
    __try { reinterpret_cast<Layout>(function)(reinterpret_cast<void*>(node)); return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

static bool SetMoveGeometry(uintptr_t node,const NativeMoveLayout::Geometry& bounds,unsigned panel,bool resized) {
    using Setter = void (__thiscall*)(void*,const int32_t*,bool);
    using Layout = void (__thiscall*)(void*);
    __try {
        reinterpret_cast<Setter>(image+0x27fc60)(reinterpret_cast<void*>(node),bounds.data(),false);
        if (resized) {
            reinterpret_cast<Setter>(image+0x27fed0)(reinterpret_cast<void*>(node),bounds.data()+2,false);
        }
        if (panel == unsigned(MovePanel::Minimap)) reinterpret_cast<Layout>(image+0x53630)(reinterpret_cast<void*>(node));
        else if (resized && panel == unsigned(MovePanel::Chat)) reinterpret_cast<Layout>(image+0x281d50)(reinterpret_cast<void*>(node));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

static MoveProjection moveProjection;
using LoadProjection = void (__thiscall*)(void*,unsigned,const float*);

extern "C" void __fastcall MoveProjectionLoad(uintptr_t graphics,uintptr_t,unsigned mode,const float* matrix) {
    const auto original = reinterpret_cast<LoadProjection>(MoveProjectionOriginal);
    if (mode != 2 || graphics != MoveProjectionTarget) { original(reinterpret_cast<void*>(graphics),mode,matrix); return; }
    std::array<float,16> source;
    if (!CopyMemoryChecked(reinterpret_cast<uintptr_t>(matrix),source.data(),sizeof(source))) { original(reinterpret_cast<void*>(graphics),mode,matrix); return; }
    const auto projected = moveProjection.Apply(source);
    original(reinterpret_cast<void*>(graphics),mode,projected.data());
}

static bool WriteMoveClip(uintptr_t address,const std::array<int32_t,4>& clip) {
    __try { std::memcpy(reinterpret_cast<void*>(address),clip.data(),sizeof(clip)); return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

static void DrawEffectTimers(const NativeReader& reader) {
    EffectFrame effects;
    if (MeterOverlayEffectsEnabled()) NativeCooldowns(reader,image).SampleEffects(effects);
    MeterOverlayEffects(&effects);
    const auto graphics = reader.Pointer(image+0x533a44);
    const auto device = reinterpret_cast<IDirect3DDevice9*>(reader.Pointer(graphics+0x1c));
    MeterOverlayLayer(device,AddonUiLayer::Effects);
}

void __fastcall MoveControlDraw(uintptr_t control,uintptr_t function,uintptr_t event) {
    using Draw = void (__thiscall*)(void*,void*);
    const auto original = reinterpret_cast<Draw>(function);
    NativeReader reader(image,CopyMemoryChecked,LookupLabel);
    NativeMoveLayout::Geometry natural{}, displayed{};
    std::array<float,16> projection{};
    std::array<int32_t,4> clip{};
    std::array<int32_t,2> offset{};
    const auto graphics = reader.Pointer(event+0x28);
    const auto matrixEnd = reader.Pointer(graphics+0x1c0), matrixBegin = reader.Pointer(graphics+0x1bc);
    const auto clipEnd = reader.Pointer(event+0x5c), clipBegin = reader.Pointer(event+0x58);
    const auto offsetEnd = reader.Pointer(event+0x48), offsetBegin = reader.Pointer(event+0x44);
    const auto& frame = moveLayout.Frame();
    const bool valid = !MoveProjectionTarget && frame.width >= 320 && frame.height >= 200 &&
        matrixEnd >= matrixBegin+64 && matrixEnd-matrixBegin <= 4096 && (matrixEnd-matrixBegin)%64 == 0 &&
        clipEnd >= clipBegin+16 && clipEnd-clipBegin <= 4096 && (clipEnd-clipBegin)%16 == 0 &&
        offsetEnd >= offsetBegin+8 && offsetEnd-offsetBegin <= 4096 && (offsetEnd-offsetBegin)%8 == 0 &&
        reader.Read(matrixEnd-64,projection) && reader.Read(clipEnd-16,clip) && reader.Read(offsetEnd-8,offset);
    const int panel = valid ? moveLayout.BeginDraw(reader,control,SetMoveGeometry,natural,displayed) : -1;
    if (panel < 0) { original(reinterpret_cast<void*>(control),reinterpret_cast<void*>(event)); return; }
    const float sx = float(displayed[2])/natural[2], sy = float(displayed[3])/natural[3];
    auto logicalClip = clip;
    for (unsigned i = 0; i < 4; ++i) {
        const unsigned axis = i%2;
        const float edge = offset[axis]+(clip[i]-offset[axis])/(axis ? sy : sx);
        logicalClip[i] = static_cast<int32_t>(i < 2 ? std::ceil(edge) : std::floor(edge));
    }
    const auto load = reinterpret_cast<LoadProjection>(MoveProjectionOriginal);
    moveProjection = MoveProjection::Around(float(offset[0]),float(offset[1]),sx,sy,frame.width,frame.height);
    const auto adjusted = moveProjection.Apply(projection);
    const bool clipWritten = WriteMoveClip(clipEnd-16,logicalClip);
    if (!clipWritten) {
        SetMoveGeometry(control,displayed,MovePanelCount,true);
        original(reinterpret_cast<void*>(control),reinterpret_cast<void*>(event));
        return;
    }
    MoveProjectionTarget = graphics;
    load(reinterpret_cast<void*>(graphics),2,adjusted.data());
    try {
        original(reinterpret_cast<void*>(control),reinterpret_cast<void*>(event));
    } catch (...) {
        MoveProjectionTarget = 0;
        load(reinterpret_cast<void*>(graphics),2,projection.data());
        const auto end = reader.Pointer(event+0x5c), begin = reader.Pointer(event+0x58);
        if (end >= begin && end-begin == clipEnd-clipBegin) WriteMoveClip(end-16,clip);
        SetMoveGeometry(control,displayed,MovePanelCount,true);
        throw;
    }
    MoveProjectionTarget = 0;
    load(reinterpret_cast<void*>(graphics),2,projection.data());
    const auto end = reader.Pointer(event+0x5c), begin = reader.Pointer(event+0x58);
    if (end >= begin && end-begin == clipEnd-clipBegin) WriteMoveClip(end-16,clip);
    moveLayout.EndDraw(reader,image,static_cast<unsigned>(panel),SetMoveGeometry,MovePendingLayout);
    if (panel == int(MovePanel::Buffs) && reader.InWorld()) DrawEffectTimers(reader);
}
