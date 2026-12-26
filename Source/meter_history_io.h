#pragma once
#include <windows.h>
#include "native_meter.h"
#include "history_rules.h"
#include <filesystem>
#include <fstream>
#include <memory>
#include <streambuf>

struct DungeonRecord {
    uint64_t id = 0;
    int64_t started = 0, ended = 0;
    uint32_t flags = 0;
    char title[128]{}, ending[48]{};
    MeterView view{}, taken{};
    static DWORD WriteHistory(const std::filesystem::path&,uint32_t,const std::vector<std::shared_ptr<const DungeonRecord>>&);
};
struct DungeonHistoryView { std::vector<DungeonRecord> records; char status[128]{}; };
struct DungeonHistorySnapshot { std::vector<std::shared_ptr<const DungeonRecord>> records; char status[128]{}; };

extern "C" bool dr_meter_view(double,const PlayerRow*,size_t,const PetRow*,size_t,const SkillRow*,size_t,
    const TargetRow*,size_t,const DetailRow*,size_t);
inline bool ValidMeterView(const MeterView& view) {
    return dr_meter_view(view.duration,view.players,view.playerCount,view.pets,view.petCount,
        view.skills.data(),view.skills.size(),view.targets.data(),view.targets.size(),view.details.data(),view.details.size());
}
inline bool ValidDungeonRecord(const DungeonRecord& record) {
    return record.id && record.id!=UINT64_MAX && record.started>0 && record.ended>=record.started && record.ended<=32503680000LL && record.flags<=7 &&
        std::memchr(record.title,0,sizeof(record.title)) && std::memchr(record.ending,0,sizeof(record.ending)) && record.view.playerCount &&
        !record.view.petCount && ValidMeterView(record.view) && ValidMeterView(record.taken);
}

namespace MeterHistoryIO {
constexpr uint32_t Magic=0x34485244;
constexpr uint64_t MaxBytes=128ull*1024*1024;
#pragma pack(push,1)
struct RecordHeader { uint64_t id; int64_t started,ended; uint32_t flags; char title[128],ending[48]; };
struct ViewHeader { uint32_t players; double duration; uint32_t pets,skills,targets,details; };
#pragma pack(pop)
static_assert(sizeof(RecordHeader)==204 && sizeof(ViewHeader)==28);

inline void Hash(uint32_t& sum,const void* data,size_t size) {
    sum=dr_history_hash(sum,data,size);
}
struct Output {
    std::ofstream& stream;
    uint32_t checksum=2166136261u;
    uint64_t bytes=0;
    bool Put(const void* data,size_t size) {
        if (!size) return true;
        if (size>MaxBytes-bytes) return false;
        stream.write(static_cast<const char*>(data),size);
        if (!stream) return false;
        Hash(checksum,data,size); bytes+=size; return true;
    }
};
struct Input {
    std::istream& stream;
    uint64_t remaining;
    uint32_t checksum=2166136261u;
    bool Get(void* data,size_t size) {
        if (!size) return true;
        if (size>remaining) return false;
        stream.read(static_cast<char*>(data),size);
        if (!stream) return false;
        Hash(checksum,data,size); remaining-=size; return true;
    }
};
inline bool WriteView(Output& out,const MeterView& view) {
    const ViewHeader header{view.playerCount,view.duration,view.petCount,static_cast<uint32_t>(view.skills.size()),static_cast<uint32_t>(view.targets.size()),static_cast<uint32_t>(view.details.size())};
    return out.Put(&header,sizeof(header)) && out.Put(view.players,view.playerCount*sizeof(PlayerRow)) && out.Put(view.pets,view.petCount*sizeof(PetRow)) &&
        out.Put(view.skills.data(),view.skills.size()*sizeof(SkillRow)) && out.Put(view.targets.data(),view.targets.size()*sizeof(TargetRow)) && out.Put(view.details.data(),view.details.size()*sizeof(DetailRow));
}
inline bool ReadView(Input& in,MeterView& view) {
    ViewHeader header{};
    if (!in.Get(&header,sizeof(header)) || header.players>MeterPlayers || header.pets>MeterPets ||
        header.skills>MeterSkills || header.targets>MeterTargets || header.details>MeterDetails) return false;
    const uint64_t size=uint64_t(header.players)*sizeof(PlayerRow)+uint64_t(header.pets)*sizeof(PetRow)+
        uint64_t(header.skills)*sizeof(SkillRow)+uint64_t(header.targets)*sizeof(TargetRow)+uint64_t(header.details)*sizeof(DetailRow);
    if (size>in.remaining) return false;
    view.playerCount=header.players; view.petCount=header.pets; view.duration=header.duration;
    view.skills.resize(header.skills); view.targets.resize(header.targets); view.details.resize(header.details);
    if (!in.Get(view.players,header.players*sizeof(PlayerRow)) || !in.Get(view.pets,header.pets*sizeof(PetRow)) ||
        !in.Get(view.skills.data(),view.skills.size()*sizeof(SkillRow)) ||
        !in.Get(view.targets.data(),view.targets.size()*sizeof(TargetRow)) ||
        !in.Get(view.details.data(),view.details.size()*sizeof(DetailRow))) return false;
    for (size_t i=0;i<view.skills.size();++i) if (!view.skills[i].key) view.skills[i].key=i+1;
    return true;
}

inline const char* ReadCurrent(std::istream& stream,uint64_t size,const uint32_t* header,std::vector<DungeonRecord>& records) {
    constexpr auto invalid="Invalid history data or checksum; previous file left untouched.";
    if (size<16 || header[0]!=Magic || header[1]!=5 || header[2]>20)
        return "History format is invalid; previous file left untouched.";
    Input input{stream,size-16};
    records.resize(header[2]);
    for (auto& record:records) {
        RecordHeader metadata{};
        if (!input.Get(&metadata,sizeof(metadata))) return invalid;
        record.id=metadata.id; record.started=metadata.started; record.ended=metadata.ended; record.flags=metadata.flags;
        std::memcpy(record.title,metadata.title,sizeof(record.title));
        std::memcpy(record.ending,metadata.ending,sizeof(record.ending));
        if (!ReadView(input,record.view) || !ReadView(input,record.taken) || !ValidDungeonRecord(record)) return invalid;
    }
    if (input.remaining || input.checksum!=header[3]) return invalid;
    for (size_t i=0;i<records.size();++i) for (size_t j=0;j<i;++j)
        if (records[i].id==records[j].id) return "Duplicate history record.";
    return nullptr;
}

class ConvertedStream : public std::streambuf {
public:
    explicit ConvertedStream(std::vector<uint8_t>& data) {
        auto* start=reinterpret_cast<char*>(data.data());
        setg(start,start+16,start+data.size());
    }
};

inline const char* Convert(std::ifstream& stream,size_t size,std::vector<uint8_t>& normalized) {
    constexpr auto invalid="Invalid history data or checksum; previous file left untouched.";
    std::vector<uint8_t> bytes(size),workspace(dr_history_workspace_size());
    stream.seekg(0);
    if (!stream.read(reinterpret_cast<char*>(bytes.data()),static_cast<std::streamsize>(size))) return invalid;
    size_t required=0;
    const auto status=dr_history_normalize(bytes.data(),size,nullptr,0,workspace.data(),workspace.size(),&required);
    if (status==DR_HISTORY_INVALID_FORMAT) return "History format is invalid; previous file left untouched.";
    if (status==DR_HISTORY_DUPLICATE) return "Duplicate history record.";
    if (status!=DR_HISTORY_OUTPUT_TOO_SMALL || required<16 || required>MaxBytes) return invalid;
    normalized.resize(required);
    if (dr_history_normalize(bytes.data(),size,normalized.data(),normalized.size(),
                             workspace.data(),workspace.size(),&required)!=DR_HISTORY_OK || required!=normalized.size())
        return invalid;
    return nullptr;
}

inline bool Read(const std::filesystem::path& file,std::vector<DungeonRecord>& records,std::string& error) {
    records.clear(); error.clear();
    std::ifstream stream(file,std::ios::binary|std::ios::ate);
    if (!stream) {
        std::error_code code;
        if (std::filesystem::exists(file,code) || code) error="History could not be read; previous file left untouched.";
        return error.empty();
    }
    const auto size=stream.tellg();
    if (size<16 || static_cast<uint64_t>(size)>MaxBytes) {
        error="History size is invalid; previous file left untouched."; return false;
    }
    stream.seekg(0);
    uint32_t header[4]{};
    if (!stream.read(reinterpret_cast<char*>(header),sizeof(header))) {
        error="History format is invalid; previous file left untouched."; return false;
    }
    const char* failure=nullptr;
    // Stream current files directly. Only older layouts need a conversion buffer.
    if (header[0]==Magic && header[1]==5) {
        failure=ReadCurrent(stream,static_cast<uint64_t>(size),header,records);
    } else {
        std::vector<uint8_t> normalized;
        failure=Convert(stream,static_cast<size_t>(size),normalized);
        if (!failure) {
            std::memcpy(header,normalized.data(),sizeof(header));
            ConvertedStream buffer(normalized);
            std::istream converted(&buffer);
            failure=ReadCurrent(converted,normalized.size(),header,records);
        }
    }
    if (failure) { records.clear(); error=failure; return false; }
    return true;
}
}

inline DWORD DungeonRecord::WriteHistory(const std::filesystem::path& file,uint32_t,const std::vector<std::shared_ptr<const DungeonRecord>>& records) {
    if (records.size()>20) return ERROR_INVALID_DATA;
    for (const auto& record:records) if (!record || !ValidDungeonRecord(*record)) return ERROR_INVALID_DATA;
    auto pending=file; pending+=L".pending";
    std::ofstream stream(pending,std::ios::binary|std::ios::trunc);
    uint32_t header[]={MeterHistoryIO::Magic,5,static_cast<uint32_t>(records.size()),0};
    stream.write(reinterpret_cast<const char*>(header),sizeof(header));
    MeterHistoryIO::Output output{stream};
    for (const auto& record:records) {
        MeterHistoryIO::RecordHeader metadata{record->id,record->started,record->ended,record->flags,{},{}};
        std::memcpy(metadata.title,record->title,sizeof(metadata.title)); std::memcpy(metadata.ending,record->ending,sizeof(metadata.ending));
        if (!output.Put(&metadata,sizeof(metadata)) || !MeterHistoryIO::WriteView(output,record->view) || !MeterHistoryIO::WriteView(output,record->taken)) return ERROR_WRITE_FAULT;
    }
    header[3]=output.checksum; stream.seekp(0); stream.write(reinterpret_cast<const char*>(header),sizeof(header)); stream.close();
    if (!stream.good()) return ERROR_WRITE_FAULT;
    if (!MoveFileExW(pending.c_str(),file.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)) return GetLastError();
    return ERROR_SUCCESS;
}
