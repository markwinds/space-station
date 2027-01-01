#include "ir/ir_decoder.hpp"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <numeric>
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

// Generic helper for pulse-distance protocols (fixed mark, short/long space)
bool DecodePulseDistanceBits(const std::vector<uint16_t>& t,
                             size_t start_idx,
                             int nbits,
                             int mark_us,
                             int zero_space_us,
                             int one_space_us,
                             bool msb_first,
                             std::vector<uint8_t>& out_bytes)
{
    if (start_idx + static_cast<size_t>(nbits) * 2 > t.size()) return false;
    out_bytes.assign((nbits + 7) / 8, 0);
    for (int i = 0; i < nbits; ++i)
    {
        const size_t idx = start_idx + static_cast<size_t>(i) * 2;
        if (!MatchDuration(t[idx], mark_us, 0.45)) return false;
        bool bit_val = false;
        if (MatchDuration(t[idx + 1], one_space_us, 0.34))
        {
            bit_val = true;
        }
        else if (!MatchDuration(t[idx + 1], zero_space_us, 0.45))
        {
            return false;
        }
        if (bit_val)
        {
            const int byte_idx = i / 8;
            const int bit_pos = msb_first ? (7 - (i % 8)) : (i % 8);
            out_bytes[byte_idx] |= static_cast<uint8_t>(1U << bit_pos);
        }
    }
    return true;
}

uint64_t BytesToU64Msb(const std::vector<uint8_t>& bytes)
{
    uint64_t val = 0;
    for (size_t i = 0; i < bytes.size() && i < 8; ++i)
    {
        val = (val << 8) | bytes[i];
    }
    return val;
}

// ================= Air Conditioner Protocols =================

bool TryDecodeKelvinator128(const std::vector<uint16_t>& t, DecodedIrSignal& out)
{
    if (t.size() < 260) return false;
    if (!MatchDuration(t[0], 9010, 0.22) || !MatchDuration(t[1], 4505, 0.22)) return false;

    std::vector<uint8_t> bytes(16, 0);
    size_t idx = 0;
    for (int blk = 0; blk < 2; ++blk)
    {
        if (idx + 2 > t.size()) return false;
        if (!MatchDuration(t[idx], 9010, 0.25) || !MatchDuration(t[idx + 1], 4505, 0.25)) return false;
        idx += 2;

        std::vector<uint8_t> part1;
        if (!DecodePulseDistanceBits(t, idx, 32, 680, 510, 1530, false, part1)) return false;
        for (int b = 0; b < 4; ++b) bytes[blk * 8 + b] = part1[b];
        idx += 64;

        if (idx + 8 > t.size()) return false;
        idx += 6;  // 3-bit footer
        if (!MatchDuration(t[idx], 680, 0.45) || t[idx + 1] < 10000) return false;
        idx += 2;

        std::vector<uint8_t> part2;
        if (!DecodePulseDistanceBits(t, idx, 32, 680, 510, 1530, false, part2)) return false;
        for (int b = 0; b < 4; ++b) bytes[blk * 8 + 4 + b] = part2[b];
        idx += 64;

        if (blk == 0)
        {
            if (idx + 2 > t.size()) return false;
            if (!MatchDuration(t[idx], 680, 0.45) || t[idx + 1] < 15000) return false;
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

    out.protocol = "GREE_YAP0F";
    out.kind = "ac";
    out.bits = 128;
    out.code = FormatBytesHex(bytes);
    out.ac_state = {
        {"power", power},
        {"mode", mode_str},
        {"temp", temp},
        {"fan", fan_str},
        {"swingV", (b0 & 0x40) != 0},
        {"swingH", (b4 & 0x10) != 0},
        {"turbo", (b2 & 0x10) != 0},
        {"light", (b2 & 0x20) != 0},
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
    if (t.size() < 135 || t.size() > 165) return false;
    if (!MatchDuration(t[0], 9000, 0.22) || !MatchDuration(t[1], 4500, 0.22)) return false;

    std::vector<uint8_t> part1, part2;
    if (!DecodePulseDistanceBits(t, 2, 32, 620, 540, 1600, false, part1)) return false;
    size_t idx = 2 + 64 + 6;
    if (idx + 2 > t.size() || !MatchDuration(t[idx], 620, 0.45) || t[idx + 1] < 10000) return false;
    idx += 2;
    if (!DecodePulseDistanceBits(t, idx, 32, 620, 540, 1600, false, part2)) return false;

    std::vector<uint8_t> bytes(8);
    for (int i = 0; i < 4; ++i) { bytes[i] = part1[i]; bytes[4 + i] = part2[i]; }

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

bool TryDecodeAcSignatures(const std::vector<uint16_t>& t, DecodedIrSignal& out)
{
    // Haier AC: 3000/3000 + 3000/4500 header
    if (t.size() > 140 && MatchDuration(t[0], 3000, 0.25) && MatchDuration(t[1], 3000, 0.25) &&
        MatchDuration(t[2], 3000, 0.25) && MatchDuration(t[3], 4500, 0.25))
    {
        std::vector<uint8_t> bytes;
        const int nbits = std::min(176, static_cast<int>((t.size() - 6) / 2) & ~7);
        DecodePulseDistanceBits(t, 4, nbits, 520, 650, 1650, true, bytes);
        out.protocol = "HAIER_AC";
        out.kind = "raw";
        out.bits = nbits;
        if (!bytes.empty()) out.code = FormatBytesHex(bytes);
        out.description = "海尔 HAIER 空调全状态帧 (" + std::to_string(nbits) + "位，可 Raw 重放或使用海尔空调面板)";
        return true;
    }

    // TCL 112-bit AC: 3000/1650 header, ~227 pulses
    if (t.size() >= 210 && t.size() <= 245 && MatchDuration(t[0], 3000, 0.25) && MatchDuration(t[1], 1650, 0.25))
    {
        std::vector<uint8_t> bytes;
        DecodePulseDistanceBits(t, 2, 112, 500, 325, 1050, false, bytes);
        out.protocol = "TCL112AC";
        out.kind = "raw";
        out.bits = 112;
        if (!bytes.empty()) out.code = FormatBytesHex(bytes);
        out.description = "TCL 112位空调全状态帧（可 Raw 重放或使用 TCL 空调面板）";
        return true;
    }

    // Panasonic AC: 3500/1750 header, > 200 pulses (216-bit)
    if (t.size() >= 200 && MatchDuration(t[0], 3500, 0.25) && MatchDuration(t[1], 1750, 0.25))
    {
        out.protocol = "PANASONIC_AC";
        out.kind = "raw";
        out.bits = static_cast<int>((t.size() - 4) / 2);
        out.description = "松下 PANASONIC 空调全状态帧（" + std::to_string(t.size()) + "段脉冲）";
        return true;
    }

    // Daikin AC: 3480/1740 header, > 130 pulses
    if (t.size() >= 130 && MatchDuration(t[0], 3480, 0.25) && MatchDuration(t[1], 1740, 0.25))
    {
        out.protocol = "DAIKIN_AC";
        out.kind = "raw";
        out.bits = static_cast<int>((t.size() - 4) / 2);
        out.description = "大金 DAIKIN 空调全状态帧（" + std::to_string(t.size()) + "段脉冲）";
        return true;
    }

    // Mitsubishi / Hitachi / Fujitsu AC: ~3300/1650 header, > 120 pulses
    if (t.size() >= 120 && MatchDuration(t[0], 3300, 0.22) && MatchDuration(t[1], 1650, 0.22))
    {
        out.protocol = "MITSUBISHI_OR_HITACHI_AC";
        out.kind = "raw";
        out.bits = static_cast<int>((t.size() - 2) / 2);
        out.description = "三菱/日立/富士通系空调全状态帧（" + std::to_string(t.size()) + "段脉冲，支持 Raw 原样重放）";
        return true;
    }

    // Chigo AC: 6000/7300 header, > 160 pulses
    if (t.size() >= 160 && MatchDuration(t[0], 6000, 0.25) && MatchDuration(t[1], 7300, 0.25))
    {
        out.protocol = "CHIGO_AC";
        out.kind = "raw";
        out.bits = static_cast<int>((t.size() - 2) / 2);
        out.description = "志高 CHIGO 空调全状态帧（支持 Raw 原样重放）";
        return true;
    }

    // Aux / Kelon / Hisense AC: 9000/4500 header, >= 96 pulses (not Gree 64/128)
    if (t.size() >= 96 && MatchDuration(t[0], 9000, 0.22) && MatchDuration(t[1], 4500, 0.22))
    {
        const int nbits = static_cast<int>((t.size() - 2) / 2);
        std::vector<uint8_t> bytes;
        DecodePulseDistanceBits(t, 2, std::min(nbits, 128), 560, 560, 1680, false, bytes);
        out.protocol = (nbits >= 96) ? "AUX_OR_HISENSE_AC" : "KELON_AC";
        out.kind = "raw";
        out.bits = nbits;
        if (!bytes.empty()) out.code = FormatBytesHex(bytes);
        out.description = "奥克斯/海信/科龙系空调帧（~" + std::to_string(nbits) + "位，支持 Raw 原样重放）";
        return true;
    }

    // Midea / Toshiba AC: 4400/4400 header, >= 96 pulses
    if (t.size() >= 96 && MatchDuration(t[0], 4400, 0.22) && MatchDuration(t[1], 4400, 0.22))
    {
        std::vector<uint8_t> bytes;
        const int nbits = (t.size() >= 144) ? 72 : 48;
        DecodePulseDistanceBits(t, 2, nbits, 560, 560, 1600, true, bytes);
        out.protocol = (nbits == 72) ? "TOSHIBA_AC" : "MIDEA_AC";
        out.kind = "raw";
        out.bits = nbits;
        if (!bytes.empty()) out.code = FormatBytesHex(bytes);
        out.description = (nbits == 72) ? "东芝 TOSHIBA 72位空调帧（支持 Raw 重放）"
                                        : "美的 MIDEA 48位空调帧（支持 Raw 重放或使用美的空调面板）";
        return true;
    }

    // Coolix AC (24-bit, 4700/4400 header)
    if (t.size() >= 51 && t.size() <= 108 && MatchDuration(t[0], 4700, 0.22) && MatchDuration(t[1], 4400, 0.22))
    {
        std::vector<uint8_t> bytes;
        if (DecodePulseDistanceBits(t, 2, 24, 560, 560, 1680, true, bytes))
        {
            out.protocol = "COOLIX";
            out.kind = "raw";
            out.bits = 24;
            out.code = FormatBytesHex(bytes);
            out.description = "Coolix / 美的系 24位空调帧";
            return true;
        }
    }

    return false;
}

// ================= TV / Fan / Set-top Box / Audio Protocols =================

bool TryDecodeNecRepeat(const std::vector<uint16_t>& t, DecodedIrSignal& out)
{
    if (t.size() >= 3 && t.size() <= 5 &&
        MatchDuration(t[0], 9000, 0.22) && MatchDuration(t[1], 2250, 0.25) && MatchDuration(t[2], 560, 0.45))
    {
        out.protocol = "NEC_REPEAT";
        out.kind = "raw";
        out.bits = 0;
        out.code = "0xFFFFFFFF";
        out.description = "NEC 长按重复帧（请短按遥控器一次以捕获完整 32 位键码）";
        return true;
    }
    return false;
}

bool TryDecodeNec(const std::vector<uint16_t>& t, DecodedIrSignal& out)
{
    if (t.size() < 67 || t.size() > 76) return false;
    if (!MatchDuration(t[0], 9000, 0.22) || !MatchDuration(t[1], 4500, 0.22)) return false;

    std::vector<uint8_t> bytes;
    if (!DecodePulseDistanceBits(t, 2, 32, 560, 560, 1690, true, bytes)) return false;
    const uint64_t code = BytesToU64Msb(bytes);

    out.protocol = "NEC";
    out.kind = "key";
    out.bits = 32;
    out.code = FormatHex(code, 32);
    if ((code >> 16) == 0x77E1)
    {
        out.description = "Apple Remote (NEC 32位)";
    }
    else if (bytes[2] == static_cast<uint8_t>(~bytes[3]))
    {
        out.description = "标准 NEC 32位按键（小米/创维/海信/TCL/风扇/机顶盒/灯带）";
    }
    else
    {
        out.description = "NEC 扩展 32位按键（常见于电视/风扇/投影仪/机顶盒）";
    }
    return true;
}

bool TryDecodeSamsung(const std::vector<uint16_t>& t, DecodedIrSignal& out)
{
    if (!MatchDuration(t[0], 4500, 0.22) || !MatchDuration(t[1], 4500, 0.22)) return false;
    // Samsung 32-bit
    if (t.size() >= 67 && t.size() <= 74)
    {
        std::vector<uint8_t> bytes;
        if (DecodePulseDistanceBits(t, 2, 32, 560, 560, 1690, true, bytes))
        {
            out.protocol = "SAMSUNG";
            out.kind = "key";
            out.bits = 32;
            out.code = FormatHex(BytesToU64Msb(bytes), 32);
            out.description = "三星 SAMSUNG 32位遥控按键";
            return true;
        }
    }
    // Samsung36 (16 + gap + 20 bits)
    if (t.size() >= 76 && t.size() <= 82)
    {
        out.protocol = "SAMSUNG36";
        out.kind = "raw";
        out.bits = 36;
        out.description = "三星 SAMSUNG 36位遥控按键（建议存为 Raw 波形重放）";
        return true;
    }
    return false;
}

bool TryDecodeSony(const std::vector<uint16_t>& t, DecodedIrSignal& out)
{
    if (t.size() < 25) return false;
    if (!MatchDuration(t[0], 2400, 0.25) || !MatchDuration(t[1], 600, 0.42)) return false;

    uint64_t code = 0;
    int bits = 0;
    for (size_t idx = 2; idx < t.size() && bits < 20; idx += 2)
    {
        const uint16_t mark = t[idx];
        if (MatchDuration(mark, 1200, 0.34)) code = (code << 1) | 1ULL;
        else if (MatchDuration(mark, 600, 0.42)) code <<= 1;
        else break;
        ++bits;
        if (idx + 1 < t.size() && t[idx + 1] > 3000) break;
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
    if (t.size() < 59 || t.size() > 66) return false;
    if (!MatchDuration(t[0], 8500, 0.25) || !MatchDuration(t[1], 4200, 0.25)) return false;

    std::vector<uint8_t> bytes;
    if (!DecodePulseDistanceBits(t, 2, 28, 550, 550, 1600, true, bytes)) return false;
    uint64_t code = (static_cast<uint64_t>(bytes[0]) << 20) | (static_cast<uint64_t>(bytes[1]) << 12) |
                    (static_cast<uint64_t>(bytes[2]) << 4) | (bytes[3] >> 4);
    out.protocol = "LG";
    out.kind = "key";
    out.bits = 28;
    out.code = FormatHex(code, 28);
    out.description = "LG 28位遥控按键";
    return true;
}

bool TryDecodePanasonic(const std::vector<uint16_t>& t, DecodedIrSignal& out)
{
    if (t.size() < 99 || t.size() > 108) return false;
    if (!MatchDuration(t[0], 3500, 0.25) || !MatchDuration(t[1], 1750, 0.25)) return false;

    std::vector<uint8_t> bytes;
    if (!DecodePulseDistanceBits(t, 2, 48, 435, 435, 1300, true, bytes)) return false;
    out.protocol = "PANASONIC";
    out.kind = "key";
    out.bits = 48;
    out.code = FormatHex(BytesToU64Msb(bytes), 48);
    out.description = "松下/夏普/天龙 Kaseikyo 48位按键";
    return true;
}

bool TryDecodeKonka(const std::vector<uint16_t>& t, DecodedIrSignal& out)
{
    if (t.size() < 35 || t.size() > 44) return false;
    if (!MatchDuration(t[0], 3000, 0.25) || !MatchDuration(t[1], 3000, 0.25)) return false;

    std::vector<uint8_t> bytes;
    if (!DecodePulseDistanceBits(t, 2, 16, 500, 1500, 2500, true, bytes)) return false;
    out.protocol = "KONKA";
    out.kind = "raw";
    out.bits = 16;
    out.code = FormatHex(BytesToU64Msb(bytes), 16);
    out.description = "康佳 KONKA 16位电视遥控按键（建议存为 Raw 精准重放）";
    return true;
}

bool TryDecodeJvc(const std::vector<uint16_t>& t, DecodedIrSignal& out)
{
    if (t.size() < 35 || t.size() > 42) return false;
    if (!MatchDuration(t[0], 8400, 0.25) || !MatchDuration(t[1], 4200, 0.25)) return false;

    std::vector<uint8_t> bytes;
    if (!DecodePulseDistanceBits(t, 2, 16, 525, 525, 1575, true, bytes)) return false;
    out.protocol = "JVC";
    out.kind = "raw";
    out.bits = 16;
    out.code = FormatHex(BytesToU64Msb(bytes), 16);
    out.description = "JVC 16位遥控按键";
    return true;
}

bool TryDecodeRca(const std::vector<uint16_t>& t, DecodedIrSignal& out)
{
    if (t.size() < 51 || t.size() > 56) return false;
    if (!MatchDuration(t[0], 4000, 0.25) || !MatchDuration(t[1], 4000, 0.25)) return false;

    std::vector<uint8_t> bytes;
    if (!DecodePulseDistanceBits(t, 2, 24, 500, 1000, 2000, true, bytes)) return false;
    out.protocol = "RCA";
    out.kind = "raw";
    out.bits = 24;
    out.code = FormatHex(BytesToU64Msb(bytes), 24);
    out.description = "RCA / 汤姆逊 24位电视遥控按键";
    return true;
}

bool TryDecodeSharp15(const std::vector<uint16_t>& t, DecodedIrSignal& out)
{
    // Sharp / Denon 15-bit: no header, 320 mark, 680=0, 1680=1
    if (t.size() < 31 || t.size() > 66) return false;
    if (!MatchDuration(t[0], 320, 0.45)) return false;

    uint64_t code = 0;
    for (int i = 0; i < 15; ++i)
    {
        const size_t idx = static_cast<size_t>(i) * 2;
        if (!MatchDuration(t[idx], 320, 0.48)) return false;
        code <<= 1;
        if (MatchDuration(t[idx + 1], 1680, 0.30)) code |= 1ULL;
        else if (!MatchDuration(t[idx + 1], 680, 0.42)) return false;
    }
    out.protocol = "SHARP";
    out.kind = "raw";
    out.bits = 15;
    out.code = FormatHex(code, 15);
    out.description = "夏普 SHARP / 天龙 DENON 15位遥控按键";
    return true;
}

bool TryDecodeRc5(const std::vector<uint16_t>& t, DecodedIrSignal& out)
{
    // RC5 Manchester (889us half-bit, 1778us full-bit), 13..28 pulses, no long header
    if (t.size() < 13 || t.size() > 30) return false;
    for (size_t i = 0; i < t.size(); ++i)
    {
        if (i + 1 == t.size() && t[i] > 5000) break;
        if (!MatchDuration(t[i], 889, 0.35) && !MatchDuration(t[i], 1778, 0.32)) return false;
    }

    // Reconstruct half-bits (start with implied space + first mark = bit 1)
    std::vector<int> halves;
    halves.push_back(0);
    for (size_t i = 0; i < t.size(); ++i)
    {
        const int level = (i % 2 == 0) ? 1 : 0;
        const int units = MatchDuration(t[i], 1778, 0.32) ? 2 : 1;
        for (int u = 0; u < units; ++u) halves.push_back(level);
    }
    if (halves.size() < 24 || halves.size() > 32) return false;

    uint64_t code = 0;
    int bits = 0;
    for (size_t i = 0; i + 1 < halves.size() && bits < 14; i += 2)
    {
        if (halves[i] == halves[i + 1]) return false;
        code = (code << 1) | (halves[i] == 0 ? 1ULL : 0ULL);
        ++bits;
    }
    if (bits < 12) return false;
    out.protocol = "RC5";
    out.kind = "key";
    out.bits = bits;
    out.code = FormatHex(code, bits);
    out.freq_khz = 36;
    out.description = "飞利浦 RC5 曼彻斯特编码 " + std::to_string(bits) + "位按键（36kHz）";
    return true;
}

bool TryDecodeRc6(const std::vector<uint16_t>& t, DecodedIrSignal& out)
{
    // RC6 header: 2666 mark, 889 space
    if (t.size() < 24 || t.size() > 78) return false;
    if (!MatchDuration(t[0], 2666, 0.25) || !MatchDuration(t[1], 889, 0.35)) return false;

    out.protocol = "RC6";
    out.kind = "raw";
    out.bits = (t.size() > 50) ? 36 : 20;
    out.freq_khz = 36;
    out.description = "飞利浦 RC6 / MCE 曼彻斯特编码按键（36kHz，建议 Raw 重放）";
    return true;
}

bool TryDecodeSanyo42(const std::vector<uint16_t>& t, DecodedIrSignal& out)
{
    if (t.size() < 87 || t.size() > 94) return false;
    if (!MatchDuration(t[0], 9000, 0.22) || !MatchDuration(t[1], 4500, 0.22)) return false;

    std::vector<uint8_t> bytes;
    if (!DecodePulseDistanceBits(t, 2, 42, 560, 560, 1690, false, bytes)) return false;
    out.protocol = "SANYO_LC7461";
    out.kind = "raw";
    out.bits = 42;
    out.code = FormatBytesHex(bytes);
    out.description = "三洋 SANYO 42位遥控按键";
    return true;
}

// Generic pulse-distance structure analyzer for unrecognized remotes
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
    desc << "未匹配内置协议（" << t.size() << "段脉冲";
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
    if (!ac_state.is_null()) j["acState"] = ac_state;
    return j;
}

DecodedIrSignal IrDecoder::Decode(const std::vector<uint16_t>& timings, int freq_khz)
{
    DecodedIrSignal out;
    out.freq_khz = freq_khz > 0 ? freq_khz : 38;
    out.timings = timings;

    if (TryDecodeNecRepeat(timings, out)) return out;

    if (timings.size() < 10)
    {
        out.description = "脉冲过短（" + std::to_string(timings.size()) + " 段），可能是干扰或按键过快";
        return out;
    }

    // 1. Air Conditioners (longer frames checked first)
    if (TryDecodeKelvinator128(timings, out)) return out;
    if (TryDecodeGree64(timings, out)) return out;
    if (TryDecodeAcSignatures(timings, out)) return out;

    // 2. TV / Fan / Set-top Box / Audio Protocols
    if (TryDecodeNec(timings, out)) return out;
    if (TryDecodeSamsung(timings, out)) return out;
    if (TryDecodePanasonic(timings, out)) return out;
    if (TryDecodeSanyo42(timings, out)) return out;
    if (TryDecodeLg(timings, out)) return out;
    if (TryDecodeKonka(timings, out)) return out;
    if (TryDecodeJvc(timings, out)) return out;
    if (TryDecodeRca(timings, out)) return out;
    if (TryDecodeSony(timings, out)) return out;
    if (TryDecodeRc6(timings, out)) return out;
    if (TryDecodeRc5(timings, out)) return out;
    if (TryDecodeSharp15(timings, out)) return out;

    // 3. Generic pulse-distance bitstream analyzer fallback
    AnalyzeUnknownSignal(timings, out);
    return out;
}
} // namespace spacestation::ir
