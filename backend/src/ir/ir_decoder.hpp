#pragma once

#include <nlohmann/json.hpp>

#include <cstdint>
#include <string>
#include <vector>

namespace spacestation::ir
{
struct DecodedIrSignal
{
    std::string protocol{"UNKNOWN"};
    std::string kind{"raw"};  // "ac" | "key" | "raw"
    std::string code;
    int bits{0};
    int freq_khz{38};
    std::string description;
    nlohmann::json ac_state;  // populated when kind == "ac"
    std::vector<uint16_t> timings;

    nlohmann::json ToJson() const;
};

class IrDecoder
{
  public:
    static DecodedIrSignal Decode(const std::vector<uint16_t>& timings, int freq_khz = 38);
};
} // namespace spacestation::ir
