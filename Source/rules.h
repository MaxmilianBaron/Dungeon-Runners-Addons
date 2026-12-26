#pragma once
#include <cstddef>
#include <cstdint>
struct CriticalHits;
struct HitStatistics;
struct ArmorPiece { unsigned width, height, x, y; };
struct BankShape { unsigned width,height; };
struct BankSearch { BankShape page,item,excluded; unsigned x,y; };
struct RuleText { const char* data; size_t length; };
extern "C" {
bool dr_trade_text(RuleText,size_t,bool);
bool dr_trade_cursor(RuleText);
bool dr_offer(RuleText,unsigned,RuleText,RuleText,bool);
bool dr_trade_item(RuleText,RuleText,size_t);
bool dr_health(unsigned,unsigned);
bool dr_settings(unsigned*,size_t);
int dr_bank_scratch(const int*,const BankSearch*,const BankShape*,size_t,uint64_t*);
bool dr_valid_critical(const CriticalHits*,uint32_t);
bool dr_valid_stats(const HitStatistics*,const CriticalHits*,uint32_t,double);
uint32_t dr_history_hash(uint32_t,const void*,size_t);
void dr_armor_layout(ArmorPiece*,unsigned*,unsigned*);
void dr_record_hit(HitStatistics*,uint32_t,bool,bool);
unsigned dr_bank_category(unsigned);
unsigned dr_equipment_order(unsigned);
bool dr_fits(const int*, unsigned, unsigned, unsigned, unsigned, unsigned, unsigned, int);
int dr_space(const uint32_t*, unsigned, unsigned, unsigned, unsigned);
void dr_critical(CriticalHits*, uint8_t, bool, bool);
bool dr_trade_key(const char*, size_t, bool);
}
