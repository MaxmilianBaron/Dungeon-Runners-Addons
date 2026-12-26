#pragma once
#include <cstddef>
#include <cstdint>

constexpr int32_t DR_HISTORY_OK = 0;
constexpr int32_t DR_HISTORY_INVALID_ARGUMENT = 1;
constexpr int32_t DR_HISTORY_INVALID_FORMAT = 2;
constexpr int32_t DR_HISTORY_INVALID_DATA = 3;
constexpr int32_t DR_HISTORY_CHECKSUM = 4;
constexpr int32_t DR_HISTORY_OUTPUT_TOO_SMALL = 5;
constexpr int32_t DR_HISTORY_WORKSPACE_TOO_SMALL = 6;
constexpr int32_t DR_HISTORY_TOO_LARGE = 7;
constexpr int32_t DR_HISTORY_DUPLICATE = 8;

extern "C" size_t dr_history_workspace_size();
extern "C" size_t dr_history_max_bytes();
extern "C" int32_t dr_history_normalize(const uint8_t*,size_t,uint8_t*,size_t,
    uint8_t*,size_t,size_t*);
