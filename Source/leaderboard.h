#pragma once
#include "json_rules.h"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <locale>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace Leaderboard {
constexpr size_t BodyLimit = 128 * 1024;
enum class Feed : unsigned { Level, Gold, Played, Pvp, Week, Count };
enum class Category : unsigned { Level, Gold, Played, Rating, Count };
struct Row {
    std::string name, characterClass;
    unsigned level = 0, rank = 0;
    std::optional<uint64_t> gold, played, reached;
    std::optional<double> rating;
};
struct Board {
    std::vector<Row> rows;
    uint64_t generated = 0;
    bool stale = false;
};

namespace Json {
struct Value {
    enum class Type { Null, Bool, Number, String, Array, Object } type = Type::Null;
    std::string text;
    std::vector<Value> array;
    std::map<std::string,Value> object;
    const Value* Find(const char* key) const {
        const auto it = object.find(key);
        return type == Type::Object && it != object.end() ? &it->second : nullptr;
    }
};
struct Document {
    std::vector<RuleJsonNode> nodes;
    std::vector<uint8_t> text;
    RuleJsonDocument parsed{};

    explicit Document(std::string_view input) {
        if (input.empty() || input.size()>BodyLimit) throw std::runtime_error("Invalid leaderboard response.");
        nodes.resize(std::min(RuleJsonNodeLimit,input.size()));
        text.resize(input.size());
        if (dr_json_parse(reinterpret_cast<const uint8_t*>(input.data()),input.size(),
                          nodes.data(),nodes.size(),text.data(),text.size(),&parsed)!=0)
            throw std::runtime_error("Invalid leaderboard response.");
    }
};

class Reader {
    std::string_view source;
    [[noreturn]] static void Fail() { throw std::runtime_error("Invalid leaderboard response."); }
    static std::string Text(const std::vector<unsigned char>& text,uint32_t offset,uint32_t length) {
        if (offset==RuleJsonNoText || length>text.size() || offset>text.size()-length) Fail();
        return std::string(reinterpret_cast<const char*>(text.data()+offset),length);
    }
    static Value Convert(uint32_t index,const std::vector<RuleJsonNode>& nodes,const std::vector<unsigned char>& text) {
        if (index>=nodes.size()) Fail();
        const auto& node=nodes[index];
        Value result;
        switch (node.kind) {
        case 0: result.type=Value::Type::Null; result.text=Text(text,node.text_offset,node.text_len); break;
        case 1: result.type=Value::Type::Bool; result.text=Text(text,node.text_offset,node.text_len); break;
        case 2: result.type=Value::Type::Number; result.text=Text(text,node.text_offset,node.text_len); break;
        case 3: result.type=Value::Type::String; result.text=Text(text,node.text_offset,node.text_len); break;
        case 4:
            result.type=Value::Type::Array;
            for (auto child=node.first_child;child!=RuleJsonNoNode;child=nodes[child].next_sibling) {
                if (child>=nodes.size()) Fail();
                result.array.push_back(Convert(child,nodes,text));
            }
            break;
        case 5:
            result.type=Value::Type::Object;
            for (auto child=node.first_child;child!=RuleJsonNoNode;child=nodes[child].next_sibling) {
                if (child>=nodes.size()) Fail();
                auto key=Text(text,nodes[child].key_offset,nodes[child].key_len);
                auto value=Convert(child,nodes,text);
                if (!result.object.emplace(std::move(key),std::move(value)).second) Fail();
            }
            break;
        default: Fail();
        }
        return result;
    }
public:
    explicit Reader(std::string_view input) : source(input) {}
    Value Parse() const {
        const Document document(source);
        return Convert(document.parsed.root,document.nodes,document.text);
    }
};
inline uint64_t Integer(const Value& value,uint64_t limit=INT64_MAX) {
    uint64_t number=0;
    const auto parsed=std::from_chars(value.text.data(),value.text.data()+value.text.size(),number);
    if (value.type!=Value::Type::Number || parsed.ec!=std::errc{} || parsed.ptr!=value.text.data()+value.text.size() || number>limit) throw std::runtime_error("Invalid leaderboard number.");
    return number;
}
inline double Decimal(const std::string& value) {
    std::istringstream input(value);
    input.imbue(std::locale::classic());
    double number=0;
    input>>std::noskipws>>number;
    if (!input || !input.eof() || !std::isfinite(number) || number<0 || number>static_cast<double>(INT64_MAX)) throw std::runtime_error("Invalid leaderboard number.");
    return number;
}
}

namespace Rules {
struct Span { uint32_t offset,len; };
struct Entry {
    uint64_t gold,played,reached;
    Span name,characterClass,rating;
    uint32_t level,rank;
};
struct Header { uint64_t generated; uint32_t count,stale; };
static_assert(sizeof(Entry)==56 && sizeof(Header)==16);
extern "C" int32_t dr_board_read(const RuleJsonDocument&,const RuleJsonNode*,const uint8_t*,unsigned,Entry*,Header&);
extern "C" unsigned dr_board_feed(unsigned,bool);
extern "C" size_t dr_board_format(uint64_t,bool,uint8_t*);

inline std::string Format(uint64_t value,bool duration) {
    uint8_t buffer[40]{};
    const auto length=dr_board_format(value,duration,buffer);
    return {reinterpret_cast<const char*>(buffer),length};
}
}

inline Board Parse(std::string_view input,Feed feed) {
    Json::Document document(input);
    Rules::Header header{};
    std::vector<Rules::Entry> rows(100);
    const auto status=Rules::dr_board_read(document.parsed,document.nodes.data(),document.text.data(),
                                           static_cast<unsigned>(feed),rows.data(),header);
    switch (status) {
    case 0: break;
    case 2: throw std::runtime_error("Invalid leaderboard number.");
    case 3: throw std::runtime_error("Invalid leaderboard text.");
    case 4: throw std::runtime_error("Duplicate leaderboard player.");
    case 5: throw std::runtime_error("Missing leaderboard values.");
    default: throw std::runtime_error("Unsupported leaderboard response.");
    }
    const auto text=[&](Rules::Span field) {
        if (field.len>document.parsed.text_len || field.offset>document.parsed.text_len-field.len)
            throw std::runtime_error("Invalid leaderboard text.");
        return std::string(reinterpret_cast<const char*>(document.text.data()+field.offset),field.len);
    };
    Board board;
    board.generated=header.generated;
    board.stale=header.stale!=0;
    board.rows.reserve(header.count);
    for (uint32_t i=0;i<header.count;++i) {
        const auto& raw=rows[i];
        Row row;
        row.name=text(raw.name);
        row.characterClass=text(raw.characterClass);
        row.level=raw.level;
        row.rank=raw.rank;
        if (raw.gold!=UINT64_MAX) row.gold=raw.gold;
        if (raw.played!=UINT64_MAX) row.played=raw.played;
        if (raw.reached!=UINT64_MAX) row.reached=raw.reached;
        if (raw.rating.len) row.rating=Json::Decimal(text(raw.rating));
        board.rows.push_back(std::move(row));
    }
    return board;
}
inline std::optional<uint64_t> Metric(const Row& row,Category category) {
    switch (category) {
    case Category::Level: return row.reached;
    case Category::Gold: return row.gold;
    case Category::Played: return row.played;
    default: return std::nullopt;
    }
}
inline std::vector<Row> View(const Board& board,Category category) {
    std::vector<Row> rows;
    for (const auto& row:board.rows) if (category!=Category::Level || row.level==100) rows.push_back(row);
    return rows;
}
inline Feed SelectedFeed(Category category,bool week) {
    return static_cast<Feed>(Rules::dr_board_feed(static_cast<unsigned>(category),week));
}
inline std::string Number(uint64_t value) { return Rules::Format(value,false); }
inline std::string Duration(uint64_t value) { return Rules::Format(value,true); }
inline std::string Rating(double value) {
    std::ostringstream output;
    output.imbue(std::locale::classic());
    output<<std::fixed<<std::setprecision(2)<<value;
    std::string text=output.str();
    for (int i=static_cast<int>(text.find('.'))-3;i>0;i-=3) text.insert(static_cast<size_t>(i),",");
    return text;
}
}
