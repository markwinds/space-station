#include "ir/ir_decoder.hpp"

#include <IRac.h>
#include <IRrecv.h>
#include <IRremoteESP8266.h>
#include <IRutils.h>

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <mutex>
#include <sstream>

namespace spacestation::ir
{
namespace
{
bool MatchDuration(uint16_t actual, int expected, double tol = 0.28)
{
    const double diff = std::abs(static_cast<double>(actual) - static_cast<double>(expected));
    const double margin = std::max(140.0, static_cast<double>(expected) * tol);
    return diff <= margin;
}

std::string FormatHex(uint64_t value, int bits)
{
    const int hex_digits = std::max(2, (bits + 3) / 4);
    std::ostringstream oss;
    oss << "0x" << std::uppercase << std::hex << std::setw(hex_digits) << std::setfill('0') << value;
    return oss.str();
}

std::string FormatBytesHex(const std::vector<uint8_t>& bytes)
{
    std::ostringstream oss;
    oss << "0x" << std::uppercase << std::hex;
    for (uint8_t b : bytes)
    {
        oss << std::setw(2) << std::setfill('0') << static_cast<int>(b);
    }
    return oss.str();
}

bool TryDecodeKonka(const std::vector<uint16_t>& t, DecodedIrSignal& out)
{
    // Konka 16-bit TV protocol (often repeats 2-3 times in one press, e.g. 37 / 75 / 113 pulses)
    if (t.size() < 35) return false;
    if (!MatchDuration(t[0], 3000, 0.25) || !MatchDuration(t[1], 3000, 0.25)) return false;

    uint64_t code = 0;
    for (int i = 0; i < 16; ++i)
    {
        const size_t idx = 2 + static_cast<size_t>(i) * 2;
        if (!MatchDuration(t[idx], 500, 0.45)) return false;
        code <<= 1;
        if (MatchDuration(t[idx + 1], 2500, 0.28)) code |= 1ULL;
        else if (!MatchDuration(t[idx + 1], 1500, 0.30)) return false;
    }

    const int addr = static_cast<int>((code >> 8) & 0xFF);
    const int cmd = static_cast<int>(code & 0xFF);
    std::ostringstream desc;
    desc << "康佳 KONKA 16位电视按键 · 地址 " << FormatHex(addr, 8) << " · 键码 " << FormatHex(cmd, 8);

    out.protocol = "KONKA";
    out.kind = "key";
    out.bits = 16;
    out.code = FormatHex(code, 16);
    out.description = desc.str();
    return true;
}

void AnalyzeUnknownSignal(const std::vector<uint16_t>& t, DecodedIrSignal& out)
{
    out.protocol = "UNKNOWN";
    out.kind = "raw";

    const bool has_header = (t.size() >= 6 && t[0] > 1800 && t[1] > 1200);
    const size_t start = has_header ? 2 : 0;

    std::vector<uint16_t> spaces;
    for (size_t i = start + 1; i < t.size(); i += 2)
    {
        if (t[i] < 6000) spaces.push_back(t[i]);
    }

    std::ostringstream desc;
    desc << "未匹配内置 110+ 协议（" << t.size() << "段脉冲";
    if (has_header) desc << "，引导头 " << t[0] << "/" << t[1] << "µs";

    if (spaces.size() >= 8)
    {
        std::vector<uint16_t> sorted = spaces;
        std::sort(sorted.begin(), sorted.end());
        const uint16_t lo = sorted[sorted.size() / 6];
        const uint16_t hi = sorted[(sorted.size() * 5) / 6];
        if (hi > lo * 1.6)
        {
            const uint16_t threshold = static_cast<uint16_t>((lo + hi) / 2);
            std::vector<uint8_t> bytes((spaces.size() + 7) / 8, 0);
            for (size_t i = 0; i < spaces.size(); ++i)
            {
                if (spaces[i] >= threshold)
                {
                    bytes[i / 8] |= static_cast<uint8_t>(1U << (7 - (i % 8)));
                }
            }
            out.bits = static_cast<int>(spaces.size());
            out.code = FormatBytesHex(bytes);
            desc << "，自动推测约 " << spaces.size() << "位脉宽码，0≈" << lo << "µs / 1≈" << hi << "µs";
        }
    }
    desc << "），可直接保存为 Raw 波形重放";
    out.description = desc.str();
}

std::string MapStdMode(stdAc::opmode_t mode)
{
    switch (mode)
    {
        case stdAc::opmode_t::kAuto: return "auto";
        case stdAc::opmode_t::kCool: return "cool";
        case stdAc::opmode_t::kDry:  return "dry";
        case stdAc::opmode_t::kFan:  return "fan";
        case stdAc::opmode_t::kHeat: return "heat";
        default: return "cool";
    }
}

std::string MapStdFan(stdAc::fanspeed_t fan)
{
    switch (fan)
    {
        case stdAc::fanspeed_t::kMin:    return "1";
        case stdAc::fanspeed_t::kLow:    return "2";
        case stdAc::fanspeed_t::kMedium: return "3";
        case stdAc::fanspeed_t::kHigh:   return "4";
        case stdAc::fanspeed_t::kMax:    return "5";
        default: return "auto";
    }
}

bool IsStandardKeyProtocol(decode_type_t dt)
{
    switch (dt)
    {
        case decode_type_t::NEC:
        case decode_type_t::SONY:
        case decode_type_t::SAMSUNG:
        case decode_type_t::LG:
        case decode_type_t::RC5:
        case decode_type_t::RC6:
        case decode_type_t::PANASONIC:
            return true;
        default:
            return false;
    }
}
} // namespace

nlohmann::json DecodedIrSignal::ToJson() const
{
    nlohmann::json j = {
        {"protocol", protocol},
        {"kind", kind},
        {"code", code},
        {"bits", bits},
        {"freqKhz", freq_khz},
        {"description", description},
        {"timings", timings},
        {"decodedBy", "dd-irremoteesp8266"},
    };
    if (!ac_state.is_null()) j["acState"] = ac_state;
    return j;
}

DecodedIrSignal IrDecoder::Decode(const std::vector<uint16_t>& timings, int freq_khz)
{
    DecodedIrSignal out;
    out.freq_khz = freq_khz > 0 ? freq_khz : 38;
    out.timings = timings;

    if (timings.size() < 3)
    {
        out.description = "脉冲过短（" + std::to_string(timings.size()) + " 段），可能是干扰信号";
        return out;
    }

    // 1. Run full IRremoteESP8266 110+ protocol C++ decoder (thread-safe via mutex)
    {
        static std::mutex decode_mutex;
        std::lock_guard lock(decode_mutex);

        static IRrecv host_irrecv(0);
        std::vector<uint16_t> rawbuf(timings.size() + 2, 0);
        for (size_t i = 0; i < timings.size(); ++i)
        {
            const uint32_t ticks = (static_cast<uint32_t>(timings[i]) + (kRawTick / 2)) / kRawTick;
            rawbuf[i + 1] = static_cast<uint16_t>(std::clamp<uint32_t>(ticks, 1, 65535));
        }

        decode_results results{};
        results.rawbuf = rawbuf.data();
        results.rawlen = static_cast<uint16_t>(timings.size() + 1);
        results.overflow = false;

        // Timings from ESP32 resultToRawArray() already compensated kMarkExcess once;
        // pass max_skip=0, noise_floor=0 and use 0 extra mark excess via IRrecv::decode.
        if (host_irrecv.decode(&results) && results.decode_type != decode_type_t::UNKNOWN)
        {
            // Gree 128-bit (YAP0F20 / Kelvinator) sends 4 blocks (~279 pulses), whereas
            // true 64-bit Gree (YAW1F) only sends 2 blocks (~139 pulses). When a 279-pulse
            // Gree frame falls back from decodeKelvinator to decodeGree due to timing jitter
            // or minor variant tail bits, promote it back to 128-bit KELVINATOR (yap0f).
            const bool is_gree_128_fallback =
                (results.decode_type == decode_type_t::GREE && timings.size() >= 220);

            out.protocol = is_gree_128_fallback
                               ? std::string{"KELVINATOR"}
                               : typeToString(results.decode_type, results.repeat);
            out.bits = is_gree_128_fallback ? 128 : static_cast<int>(results.bits);
            out.code = resultToHexidecimal(&results);

            if (results.decode_type == decode_type_t::SONY) out.freq_khz = 40;
            else if (results.decode_type == decode_type_t::RC5 || results.decode_type == decode_type_t::RC6) out.freq_khz = 36;

            // Check if it's an AC protocol supported by IRAcUtils
            stdAc::state_t ac{};
            if (IRAcUtils::decodeToState(&results, &ac))
            {
                const bool is_128_gree =
                    (results.decode_type == decode_type_t::KELVINATOR || is_gree_128_fallback);
                out.kind = "ac";
                out.ac_state = {
                    {"power", ac.power},
                    {"mode", MapStdMode(ac.mode)},
                    {"temp", static_cast<int>(std::round(ac.degrees))},
                    {"fan", MapStdFan(ac.fanspeed)},
                    {"swingV", ac.swingv != stdAc::swingv_t::kOff},
                    {"swingH", ac.swingh != stdAc::swingh_t::kOff},
                    {"turbo", ac.turbo},
                    {"light", ac.light},
                    {"sleep", ac.sleep >= 0},
                    {"quiet", ac.quiet},
                    {"model", is_128_gree ? "yap0f" : "yaw1f"},
                };
                const std::string ac_desc = IRAcUtils::resultAcToString(&results);
                out.description = ac_desc.empty()
                                      ? ("空调协议 " + out.protocol + " (" + std::to_string(out.bits) + "位)")
                                      : ac_desc;
            }
            else if (IsStandardKeyProtocol(results.decode_type) && !results.repeat && results.bits > 0 && results.bits <= 64)
            {
                out.kind = "key";
                out.description = "IRremoteESP8266 识别: " + out.protocol + " (" + std::to_string(out.bits) + "位)";
            }
            else
            {
                out.kind = "raw";
                out.description = "IRremoteESP8266 识别: " + out.protocol + " (" + std::to_string(out.bits) + "位，建议 Raw 重放)";
            }
            return out;
        }
    }

    // 2. Custom Konka 16-bit TV fallback (not in standard IRremoteESP8266)
    if (TryDecodeKonka(timings, out)) return out;

    // 3. Generic pulse-distance bitstream analyzer fallback
    AnalyzeUnknownSignal(timings, out);
    return out;
}
} // namespace spacestation::ir
