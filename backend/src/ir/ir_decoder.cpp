#include "ir/ir_decoder.hpp"

#include <cmath>
#include <iomanip>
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

bool TryDecodeKelvinator128(const std::vector<uint16_t>& t, DecodedIrSignal& out)
{
    // Two 8-byte blocks: each block has hdr(2) + 32 bits(64) + 3-bit footer(6) + gap(2) + 32 bits(64) + end(2) = 140 entries
    // Total ~278..282 entries
    if (t.size() < 260) return false;
    if (!MatchDuration(t[0], 9010, 0.22) || !MatchDuration(t[1], 4505, 0.22)) return false;

    std::vector<uint8_t> bytes(16, 0);
    size_t idx = 0;

    for (int blk = 0; blk < 2; ++blk)
    {
        if (idx + 2 > t.size()) return false;
        if (!MatchDuration(t[idx], 9010, 0.25) || !MatchDuration(t[idx + 1], 4505, 0.25)) return false;
        idx += 2;

        // First 4 bytes (LSB first)
        for (int b = 0; b < 4; ++b)
        {
            uint8_t val = 0;
            for (int bit = 0; bit < 8; ++bit)
            {
                if (idx + 2 > t.size()) return false;
                if (!MatchDuration(t[idx], 680, 0.38)) return false;
                if (MatchDuration(t[idx + 1], 1530, 0.32)) val |= static_cast<uint8_t>(1U << bit);
                else if (!MatchDuration(t[idx + 1], 510, 0.42)) return false;
                idx += 2;
            }
            bytes[blk * 8 + b] = val;
        }

        // 3-bit footer (0b010) + gap mark/space (~680 / ~19975)
        if (idx + 8 > t.size()) return false;
        idx += 6;  // skip 3-bit footer
        if (!MatchDuration(t[idx], 680, 0.42) || t[idx + 1] < 10000) return false;
        idx += 2;

        // Second 4 bytes (LSB first)
        for (int b = 0; b < 4; ++b)
        {
            uint8_t val = 0;
            for (int bit = 0; bit < 8; ++bit)
            {
                if (idx + 2 > t.size()) return false;
                if (!MatchDuration(t[idx], 680, 0.38)) return false;
                if (MatchDuration(t[idx + 1], 1530, 0.32)) val |= static_cast<uint8_t>(1U << bit);
                else if (!MatchDuration(t[idx + 1], 510, 0.42)) return false;
                idx += 2;
            }
            bytes[blk * 8 + 4 + b] = val;
        }

        // Block end mark/space
        if (blk == 0)
        {
            if (idx + 2 > t.size()) return false;
            if (!MatchDuration(t[idx], 680, 0.42) || t[idx + 1] < 15000) return false;
            idx += 2;
        }
    }

    const uint8_t b0 = bytes[0];
    const uint8_t b1 = bytes[1];
    const uint8_t b2 = bytes[2];
    const uint8_t b4 = bytes[4];

    const bool power = (b0 & 0x08) != 0;
    const int mode_num = b0 & 0x07;
    const char* mode_str = "cool";
    const char* mode_cn = "制冷";
    switch (mode_num)
    {
        case 0: mode_str = "auto"; mode_cn = "自动"; break;
        case 1: mode_str = "cool"; mode_cn = "制冷"; break;
        case 2: mode_str = "dry";  mode_cn = "除湿"; break;
        case 3: mode_str = "fan";  mode_cn = "送风"; break;
        case 4: mode_str = "heat"; mode_cn = "制热"; break;
        default: break;
    }
    const int temp = 16 + (b1 & 0x0F);
    const int basic_fan = (b0 >> 4) & 0x03;
    const int ext_fan = (b4 >> 4) & 0x07;
    const int fan_val = ext_fan > 0 ? ext_fan : basic_fan;
    const std::string fan_str = fan_val == 0 ? "auto" : std::to_string(std::min(fan_val, 5));
    const bool swing_v = (b0 & 0x40) != 0;
    const bool turbo = (b2 & 0x10) != 0;
    const bool light = (b2 & 0x20) != 0;

    out.protocol = "GREE_YAP0F";
    out.kind = "ac";
    out.bits = 128;
    out.code = FormatBytesHex(bytes);
    out.ac_state = {
        {"power", power},
        {"mode", mode_str},
        {"temp", temp},
        {"fan", fan_str},
        {"swingV", swing_v},
        {"swingH", (b4 & 0x10) != 0},
        {"turbo", turbo},
        {"light", light},
        {"sleep", false},
        {"quiet", (bytes[12] & 0x80) != 0},
        {"model", "yap0f"},
    };
    std::ostringstream desc;
    desc << "格力 YAP0F (128位) · " << (power ? "开机" : "关机") << " · " << mode_cn << " " << temp << "°C · 风速 "
         << (fan_str == "auto" ? "自动" : fan_str + "档");
    out.description = desc.str();
    return true;
}

bool TryDecodeGree64(const std::vector<uint16_t>& t, DecodedIrSignal& out)
{
    // Single 8-byte Gree frame: hdr(2) + 32 bits(64) + 3-bit footer(6) + gap(2) + 32 bits(64) + end(1-2) = 139..140
    if (t.size() < 135 || t.size() > 160) return false;
    if (!MatchDuration(t[0], 9000, 0.22) || !MatchDuration(t[1], 4500, 0.22)) return false;

    std::vector<uint8_t> bytes(8, 0);
    size_t idx = 2;
    for (int b = 0; b < 4; ++b)
    {
        uint8_t val = 0;
        for (int bit = 0; bit < 8; ++bit)
        {
            if (idx + 2 > t.size()) return false;
            if (!MatchDuration(t[idx], 620, 0.42)) return false;
            if (MatchDuration(t[idx + 1], 1600, 0.32)) val |= static_cast<uint8_t>(1U << bit);
            else if (!MatchDuration(t[idx + 1], 540, 0.45)) return false;
            idx += 2;
        }
        bytes[b] = val;
    }
    if (idx + 8 > t.size()) return false;
    idx += 6;
    if (!MatchDuration(t[idx], 620, 0.45) || t[idx + 1] < 10000) return false;
    idx += 2;

    for (int b = 0; b < 4; ++b)
    {
        uint8_t val = 0;
        for (int bit = 0; bit < 8; ++bit)
        {
            if (idx + 2 > t.size()) return false;
            if (!MatchDuration(t[idx], 620, 0.42)) return false;
            if (MatchDuration(t[idx + 1], 1600, 0.32)) val |= static_cast<uint8_t>(1U << bit);
            else if (!MatchDuration(t[idx + 1], 540, 0.45)) return false;
            idx += 2;
        }
        bytes[4 + b] = val;
    }

    const bool power = (bytes[0] & 0x08) != 0;
    const int temp = 16 + (bytes[1] & 0x0F);
    const int mode_num = bytes[0] & 0x07;
    const char* mode_str = "cool";
    const char* mode_cn = "制冷";
    switch (mode_num)
    {
        case 0: mode_str = "auto"; mode_cn = "自动"; break;
        case 1: mode_str = "cool"; mode_cn = "制冷"; break;
        case 2: mode_str = "dry";  mode_cn = "除湿"; break;
        case 3: mode_str = "fan";  mode_cn = "送风"; break;
        case 4: mode_str = "heat"; mode_cn = "制热"; break;
        default: break;
    }

    out.protocol = "GREE";
    out.kind = "ac";
    out.bits = 64;
    out.code = FormatBytesHex(bytes);
    out.ac_state = {
        {"power", power},
        {"mode", mode_str},
        {"temp", temp},
        {"fan", "auto"},
        {"swingV", (bytes[0] & 0x40) != 0},
        {"swingH", false},
        {"turbo", (bytes[2] & 0x10) != 0},
        {"light", (bytes[2] & 0x20) != 0},
        {"sleep", (bytes[0] & 0x80) != 0},
        {"quiet", false},
        {"model", "yaw1f"},
    };
    std::ostringstream desc;
    desc << "格力空调 (64位) · " << (power ? "开机" : "关机") << " · " << mode_cn << " " << temp << "°C";
    out.description = desc.str();
    return true;
}

bool TryDecodeNec(const std::vector<uint16_t>& t, DecodedIrSignal& out)
{
    // Standard NEC: 9000/4500 header + 32 bits (64 entries) + trailing mark = 67..68 entries
    if (t.size() < 67 || t.size() > 72) return false;
    if (!MatchDuration(t[0], 9000, 0.22) || !MatchDuration(t[1], 4500, 0.22)) return false;

    uint64_t code = 0;
    for (int i = 0; i < 32; ++i)
    {
        const size_t idx = 2 + i * 2;
        if (!MatchDuration(t[idx], 560, 0.42)) return false;
        code <<= 1;
        if (MatchDuration(t[idx + 1], 1690, 0.30))
        {
            code |= 1ULL;
        }
        else if (!MatchDuration(t[idx + 1], 560, 0.45))
        {
            return false;
        }
    }

    out.protocol = "NEC";
    out.kind = "key";
    out.bits = 32;
    out.code = FormatHex(code, 32);
    out.description = "NEC 32位通用遥控按键（常见于电视/电风扇/机顶盒/灯带）";
    return true;
}

bool TryDecodeSamsung(const std::vector<uint16_t>& t, DecodedIrSignal& out)
{
    if (t.size() < 67 || t.size() > 72) return false;
    if (!MatchDuration(t[0], 4500, 0.22) || !MatchDuration(t[1], 4500, 0.22)) return false;

    uint64_t code = 0;
    for (int i = 0; i < 32; ++i)
    {
        const size_t idx = 2 + i * 2;
        if (!MatchDuration(t[idx], 560, 0.42)) return false;
        code <<= 1;
        if (MatchDuration(t[idx + 1], 1690, 0.30))
        {
            code |= 1ULL;
        }
        else if (!MatchDuration(t[idx + 1], 560, 0.45))
        {
            return false;
        }
    }

    out.protocol = "SAMSUNG";
    out.kind = "key";
    out.bits = 32;
    out.code = FormatHex(code, 32);
    out.description = "三星 SAMSUNG 32位遥控按键";
    return true;
}

bool TryDecodeSony(const std::vector<uint16_t>& t, DecodedIrSignal& out)
{
    // Sony SIRC: 2400/600 header + 12 / 15 / 20 bits (mark=1200 for 1, 600 for 0; space=600)
    if (t.size() < 25) return false;
    if (!MatchDuration(t[0], 2400, 0.25) || !MatchDuration(t[1], 600, 0.40)) return false;

    uint64_t code = 0;
    int bits = 0;
    for (size_t idx = 2; idx < t.size() && bits < 20; idx += 2)
    {
        const uint16_t mark = t[idx];
        if (MatchDuration(mark, 1200, 0.32))
        {
            code = (code << 1) | 1ULL;
        }
        else if (MatchDuration(mark, 600, 0.40))
        {
            code <<= 1;
        }
        else
        {
            break;
        }
        ++bits;
        if (idx + 1 < t.size() && t[idx + 1] > 3000) break;  // inter-frame gap
    }

    if (bits != 12 && bits != 15 && bits != 20) return false;
    out.protocol = "SONY";
    out.kind = "key";
    out.bits = bits;
    out.code = FormatHex(code, bits);
    out.freq_khz = 40;
    out.description = "索尼 SONY SIRC " + std::to_string(bits) + "位按键（40kHz）";
    return true;
}

bool TryDecodeLg(const std::vector<uint16_t>& t, DecodedIrSignal& out)
{
    // LG 28-bit: ~8500/4200 or 9000/4500 header + 28 bits (56 entries) + stop mark = 59 entries
    if (t.size() < 59 || t.size() > 64) return false;
    if (!MatchDuration(t[0], 8500, 0.25) || !MatchDuration(t[1], 4200, 0.25)) return false;

    uint64_t code = 0;
    for (int i = 0; i < 28; ++i)
    {
        const size_t idx = 2 + i * 2;
        if (!MatchDuration(t[idx], 550, 0.45)) return false;
        code <<= 1;
        if (MatchDuration(t[idx + 1], 1600, 0.32))
        {
            code |= 1ULL;
        }
        else if (!MatchDuration(t[idx + 1], 550, 0.45))
        {
            return false;
        }
    }

    out.protocol = "LG";
    out.kind = "key";
    out.bits = 28;
    out.code = FormatHex(code, 28);
    out.description = "LG 28位遥控按键";
    return true;
}

bool TryDecodePanasonic(const std::vector<uint16_t>& t, DecodedIrSignal& out)
{
    // Panasonic 48-bit Kaseikyo: 3500/1750 header + 48 bits (96 entries) + stop = 99 entries
    if (t.size() < 99 || t.size() > 106) return false;
    if (!MatchDuration(t[0], 3500, 0.25) || !MatchDuration(t[1], 1750, 0.25)) return false;

    uint64_t code = 0;
    for (int i = 0; i < 48; ++i)
    {
        const size_t idx = 2 + i * 2;
        if (!MatchDuration(t[idx], 435, 0.45)) return false;
        code <<= 1;
        if (MatchDuration(t[idx + 1], 1300, 0.35))
        {
            code |= 1ULL;
        }
        else if (!MatchDuration(t[idx + 1], 435, 0.45))
        {
            return false;
        }
    }

    out.protocol = "PANASONIC";
    out.kind = "key";
    out.bits = 48;
    out.code = FormatHex(code, 48);
    out.description = "松下 PANASONIC 48位遥控按键";
    return true;
}

bool TryDecodeKonka(const std::vector<uint16_t>& t, DecodedIrSignal& out)
{
    // Konka 16-bit TV protocol: 3000/3000 header + 16 bits (500 mark; 2500=1, 1500=0) + footer
    if (t.size() < 35 || t.size() > 42) return false;
    if (!MatchDuration(t[0], 3000, 0.25) || !MatchDuration(t[1], 3000, 0.25)) return false;

    uint64_t code = 0;
    for (int i = 0; i < 16; ++i)
    {
        const size_t idx = 2 + i * 2;
        if (!MatchDuration(t[idx], 500, 0.45)) return false;
        code <<= 1;
        if (MatchDuration(t[idx + 1], 2500, 0.28))
        {
            code |= 1ULL;
        }
        else if (!MatchDuration(t[idx + 1], 1500, 0.30))
        {
            return false;
        }
    }

    out.protocol = "KONKA";
    out.kind = "raw";  // Replay via Raw RMT for exact Konka footer timing
    out.bits = 16;
    out.code = FormatHex(code, 16);
    out.description = "康佳 KONKA 16位电视遥控按键（建议存为 Raw 波形精准重放）";
    return true;
}

bool TryDecodeJvc(const std::vector<uint16_t>& t, DecodedIrSignal& out)
{
    // JVC 16-bit: 8400/4200 header + 16 bits (525 mark; 1575=1, 525=0)
    if (t.size() < 35 || t.size() > 40) return false;
    if (!MatchDuration(t[0], 8400, 0.25) || !MatchDuration(t[1], 4200, 0.25)) return false;

    uint64_t code = 0;
    for (int i = 0; i < 16; ++i)
    {
        const size_t idx = 2 + i * 2;
        if (!MatchDuration(t[idx], 525, 0.45)) return false;
        code <<= 1;
        if (MatchDuration(t[idx + 1], 1575, 0.32))
        {
            code |= 1ULL;
        }
        else if (!MatchDuration(t[idx + 1], 525, 0.45))
        {
            return false;
        }
    }

    out.protocol = "JVC";
    out.kind = "raw";
    out.bits = 16;
    out.code = FormatHex(code, 16);
    out.description = "JVC 16位遥控按键";
    return true;
}

bool TryDecodeDaikinOrHaierAc(const std::vector<uint16_t>& t, DecodedIrSignal& out)
{
    // Haier AC: 3000/3000 + 3000/4500 header, > 150 pulses
    if (t.size() > 140 && MatchDuration(t[0], 3000, 0.25) && MatchDuration(t[1], 3000, 0.25) &&
        MatchDuration(t[2], 3000, 0.25) && MatchDuration(t[3], 4500, 0.25))
    {
        out.protocol = "HAIER_AC";
        out.kind = "raw";
        out.bits = static_cast<int>((t.size() - 6) / 2);
        out.description = "海尔 HAIER 空调全状态帧（共 " + std::to_string(t.size()) + " 段脉冲，可 Raw 重放或使用海尔空调面板）";
        return true;
    }
    // Daikin AC: long multi-frame with 3480/1740 header
    if (t.size() > 130 && MatchDuration(t[0], 3480, 0.25) && MatchDuration(t[1], 1740, 0.25))
    {
        out.protocol = "DAIKIN_AC";
        out.kind = "raw";
        out.bits = static_cast<int>((t.size() - 4) / 2);
        out.description = "大金 DAIKIN 空调全状态帧（共 " + std::to_string(t.size()) + " 段脉冲，可 Raw 重放或使用大金空调面板）";
        return true;
    }
    return false;
}

bool TryDecodeMideaAc(const std::vector<uint16_t>& t, DecodedIrSignal& out)
{
    // Midea AC: 4400/4400 header + 48 bits (96 entries)
    if (t.size() < 99 || t.size() > 210) return false;
    if (!MatchDuration(t[0], 4400, 0.22) || !MatchDuration(t[1], 4400, 0.22)) return false;

    uint64_t code = 0;
    for (int i = 0; i < 48; ++i)
    {
        const size_t idx = 2 + i * 2;
        if (idx + 1 >= t.size()) return false;
        if (!MatchDuration(t[idx], 560, 0.42)) return false;
        code <<= 1;
        if (MatchDuration(t[idx + 1], 1600, 0.32))
        {
            code |= 1ULL;
        }
        else if (!MatchDuration(t[idx + 1], 560, 0.45))
        {
            return false;
        }
    }

    out.protocol = "MIDEA";
    out.kind = "raw";
    out.bits = 48;
    out.code = FormatHex(code, 48);
    out.description = "美的 MIDEA 空调 48位帧（可直接 Raw 重放或使用美的空调面板）";
    return true;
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
        {"decodedBy", "dd-cloud"},
    };
    if (!ac_state.is_null())
    {
        j["acState"] = ac_state;
    }
    return j;
}

DecodedIrSignal IrDecoder::Decode(const std::vector<uint16_t>& timings, int freq_khz)
{
    DecodedIrSignal out;
    out.freq_khz = freq_khz > 0 ? freq_khz : 38;
    out.timings = timings;

    if (timings.size() < 10)
    {
        out.description = "脉冲过短（" + std::to_string(timings.size()) + " 段），可能是干扰信号";
        return out;
    }

    if (TryDecodeKelvinator128(timings, out)) return out;
    if (TryDecodeGree64(timings, out)) return out;
    if (TryDecodeDaikinOrHaierAc(timings, out)) return out;
    if (TryDecodeNec(timings, out)) return out;
    if (TryDecodeSamsung(timings, out)) return out;
    if (TryDecodeMideaAc(timings, out)) return out;
    if (TryDecodePanasonic(timings, out)) return out;
    if (TryDecodeLg(timings, out)) return out;
    if (TryDecodeKonka(timings, out)) return out;
    if (TryDecodeJvc(timings, out)) return out;
    if (TryDecodeSony(timings, out)) return out;

    out.protocol = "UNKNOWN";
    out.kind = "raw";
    out.description = "未匹配标准协议（共 " + std::to_string(timings.size()) + " 段微秒脉冲），可直接保存为 Raw 原始波形重放";
    return out;
}
} // namespace spacestation::ir
