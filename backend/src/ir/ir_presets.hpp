#pragma once

#include <nlohmann/json.hpp>

#include <string>
#include <vector>

namespace spacestation::ir
{
struct PresetButton
{
    std::string id;
    std::string label;
    std::string icon;
    std::string protocol;  // e.g. "konka", "nec", "sony", "samsung", "lg", "rc6", "panasonic"
    std::string code;      // hex string e.g. "0x020B"
    int bits{32};
    int span{1};           // 1, 2, or 3 in 3-col grid
    std::string color;     // "default" | "primary" | "danger" | "warning" | "success"
};

struct IrPreset
{
    std::string id;
    std::string name;
    std::string brand;
    std::string category;  // "ac" | "tv" | "fan" | "stb"
    std::string kind;      // "ac" | "custom"
    std::string protocol;  // canonical lower-case protocol for sending
    std::string model;     // for AC e.g. "yap0f", "yaw1f"
    std::vector<std::string> match_protocols;  // upper-case decoded protocol names that match
    std::string address_prefix;  // upper-case hex prefix (without 0x) for address-cluster match
    std::vector<PresetButton> buttons;

    nlohmann::json ToButtonsJson() const;
    nlohmann::json ToSummaryJson() const;
};

struct CapturedSignalInput
{
    std::string protocol;
    std::string kind;
    std::string code;
    int bits{0};
    nlohmann::json ac_state;
};

struct PresetMatchResult
{
    const IrPreset* preset{nullptr};
    int score{0};
    int exact_hits{0};
    int address_hits{0};
    int total_signals{0};
    std::vector<std::string> matched_keys;
    nlohmann::json detected_ac_state;

    nlohmann::json ToJson() const;
};

class IrPresetLibrary
{
  public:
    static const std::vector<IrPreset>& All();
    static const IrPreset* FindById(const std::string& id);
    static std::vector<PresetMatchResult> Match(const std::vector<CapturedSignalInput>& signals, size_t max_results = 6);
    static std::vector<PresetMatchResult> MatchByQuery(const std::string& query, size_t max_results = 6);
};
} // namespace spacestation::ir
