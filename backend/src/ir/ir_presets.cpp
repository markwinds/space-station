#include "ir/ir_presets.hpp"

#include <algorithm>
#include <cctype>
#include <sstream>

namespace spacestation::ir
{
namespace
{
std::string ToUpper(std::string s)
{
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return s;
}

std::string NormalizeHex(std::string s)
{
    s = ToUpper(std::move(s));
    if (s.rfind("0X", 0) == 0) s = s.substr(2);
    // Strip leading zeros only if longer than 4 chars? Keep exact normalized hex without 0x,
    // trim leading whitespace/spaces.
    std::string out;
    out.reserve(s.size());
    for (char c : s)
    {
        if (std::isxdigit(static_cast<unsigned char>(c))) out.push_back(c);
    }
    return out;
}

bool HexEquals(const std::string& a, const std::string& b)
{
    const auto na = NormalizeHex(a);
    const auto nb = NormalizeHex(b);
    if (na.empty() || nb.empty()) return false;
    if (na == nb) return true;
    // Also compare stripping leading zeros
    auto strip = [](const std::string& x) {
        size_t i = 0;
        while (i + 1 < x.size() && x[i] == '0') ++i;
        return x.substr(i);
    };
    return strip(na) == strip(nb);
}

bool StartsWithHexPrefix(const std::string& code, const std::string& prefix)
{
    if (prefix.empty()) return false;
    const auto nc = NormalizeHex(code);
    const auto np = NormalizeHex(prefix);
    if (nc.size() < np.size()) return false;
    return nc.rfind(np, 0) == 0;
}

PresetButton MakeBtn(
    const char* id,
    const char* label,
    const char* icon,
    const char* protocol,
    const char* code,
    int bits,
    int span = 1,
    const char* color = "default")
{
    return PresetButton{id, label, icon, protocol, code, bits, span, color};
}

std::vector<IrPreset> BuildPresets()
{
    std::vector<IrPreset> list;

    // ==================== 1. AC Presets (1-key 100% deterministic match) ====================
    auto addAc = [&](const char* id, const char* name, const char* brand, const char* proto, const char* model,
                     std::vector<std::string> match_protos) {
        IrPreset p;
        p.id = id;
        p.name = name;
        p.brand = brand;
        p.category = "ac";
        p.kind = "ac";
        p.protocol = proto;
        p.model = model;
        p.match_protocols = std::move(match_protos);
        list.push_back(std::move(p));
    };

    addAc("preset_ac_gree_yap0f", "格力空调 (YAP0F20 128位)", "格力 Gree", "gree", "yap0f", {"KELVINATOR", "GREE"});
    addAc("preset_ac_gree_std", "格力空调 (通用 64位)", "格力 Gree", "gree", "yaw1f", {"GREE"});
    addAc("preset_ac_midea", "美的空调", "美的 Midea", "midea", "", {"MIDEA", "MIDEA24"});
    addAc("preset_ac_coolix", "美的 / 华凌系空调 (Coolix)", "美的 / 华凌", "coolix", "", {"COOLIX", "COOLIX48"});
    addAc("preset_ac_daikin", "大金空调", "大金 Daikin", "daikin", "",
          {"DAIKIN", "DAIKIN2", "DAIKIN216", "DAIKIN160", "DAIKIN176", "DAIKIN128", "DAIKIN152", "DAIKIN64", "DAIKIN200", "DAIKIN312"});
    addAc("preset_ac_haier", "海尔空调", "海尔 Haier", "haier", "", {"HAIER_AC", "HAIER_AC_YRW02", "HAIER_AC176", "HAIER_AC160"});
    addAc("preset_ac_panasonic", "松下空调", "松下 Panasonic", "panasonic", "", {"PANASONIC_AC", "PANASONIC_AC32"});
    addAc("preset_ac_tcl", "TCL 空调", "TCL", "tcl", "", {"TCL112AC", "TCL96AC"});
    addAc("preset_ac_mitsubishi", "三菱电机空调", "三菱电机", "mitsubishi_ac", "", {"MITSUBISHI_AC", "MITSUBISHI136", "MITSUBISHI112"});
    addAc("preset_ac_mitsubishi_heavy", "三菱重工空调", "三菱重工", "mitsubishi_heavy_152", "", {"MITSUBISHI_HEAVY_152", "MITSUBISHI_HEAVY_88"});
    addAc("preset_ac_hitachi", "日立空调", "日立 Hitachi", "hitachi_ac", "",
          {"HITACHI_AC", "HITACHI_AC1", "HITACHI_AC2", "HITACHI_AC3", "HITACHI_AC264", "HITACHI_AC296", "HITACHI_AC344", "HITACHI_AC424"});
    addAc("preset_ac_toshiba", "东芝空调", "东芝 Toshiba", "toshiba_ac", "", {"TOSHIBA_AC"});
    addAc("preset_ac_fujitsu", "富士通空调", "富士通 Fujitsu", "fujitsu_ac", "", {"FUJITSU_AC"});
    addAc("preset_ac_kelon", "科龙 / 海信空调", "科龙 / 海信", "kelon", "", {"KELON", "KELON168"});
    addAc("preset_ac_sharp", "夏普空调", "夏普 Sharp", "sharp_ac", "", {"SHARP_AC"});
    addAc("preset_ac_samsung", "三星空调", "三星 Samsung", "samsung_ac", "", {"SAMSUNG_AC"});
    addAc("preset_ac_lg", "LG 空调", "LG", "lg", "", {"LG", "LG2"});
    addAc("preset_ac_carrier", "开利空调", "开利 Carrier", "carrier_ac64", "", {"CARRIER_AC", "CARRIER_AC40", "CARRIER_AC64", "CARRIER_AC84", "CARRIER_AC128"});
    addAc("preset_ac_whirlpool", "惠而浦空调", "惠而浦 Whirlpool", "whirlpool_ac", "", {"WHIRLPOOL_AC"});
    addAc("preset_ac_electra", "伊莱克斯 / Electra 空调", "Electra", "electra_ac", "", {"ELECTRA_AC"});

    // ==================== 2. TV Presets ====================

    // 2.1 Konka TV (16-bit 0x02 KK-Y series)
    {
        IrPreset p;
        p.id = "preset_tv_konka_02";
        p.name = "康佳电视 (KK-Y 系列)";
        p.brand = "康佳 Konka";
        p.category = "tv";
        p.kind = "custom";
        p.protocol = "konka";
        p.match_protocols = {"KONKA"};
        p.address_prefix = "02";
        p.buttons = {
            MakeBtn("power", "电源", "⏻", "konka", "0x020B", 16, 2, "danger"),
            MakeBtn("mute", "静音", "🔇", "konka", "0x020A", 16, 1, "warning"),
            MakeBtn("source", "信号源", "📺", "konka", "0x0212", 16, 1, "default"),
            MakeBtn("home", "主页", "🏠", "konka", "0x0262", 16, 1, "primary"),
            MakeBtn("menu", "菜单", "☰", "konka", "0x0215", 16, 1, "default"),
            MakeBtn("vol_up", "音量+", "🔊", "konka", "0x0213", 16, 1, "default"),
            MakeBtn("up", "上", "⬆️", "konka", "0x022B", 16, 1, "primary"),
            MakeBtn("ch_up", "频道+", "⏭", "konka", "0x0211", 16, 1, "default"),
            MakeBtn("left", "左", "⬅️", "konka", "0x022D", 16, 1, "primary"),
            MakeBtn("ok", "确定", "⏺", "konka", "0x022F", 16, 1, "success"),
            MakeBtn("right", "右", "➡️", "konka", "0x022E", 16, 1, "primary"),
            MakeBtn("vol_dn", "音量-", "🔉", "konka", "0x0214", 16, 1, "default"),
            MakeBtn("down", "下", "⬇️", "konka", "0x022C", 16, 1, "primary"),
            MakeBtn("ch_dn", "频道-", "⏮", "konka", "0x0210", 16, 1, "default"),
            MakeBtn("back", "返回", "🔙", "konka", "0x0230", 16, 2, "default"),
            MakeBtn("info", "信息", "ℹ️", "konka", "0x020E", 16, 1, "default"),
        };
        list.push_back(std::move(p));
    }

    // 2.2 Konka TV (NEC 0x00FF / 0x02FD variant)
    {
        IrPreset p;
        p.id = "preset_tv_konka_nec";
        p.name = "康佳智能电视 (NEC 编码)";
        p.brand = "康佳 Konka";
        p.category = "tv";
        p.kind = "custom";
        p.protocol = "nec";
        p.match_protocols = {"NEC"};
        p.address_prefix = "02FD";
        p.buttons = {
            MakeBtn("power", "电源", "⏻", "nec", "0x02FD48B7", 32, 2, "danger"),
            MakeBtn("mute", "静音", "🔇", "nec", "0x02FD08F7", 32, 1, "warning"),
            MakeBtn("source", "信号源", "📺", "nec", "0x02FDF00F", 32, 1, "default"),
            MakeBtn("home", "主页", "🏠", "nec", "0x02FD38C7", 32, 1, "primary"),
            MakeBtn("menu", "菜单", "☰", "nec", "0x02FD58A7", 32, 1, "default"),
            MakeBtn("vol_up", "音量+", "🔊", "nec", "0x02FD28D7", 32, 1, "default"),
            MakeBtn("up", "上", "⬆️", "nec", "0x02FD6897", 32, 1, "primary"),
            MakeBtn("ch_up", "频道+", "⏭", "nec", "0x02FDD827", 32, 1, "default"),
            MakeBtn("left", "左", "⬅️", "nec", "0x02FD9867", 32, 1, "primary"),
            MakeBtn("ok", "确定", "⏺", "nec", "0x02FD18E7", 32, 1, "success"),
            MakeBtn("right", "右", "➡️", "nec", "0x02FDB847", 32, 1, "primary"),
            MakeBtn("vol_dn", "音量-", "🔉", "nec", "0x02FDA857", 32, 1, "default"),
            MakeBtn("down", "下", "⬇️", "nec", "0x02FDE817", 32, 1, "primary"),
            MakeBtn("ch_dn", "频道-", "⏮", "nec", "0x02FDF807", 32, 1, "default"),
            MakeBtn("back", "返回", "🔙", "nec", "0x02FD7887", 32, 3, "default"),
        };
        list.push_back(std::move(p));
    }

    // 2.3 Hisense TV (NEC 0x00BF)
    {
        IrPreset p;
        p.id = "preset_tv_hisense";
        p.name = "海信电视 (Hisense NEC)";
        p.brand = "海信 Hisense";
        p.category = "tv";
        p.kind = "custom";
        p.protocol = "nec";
        p.match_protocols = {"NEC"};
        p.address_prefix = "00BF";
        p.buttons = {
            MakeBtn("power", "电源", "⏻", "nec", "0x00BF40BF", 32, 2, "danger"),
            MakeBtn("mute", "静音", "🔇", "nec", "0x00BF10EF", 32, 1, "warning"),
            MakeBtn("source", "信号源", "📺", "nec", "0x00BF58A7", 32, 1, "default"),
            MakeBtn("home", "主页", "🏠", "nec", "0x00BF22DD", 32, 1, "primary"),
            MakeBtn("menu", "菜单", "☰", "nec", "0x00BF12ED", 32, 1, "default"),
            MakeBtn("vol_up", "音量+", "🔊", "nec", "0x00BF48B7", 32, 1, "default"),
            MakeBtn("up", "上", "⬆️", "nec", "0x00BF52AD", 32, 1, "primary"),
            MakeBtn("ch_up", "频道+", "⏭", "nec", "0x00BF8877", 32, 1, "default"),
            MakeBtn("left", "左", "⬅️", "nec", "0x00BF926D", 32, 1, "primary"),
            MakeBtn("ok", "确定", "⏺", "nec", "0x00BFD22D", 32, 1, "success"),
            MakeBtn("right", "右", "➡️", "nec", "0x00BF728D", 32, 1, "primary"),
            MakeBtn("vol_dn", "音量-", "🔉", "nec", "0x00BFC837", 32, 1, "default"),
            MakeBtn("down", "下", "⬇️", "nec", "0x00BF32CD", 32, 1, "primary"),
            MakeBtn("ch_dn", "频道-", "⏮", "nec", "0x00BF08F7", 32, 1, "default"),
            MakeBtn("back", "返回", "🔙", "nec", "0x00BFA25D", 32, 3, "default"),
        };
        list.push_back(std::move(p));
    }

    // 2.4 Samsung TV (SAMSUNG 32-bit 0xE0E0)
    {
        IrPreset p;
        p.id = "preset_tv_samsung";
        p.name = "三星电视 (Samsung 标准)";
        p.brand = "三星 Samsung";
        p.category = "tv";
        p.kind = "custom";
        p.protocol = "samsung";
        p.match_protocols = {"SAMSUNG", "SAMSUNG36"};
        p.address_prefix = "E0E0";
        p.buttons = {
            MakeBtn("power", "电源", "⏻", "samsung", "0xE0E040BF", 32, 2, "danger"),
            MakeBtn("mute", "静音", "🔇", "samsung", "0xE0E0F00F", 32, 1, "warning"),
            MakeBtn("source", "信号源", "📺", "samsung", "0xE0E0807F", 32, 1, "default"),
            MakeBtn("home", "主页", "🏠", "samsung", "0xE0E09E61", 32, 1, "primary"),
            MakeBtn("menu", "菜单", "☰", "samsung", "0xE0E058A7", 32, 1, "default"),
            MakeBtn("vol_up", "音量+", "🔊", "samsung", "0xE0E0E01F", 32, 1, "default"),
            MakeBtn("up", "上", "⬆️", "samsung", "0xE0E006F9", 32, 1, "primary"),
            MakeBtn("ch_up", "频道+", "⏭", "samsung", "0xE0E048B7", 32, 1, "default"),
            MakeBtn("left", "左", "⬅️", "samsung", "0xE0E0A659", 32, 1, "primary"),
            MakeBtn("ok", "确定", "⏺", "samsung", "0xE0E016E9", 32, 1, "success"),
            MakeBtn("right", "右", "➡️", "samsung", "0xE0E046B9", 32, 1, "primary"),
            MakeBtn("vol_dn", "音量-", "🔉", "samsung", "0xE0E0D02F", 32, 1, "default"),
            MakeBtn("down", "下", "⬇️", "samsung", "0xE0E08679", 32, 1, "primary"),
            MakeBtn("ch_dn", "频道-", "⏮", "samsung", "0xE0E008F7", 32, 1, "default"),
            MakeBtn("back", "返回", "🔙", "samsung", "0xE0E01AE5", 32, 2, "default"),
            MakeBtn("exit", "退出", "❌", "samsung", "0xE0E0B44B", 32, 1, "default"),
        };
        list.push_back(std::move(p));
    }

    // 2.5 LG TV (NEC 0x20DF)
    {
        IrPreset p;
        p.id = "preset_tv_lg";
        p.name = "LG 电视 (标准 NEC)";
        p.brand = "LG";
        p.category = "tv";
        p.kind = "custom";
        p.protocol = "nec";
        p.match_protocols = {"NEC", "LG"};
        p.address_prefix = "20DF";
        p.buttons = {
            MakeBtn("power", "电源", "⏻", "nec", "0x20DF10EF", 32, 2, "danger"),
            MakeBtn("mute", "静音", "🔇", "nec", "0x20DF906F", 32, 1, "warning"),
            MakeBtn("source", "信号源", "📺", "nec", "0x20DFD02F", 32, 1, "default"),
            MakeBtn("home", "主页", "🏠", "nec", "0x20DF3EC1", 32, 1, "primary"),
            MakeBtn("menu", "设置", "⚙️", "nec", "0x20DFC23D", 32, 1, "default"),
            MakeBtn("vol_up", "音量+", "🔊", "nec", "0x20DF40BF", 32, 1, "default"),
            MakeBtn("up", "上", "⬆️", "nec", "0x20DF02FD", 32, 1, "primary"),
            MakeBtn("ch_up", "频道+", "⏭", "nec", "0x20DF00FF", 32, 1, "default"),
            MakeBtn("left", "左", "⬅️", "nec", "0x20DFE01F", 32, 1, "primary"),
            MakeBtn("ok", "确定", "⏺", "nec", "0x20DF22DD", 32, 1, "success"),
            MakeBtn("right", "右", "➡️", "nec", "0x20DF609F", 32, 1, "primary"),
            MakeBtn("vol_dn", "音量-", "🔉", "nec", "0x20DFC03F", 32, 1, "default"),
            MakeBtn("down", "下", "⬇️", "nec", "0x20DF827D", 32, 1, "primary"),
            MakeBtn("ch_dn", "频道-", "⏮", "nec", "0x20DF807F", 32, 1, "default"),
            MakeBtn("back", "返回", "🔙", "nec", "0x20DF14EB", 32, 2, "default"),
            MakeBtn("exit", "退出", "❌", "nec", "0x20DFDA25", 32, 1, "default"),
        };
        list.push_back(std::move(p));
    }

    // 2.6 Sony TV (SONY 12-bit)
    {
        IrPreset p;
        p.id = "preset_tv_sony";
        p.name = "索尼电视 (Sony SIRC)";
        p.brand = "索尼 Sony";
        p.category = "tv";
        p.kind = "custom";
        p.protocol = "sony";
        p.match_protocols = {"SONY"};
        p.address_prefix = "";
        p.buttons = {
            MakeBtn("power", "电源", "⏻", "sony", "0xA90", 12, 2, "danger"),
            MakeBtn("mute", "静音", "🔇", "sony", "0x290", 12, 1, "warning"),
            MakeBtn("source", "信号源", "📺", "sony", "0xA50", 12, 1, "default"),
            MakeBtn("home", "主页", "🏠", "sony", "0x070", 12, 1, "primary"),
            MakeBtn("menu", "菜单", "☰", "sony", "0x070", 12, 1, "default"),
            MakeBtn("vol_up", "音量+", "🔊", "sony", "0x490", 12, 1, "default"),
            MakeBtn("up", "上", "⬆️", "sony", "0x2F0", 12, 1, "primary"),
            MakeBtn("ch_up", "频道+", "⏭", "sony", "0x090", 12, 1, "default"),
            MakeBtn("left", "左", "⬅️", "sony", "0x2D0", 12, 1, "primary"),
            MakeBtn("ok", "确定", "⏺", "sony", "0xA70", 12, 1, "success"),
            MakeBtn("right", "右", "➡️", "sony", "0xCD0", 12, 1, "primary"),
            MakeBtn("vol_dn", "音量-", "🔉", "sony", "0xC90", 12, 1, "default"),
            MakeBtn("down", "下", "⬇️", "sony", "0xAF0", 12, 1, "primary"),
            MakeBtn("ch_dn", "频道-", "⏮", "sony", "0x890", 12, 1, "default"),
            MakeBtn("back", "返回", "🔙", "sony", "0x62E9", 15, 3, "default"),
        };
        list.push_back(std::move(p));
    }

    // 2.7 Xiaomi TV / Box (NEC 0x00FF / Mi)
    {
        IrPreset p;
        p.id = "preset_tv_xiaomi";
        p.name = "小米电视 / 小米盒子 (红外)";
        p.brand = "小米 Xiaomi";
        p.category = "tv";
        p.kind = "custom";
        p.protocol = "nec";
        p.match_protocols = {"NEC"};
        p.address_prefix = "866B";
        p.buttons = {
            MakeBtn("power", "电源", "⏻", "nec", "0x866B18E7", 32, 2, "danger"),
            MakeBtn("mute", "静音", "🔇", "nec", "0x866B14EB", 32, 1, "warning"),
            MakeBtn("home", "主页", "🏠", "nec", "0x866B1AE5", 32, 1, "primary"),
            MakeBtn("menu", "菜单", "☰", "nec", "0x866B1BE4", 32, 1, "default"),
            MakeBtn("back", "返回", "🔙", "nec", "0x866B19E6", 32, 1, "default"),
            MakeBtn("vol_up", "音量+", "🔊", "nec", "0x866B1CE3", 32, 1, "default"),
            MakeBtn("up", "上", "⬆️", "nec", "0x866B10EF", 32, 1, "primary"),
            MakeBtn("vol_dn", "音量-", "🔉", "nec", "0x866B1DE2", 32, 1, "default"),
            MakeBtn("left", "左", "⬅️", "nec", "0x866B12ED", 32, 1, "primary"),
            MakeBtn("ok", "确定", "⏺", "nec", "0x866B15EA", 32, 1, "success"),
            MakeBtn("right", "右", "➡️", "nec", "0x866B13EC", 32, 1, "primary"),
            MakeBtn("down", "下", "⬇️", "nec", "0x866B11EE", 32, 3, "primary"),
        };
        list.push_back(std::move(p));
    }

    // 2.8 Skyworth TV (NEC 0x7070)
    {
        IrPreset p;
        p.id = "preset_tv_skyworth";
        p.name = "创维电视 (Skyworth NEC)";
        p.brand = "创维 Skyworth";
        p.category = "tv";
        p.kind = "custom";
        p.protocol = "nec";
        p.match_protocols = {"NEC"};
        p.address_prefix = "7070";
        p.buttons = {
            MakeBtn("power", "电源", "⏻", "nec", "0x707030CF", 32, 2, "danger"),
            MakeBtn("mute", "静音", "🔇", "nec", "0x7070F00F", 32, 1, "warning"),
            MakeBtn("source", "信号源", "📺", "nec", "0x7070807F", 32, 1, "default"),
            MakeBtn("home", "主页", "🏠", "nec", "0x7070B847", 32, 1, "primary"),
            MakeBtn("menu", "菜单", "☰", "nec", "0x7070A857", 32, 1, "default"),
            MakeBtn("vol_up", "音量+", "🔊", "nec", "0x707028D7", 32, 1, "default"),
            MakeBtn("up", "上", "⬆️", "nec", "0x707042BD", 32, 1, "primary"),
            MakeBtn("ch_up", "频道+", "⏭", "nec", "0x70708877", 32, 1, "default"),
            MakeBtn("left", "左", "⬅️", "nec", "0x707002FD", 32, 1, "primary"),
            MakeBtn("ok", "确定", "⏺", "nec", "0x707022DD", 32, 1, "success"),
            MakeBtn("right", "右", "➡️", "nec", "0x7070827D", 32, 1, "primary"),
            MakeBtn("vol_dn", "音量-", "🔉", "nec", "0x7070A857", 32, 1, "default"),
            MakeBtn("down", "下", "⬇️", "nec", "0x7070C23D", 32, 1, "primary"),
            MakeBtn("ch_dn", "频道-", "⏮", "nec", "0x707048B7", 32, 1, "default"),
            MakeBtn("back", "返回", "🔙", "nec", "0x7070906F", 32, 3, "default"),
        };
        list.push_back(std::move(p));
    }

    // 2.9 TCL TV (RCA / NEC)
    {
        IrPreset p;
        p.id = "preset_tv_tcl";
        p.name = "TCL 电视 (标准红外)";
        p.brand = "TCL";
        p.category = "tv";
        p.kind = "custom";
        p.protocol = "nec";
        p.match_protocols = {"NEC"};
        p.address_prefix = "04FB";
        p.buttons = {
            MakeBtn("power", "电源", "⏻", "nec", "0x04FB4AB5", 32, 2, "danger"),
            MakeBtn("mute", "静音", "🔇", "nec", "0x04FB0AF5", 32, 1, "warning"),
            MakeBtn("source", "信号源", "📺", "nec", "0x04FBCA35", 32, 1, "default"),
            MakeBtn("home", "主页", "🏠", "nec", "0x04FBDA25", 32, 1, "primary"),
            MakeBtn("menu", "菜单", "☰", "nec", "0x04FB1AE5", 32, 1, "default"),
            MakeBtn("vol_up", "音量+", "🔊", "nec", "0x04FB50AF", 32, 1, "default"),
            MakeBtn("up", "上", "⬆️", "nec", "0x04FB609F", 32, 1, "primary"),
            MakeBtn("ch_up", "频道+", "⏭", "nec", "0x04FB906F", 32, 1, "default"),
            MakeBtn("left", "左", "⬅️", "nec", "0x04FB20DF", 32, 1, "primary"),
            MakeBtn("ok", "确定", "⏺", "nec", "0x04FBA05F", 32, 1, "success"),
            MakeBtn("right", "右", "➡️", "nec", "0x04FBC03F", 32, 1, "primary"),
            MakeBtn("vol_dn", "音量-", "🔉", "nec", "0x04FBD02F", 32, 1, "default"),
            MakeBtn("down", "下", "⬇️", "nec", "0x04FBE01F", 32, 1, "primary"),
            MakeBtn("ch_dn", "频道-", "⏮", "nec", "0x04FB10EF", 32, 1, "default"),
            MakeBtn("back", "返回", "🔙", "nec", "0x04FB708F", 32, 3, "default"),
        };
        list.push_back(std::move(p));
    }

    // 2.10 Panasonic TV (PANASONIC 48-bit)
    {
        IrPreset p;
        p.id = "preset_tv_panasonic";
        p.name = "松下电视 (Panasonic)";
        p.brand = "松下 Panasonic";
        p.category = "tv";
        p.kind = "custom";
        p.protocol = "panasonic";
        p.match_protocols = {"PANASONIC"};
        p.address_prefix = "400401";
        p.buttons = {
            MakeBtn("power", "电源", "⏻", "panasonic", "0x40040100BCBD", 48, 2, "danger"),
            MakeBtn("mute", "静音", "🔇", "panasonic", "0x400401004C4D", 48, 1, "warning"),
            MakeBtn("source", "信号源", "📺", "panasonic", "0x40040100A0A1", 48, 1, "default"),
            MakeBtn("home", "主页", "🏠", "panasonic", "0x400401004A4B", 48, 1, "primary"),
            MakeBtn("menu", "菜单", "☰", "panasonic", "0x400401004A4B", 48, 1, "default"),
            MakeBtn("vol_up", "音量+", "🔊", "panasonic", "0x400401000405", 48, 1, "default"),
            MakeBtn("up", "上", "⬆️", "panasonic", "0x400401005253", 48, 1, "primary"),
            MakeBtn("ch_up", "频道+", "⏭", "panasonic", "0x400401002C2D", 48, 1, "default"),
            MakeBtn("left", "左", "⬅️", "panasonic", "0x400401007273", 48, 1, "primary"),
            MakeBtn("ok", "确定", "⏺", "panasonic", "0x400401009293", 48, 1, "success"),
            MakeBtn("right", "右", "➡️", "panasonic", "0x40040100F2F3", 48, 1, "primary"),
            MakeBtn("vol_dn", "音量-", "🔉", "panasonic", "0x400401008485", 48, 1, "default"),
            MakeBtn("down", "下", "⬇️", "panasonic", "0x40040100D2D3", 48, 1, "primary"),
            MakeBtn("ch_dn", "频道-", "⏮", "panasonic", "0x40040100ACAD", 48, 1, "default"),
            MakeBtn("back", "返回", "🔙", "panasonic", "0x400401002B2A", 48, 3, "default"),
        };
        list.push_back(std::move(p));
    }

    // 2.11 Philips TV (RC6)
    {
        IrPreset p;
        p.id = "preset_tv_philips";
        p.name = "飞利浦电视 (Philips RC6)";
        p.brand = "飞利浦 Philips";
        p.category = "tv";
        p.kind = "custom";
        p.protocol = "rc6";
        p.match_protocols = {"RC6", "RC5"};
        p.address_prefix = "";
        p.buttons = {
            MakeBtn("power", "电源", "⏻", "rc6", "0x0000C", 20, 2, "danger"),
            MakeBtn("mute", "静音", "🔇", "rc6", "0x0000D", 20, 1, "warning"),
            MakeBtn("source", "信号源", "📺", "rc6", "0x00038", 20, 1, "default"),
            MakeBtn("home", "主页", "🏠", "rc6", "0x00054", 20, 1, "primary"),
            MakeBtn("menu", "菜单", "☰", "rc6", "0x00040", 20, 1, "default"),
            MakeBtn("vol_up", "音量+", "🔊", "rc6", "0x00010", 20, 1, "default"),
            MakeBtn("up", "上", "⬆️", "rc6", "0x00058", 20, 1, "primary"),
            MakeBtn("ch_up", "频道+", "⏭", "rc6", "0x00020", 20, 1, "default"),
            MakeBtn("left", "左", "⬅️", "rc6", "0x0005A", 20, 1, "primary"),
            MakeBtn("ok", "确定", "⏺", "rc6", "0x0005C", 20, 1, "success"),
            MakeBtn("right", "右", "➡️", "rc6", "0x0005B", 20, 1, "primary"),
            MakeBtn("vol_dn", "音量-", "🔉", "rc6", "0x00011", 20, 1, "default"),
            MakeBtn("down", "下", "⬇️", "rc6", "0x00059", 20, 1, "primary"),
            MakeBtn("ch_dn", "频道-", "⏮", "rc6", "0x00021", 20, 1, "default"),
            MakeBtn("back", "返回", "🔙", "rc6", "0x0000A", 20, 3, "default"),
        };
        list.push_back(std::move(p));
    }

    // ==================== 3. Fan & STB Presets ====================

    // 3.1 Midea Fan (NEC 0x00FF)
    {
        IrPreset p;
        p.id = "preset_fan_midea";
        p.name = "美的电风扇 (常见 NEC)";
        p.brand = "美的 Midea";
        p.category = "fan";
        p.kind = "custom";
        p.protocol = "nec";
        p.match_protocols = {"NEC"};
        p.address_prefix = "00FF";
        p.buttons = {
            MakeBtn("power", "开关", "⏻", "nec", "0x00FF00FF", 32, 2, "danger"),
            MakeBtn("speed", "风速", "🌀", "nec", "0x00FF807F", 32, 1, "primary"),
            MakeBtn("swing", "摇头", "↔️", "nec", "0x00FF40BF", 32, 1, "default"),
            MakeBtn("mode", "风类", "✨", "nec", "0x00FFC03F", 32, 1, "default"),
            MakeBtn("timer", "定时", "⏱", "nec", "0x00FF20DF", 32, 1, "default"),
        };
        list.push_back(std::move(p));
    }

    // 3.2 Generic IPTV / Set-Top Box (NEC 0x4CB3)
    {
        IrPreset p;
        p.id = "preset_stb_iptv";
        p.name = "运营商 IPTV 机顶盒 (通用 NEC)";
        p.brand = "IPTV 机顶盒";
        p.category = "stb";
        p.kind = "custom";
        p.protocol = "nec";
        p.match_protocols = {"NEC"};
        p.address_prefix = "4CB3";
        p.buttons = {
            MakeBtn("power", "电源", "⏻", "nec", "0x4CB3DC23", 32, 2, "danger"),
            MakeBtn("mute", "静音", "🔇", "nec", "0x4CB39C63", 32, 1, "warning"),
            MakeBtn("home", "主页", "🏠", "nec", "0x4CB38877", 32, 2, "primary"),
            MakeBtn("back", "返回", "🔙", "nec", "0x4CB3CA35", 32, 1, "default"),
            MakeBtn("vol_up", "音量+", "🔊", "nec", "0x4CB3807F", 32, 1, "default"),
            MakeBtn("up", "上", "⬆️", "nec", "0x4CB3CA35", 32, 1, "primary"),
            MakeBtn("ch_up", "频道+", "⏭", "nec", "0x4CB3847B", 32, 1, "default"),
            MakeBtn("left", "左", "⬅️", "nec", "0x4CB39966", 32, 1, "primary"),
            MakeBtn("ok", "确定", "⏺", "nec", "0x4CB3CE31", 32, 1, "success"),
            MakeBtn("right", "右", "➡️", "nec", "0x4CB3C13E", 32, 1, "primary"),
            MakeBtn("vol_dn", "音量-", "🔉", "nec", "0x4CB3817E", 32, 1, "default"),
            MakeBtn("down", "下", "⬇️", "nec", "0x4CB3D22D", 32, 1, "primary"),
            MakeBtn("ch_dn", "频道-", "⏮", "nec", "0x4CB3857A", 32, 1, "default"),
        };
        list.push_back(std::move(p));
    }

    return list;
}
} // namespace

nlohmann::json IrPreset::ToButtonsJson() const
{
    nlohmann::json arr = nlohmann::json::array();
    for (const auto& b : buttons)
    {
        arr.push_back({
            {"id", b.id},
            {"label", b.label},
            {"icon", b.icon},
            {"type", "key"},
            {"protocol", b.protocol},
            {"code", b.code},
            {"bits", b.bits},
            {"span", b.span},
            {"color", b.color},
        });
    }
    return arr;
}

nlohmann::json IrPreset::ToSummaryJson() const
{
    // Pick up to 3 useful test buttons (mute, vol_up, power) for quick live verification
    nlohmann::json test_btns = nlohmann::json::array();
    auto tryAddTest = [&](const char* btn_id) {
        for (const auto& b : buttons)
        {
            if (b.id == btn_id)
            {
                test_btns.push_back({
                    {"id", b.id},
                    {"label", b.label},
                    {"icon", b.icon},
                    {"type", "key"},
                    {"protocol", b.protocol},
                    {"code", b.code},
                    {"bits", b.bits},
                });
                return;
            }
        }
    };
    tryAddTest("mute");
    tryAddTest("vol_up");
    tryAddTest("power");
    if (test_btns.empty())
    {
        for (size_t i = 0; i < std::min<size_t>(3, buttons.size()); ++i)
        {
            const auto& b = buttons[i];
            test_btns.push_back({
                {"id", b.id},
                {"label", b.label},
                {"icon", b.icon},
                {"type", "key"},
                {"protocol", b.protocol},
                {"code", b.code},
                {"bits", b.bits},
            });
        }
    }

    return {
        {"presetId", id},
        {"name", name},
        {"brand", brand},
        {"category", category},
        {"kind", kind},
        {"protocol", protocol},
        {"model", model},
        {"buttonCount", buttons.size()},
        {"testButtons", std::move(test_btns)},
    };
}

nlohmann::json PresetMatchResult::ToJson() const
{
    auto j = preset ? preset->ToSummaryJson() : nlohmann::json::object();
    j["score"] = score;
    j["exactHits"] = exact_hits;
    j["addressHits"] = address_hits;
    j["totalSignals"] = total_signals;
    j["matchedKeys"] = matched_keys;
    if (!detected_ac_state.is_null() && detected_ac_state.is_object())
    {
        j["detectedAcState"] = detected_ac_state;
    }
    return j;
}

const std::vector<IrPreset>& IrPresetLibrary::All()
{
    static const std::vector<IrPreset> kPresets = BuildPresets();
    return kPresets;
}

const IrPreset* IrPresetLibrary::FindById(const std::string& id)
{
    for (const auto& p : All())
    {
        if (p.id == id) return &p;
    }
    return nullptr;
}

std::vector<PresetMatchResult> IrPresetLibrary::Match(
    const std::vector<CapturedSignalInput>& signals, size_t max_results)
{
    if (signals.empty()) return {};

    std::vector<PresetMatchResult> results;
    for (const auto& preset : All())
    {
        int score = 0;
        int exact_hits = 0;
        int address_hits = 0;
        int conflicts = 0;
        std::vector<std::string> matched_keys;
        nlohmann::json detected_ac_state;

        for (const auto& sig : signals)
        {
            const std::string sp = ToUpper(sig.protocol);
            if (sp.empty() || sp == "UNKNOWN") continue;

            const bool proto_match = std::any_of(
                preset.match_protocols.begin(), preset.match_protocols.end(),
                [&](const std::string& mp) { return ToUpper(mp) == sp; });

            if (preset.kind == "ac")
            {
                if (proto_match)
                {
                    ++exact_hits;
                    // Give higher weight when matching the primary protocol (e.g. KELVINATOR for YAP0F20 128-bit)
                    const bool is_primary = (!preset.match_protocols.empty() && ToUpper(preset.match_protocols[0]) == sp);
                    score += is_primary ? 180 : 120;
                    if (sig.ac_state.is_object() && !sig.ac_state.empty())
                    {
                        detected_ac_state = sig.ac_state;
                    }
                    if (std::find(matched_keys.begin(), matched_keys.end(), sp) == matched_keys.end())
                    {
                        matched_keys.push_back(sp);
                    }
                }
                else
                {
                    ++conflicts;
                    score -= 20;
                }
            }
            else
            {
                if (!proto_match)
                {
                    ++conflicts;
                    score -= 30;
                    continue;
                }
                // Check exact button code hit first
                bool hit_btn = false;
                for (const auto& btn : preset.buttons)
                {
                    if (HexEquals(btn.code, sig.code))
                    {
                        hit_btn = true;
                        ++exact_hits;
                        score += 100;
                        matched_keys.push_back(btn.label + " (" + sig.code + ")");
                        break;
                    }
                }
                if (!hit_btn)
                {
                    if (!preset.address_prefix.empty())
                    {
                        if (StartsWithHexPrefix(sig.code, preset.address_prefix))
                        {
                            ++address_hits;
                            score += 35;
                        }
                        else
                        {
                            // Same protocol (e.g. NEC) but different address prefix -> penalize so multi-key narrows cleanly
                            ++conflicts;
                            score -= 40;
                        }
                    }
                    else
                    {
                        // Protocol-level match without strict address prefix (e.g. Sony 12-bit, Philips RC6)
                        ++address_hits;
                        score += 30;
                    }
                }
            }
        }

        // Fault-tolerant progressive narrowing: keep candidates with positive net score & at least one hit
        if (score > 0 && (exact_hits > 0 || address_hits > 0) && (exact_hits + address_hits) >= conflicts)
        {
            PresetMatchResult r;
            r.preset = &preset;
            r.score = score;
            r.exact_hits = exact_hits;
            r.address_hits = address_hits;
            r.total_signals = static_cast<int>(signals.size());
            r.matched_keys = std::move(matched_keys);
            r.detected_ac_state = std::move(detected_ac_state);
            results.push_back(std::move(r));
        }
    }

    std::sort(results.begin(), results.end(), [](const PresetMatchResult& a, const PresetMatchResult& b) {
        if (a.exact_hits != b.exact_hits) return a.exact_hits > b.exact_hits;
        if (a.score != b.score) return a.score > b.score;
        return a.preset->name < b.preset->name;
    });

    if (results.size() > max_results) results.resize(max_results);
    return results;
}

std::vector<PresetMatchResult> IrPresetLibrary::MatchByQuery(const std::string& query, size_t max_results)
{
    const auto q = ToUpper(query);
    if (q.empty()) return {};

    // Known real-world remote/AC model prefixes -> preset IDs + bonus score
    struct ModelHint
    {
        const char* keyword;
        const char* preset_id;
        int bonus;
        const char* note;
    };
    static const ModelHint kHints[] = {
        {"YAP0F", "preset_ac_gree_yap0f", 220, "格力 YAP0F 系列 (128位)"},
        {"YAP1F", "preset_ac_gree_yap0f", 220, "格力 YAP1F 系列 (128位)"},
        {"YAW1F", "preset_ac_gree_std", 220, "格力 YAW1F 系列 (64位)"},
        {"YBOFB", "preset_ac_gree_std", 220, "格力 YBOFB 系列 (64位)"},
        {"YB1F", "preset_ac_gree_std", 200, "格力 YB1F 系列 (64位)"},
        {"YT1F", "preset_ac_gree_std", 200, "格力 YT1F 系列 (64位)"},
        {"KFR-35GW", "preset_ac_gree_yap0f", 60, "常见挂机空调型号"},
        {"R51M", "preset_ac_coolix", 220, "美的 R51M (Coolix)"},
        {"R51D", "preset_ac_coolix", 220, "美的 R51D (Coolix)"},
        {"RG57", "preset_ac_midea", 220, "美的 RG57 系列"},
        {"RG10", "preset_ac_midea", 220, "美的 RG10 系列"},
        {"RN02", "preset_ac_midea", 200, "美的 RN02 系列"},
        {"华凌", "preset_ac_coolix", 180, "华凌空调 (美的系)"},
        {"华凌", "preset_ac_midea", 170, "华凌空调 (美的系)"},
        {"ARC433", "preset_ac_daikin", 220, "大金 ARC433 系列"},
        {"ARC480", "preset_ac_daikin", 220, "大金 ARC480 系列"},
        {"ARC470", "preset_ac_daikin", 220, "大金 ARC470 系列"},
        {"YR-M", "preset_ac_haier", 220, "海尔 YR-M 系列"},
        {"YR-H", "preset_ac_haier", 220, "海尔 YR-H 系列"},
        {"YR-W", "preset_ac_haier", 220, "海尔 YR-W 系列"},
        {"A75C", "preset_ac_panasonic", 220, "松下 A75C 系列"},
        {"CWA75C", "preset_ac_panasonic", 220, "松下 CWA75C 系列"},
        {"GYKQ", "preset_ac_tcl", 220, "TCL GYKQ 系列"},
        {"KM09", "preset_ac_mitsubishi", 220, "三菱电机 KM09 系列"},
        {"MP04", "preset_ac_mitsubishi", 220, "三菱电机 MP04 系列"},
        {"RKT502", "preset_ac_mitsubishi_heavy", 220, "三菱重工 RKT502 系列"},
        {"RAR-", "preset_ac_hitachi", 220, "日立 RAR 系列"},
        {"WH-", "preset_ac_toshiba", 200, "东芝 WH 系列"},
        {"AR-R", "preset_ac_fujitsu", 220, "富士通 AR-R 系列"},
        {"KK-Y", "preset_tv_konka_02", 240, "康佳 KK-Y 16位电视遥控器"},
        {"EN2B", "preset_tv_hisense", 220, "海信 EN2B 电视遥控器"},
        {"CN3A", "preset_tv_hisense", 220, "海信 CN3A 电视遥控器"},
        {"BN59", "preset_tv_samsung", 220, "三星 BN59 电视遥控器"},
        {"AKB", "preset_tv_lg", 220, "LG AKB 电视遥控器"},
        {"RM-ED", "preset_tv_sony", 220, "索尼 RM-ED 电视遥控器"},
        {"RMF-", "preset_tv_sony", 220, "索尼 RMF 电视遥控器"},
        {"RC802", "preset_tv_tcl", 220, "TCL RC802 电视遥控器"},
        {"YK-84", "preset_tv_skyworth", 220, "创维 YK-84 电视遥控器"},
    };

    std::vector<PresetMatchResult> results;
    for (const auto& preset : All())
    {
        int score = 0;
        std::vector<std::string> matched_keys;

        const auto name_u = ToUpper(preset.name);
        const auto brand_u = ToUpper(preset.brand);
        const auto proto_u = ToUpper(preset.protocol);
        const auto model_u = ToUpper(preset.model);

        for (const auto& h : kHints)
        {
            if (preset.id == h.preset_id && q.find(ToUpper(h.keyword)) != std::string::npos)
            {
                score += h.bonus;
                matched_keys.push_back(h.note);
            }
        }

        // Token matching against name / brand / protocol / model
        std::istringstream iss(q);
        std::string tok;
        while (iss >> tok)
        {
            if (tok.size() < 2) continue;
            if (brand_u.find(tok) != std::string::npos)
            {
                score += 100;
                if (matched_keys.empty()) matched_keys.push_back("品牌匹配: " + preset.brand);
            }
            else if (name_u.find(tok) != std::string::npos)
            {
                score += 90;
                if (matched_keys.empty()) matched_keys.push_back("名称匹配");
            }
            else if (proto_u == tok || (!model_u.empty() && model_u == tok))
            {
                score += 110;
                matched_keys.push_back("协议匹配: " + proto_u);
            }
        }

        // Also support substring check without spaces (e.g. "格力空调" or "康佳电视")
        if (score == 0)
        {
            auto containsEither = [&](const std::string& field) {
                return !field.empty() && (field.find(q) != std::string::npos || q.find(field) != std::string::npos);
            };
            if (containsEither(brand_u) || containsEither(name_u) || containsEither(proto_u))
            {
                score += 80;
                matched_keys.push_back("关键词匹配");
            }
        }

        // Category hints ("电视" / "TV" / "空调" / "风扇" / "机顶盒")
        if (score > 0)
        {
            const bool mentions_tv = (q.find("电视") != std::string::npos || q.find("TV") != std::string::npos);
            const bool mentions_ac = (q.find("空调") != std::string::npos || q.find("AC") != std::string::npos || q.find("KFR") != std::string::npos);
            const bool mentions_fan = (q.find("风扇") != std::string::npos || q.find("FAN") != std::string::npos);
            if (mentions_tv && preset.category == "tv") score += 40;
            if (mentions_ac && preset.category == "ac") score += 40;
            if (mentions_fan && preset.category == "fan") score += 40;
            if (mentions_tv && preset.category == "ac") score -= 30;
            if (mentions_ac && preset.category == "tv") score -= 30;

            if (score > 0)
            {
                PresetMatchResult r;
                r.preset = &preset;
                r.score = score;
                r.exact_hits = score >= 180 ? 1 : 0;
                r.address_hits = 1;
                r.total_signals = 1;
                r.matched_keys = std::move(matched_keys);
                results.push_back(std::move(r));
            }
        }
    }

    std::sort(results.begin(), results.end(), [](const PresetMatchResult& a, const PresetMatchResult& b) {
        if (a.score != b.score) return a.score > b.score;
        return a.preset->name < b.preset->name;
    });
    if (results.size() > max_results) results.resize(max_results);
    return results;
}
} // namespace spacestation::ir
