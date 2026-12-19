#include "network/network_scan_utils.hpp"

#include <algorithm>
#include <cctype>
#include <sstream>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#endif

namespace spacestation::network
{
namespace
{
std::string Trim(std::string_view sv)
{
    std::size_t start = 0;
    while (start < sv.size() && std::isspace(static_cast<unsigned char>(sv[start]))) ++start;
    std::size_t end = sv.size();
    while (end > start && std::isspace(static_cast<unsigned char>(sv[end - 1]))) --end;
    return std::string(sv.substr(start, end - start));
}

std::string ToLower(std::string s)
{
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

std::string ToUpper(std::string s)
{
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return s;
}

void ReplaceAll(std::string& text, std::string_view from, std::string_view to)
{
    if (from.empty()) return;
    std::size_t pos = 0;
    while ((pos = text.find(from, pos)) != std::string::npos)
    {
        text.replace(pos, from.size(), to);
        pos += to.size();
    }
}
} // namespace

std::uint32_t ParseIpv4(const std::string& text)
{
    in_addr parsed{};
    if (inet_pton(AF_INET, text.c_str(), &parsed) != 1)
    {
        throw std::runtime_error("无效的 IPv4 地址: " + text);
    }
    return ntohl(parsed.s_addr);
}

std::string FormatIpv4(std::uint32_t address)
{
    std::ostringstream oss;
    oss << ((address >> 24) & 0xffu) << '.' << ((address >> 16) & 0xffu) << '.' << ((address >> 8) & 0xffu) << '.'
        << (address & 0xffu);
    return oss.str();
}

std::string AddressScope(std::uint32_t address)
{
    if ((address & 0xff000000u) == 0x0a000000u || (address & 0xfff00000u) == 0xac100000u ||
        (address & 0xffff0000u) == 0xc0a80000u)
    {
        return "private";
    }
    if ((address & 0xff000000u) == 0x7f000000u) return "loopback";
    if ((address & 0xffff0000u) == 0xa9fe0000u) return "link-local";
    return "public";
}

std::vector<std::string> ExpandTargets(const std::string& input, std::size_t max_hosts)
{
    std::vector<std::string> tokens;
    std::string cur;
    for (char c : input)
    {
        if (c == ',' || c == ';' || std::isspace(static_cast<unsigned char>(c)))
        {
            if (!cur.empty())
            {
                tokens.push_back(cur);
                cur.clear();
            }
        }
        else
        {
            cur.push_back(c);
        }
    }
    if (!cur.empty()) tokens.push_back(cur);

    if (tokens.empty())
    {
        throw std::runtime_error("请输入扫描目标，例如 192.168.1.0/24、192.168.1.1-50 或单 IP。");
    }

    std::vector<std::string> result;
    std::unordered_set<std::uint32_t> seen;

    auto push_ip = [&](std::uint32_t ip) {
        if (seen.insert(ip).second)
        {
            if (result.size() >= max_hosts)
            {
                throw std::runtime_error("单次最多扫描 " + std::to_string(max_hosts) + " 个地址，请缩小范围。");
            }
            result.push_back(FormatIpv4(ip));
        }
    };

    for (const auto& token : tokens)
    {
        const auto slash = token.find('/');
        if (slash != std::string::npos)
        {
            const auto base = ParseIpv4(token.substr(0, slash));
            int prefix = -1;
            try
            {
                prefix = std::stoi(token.substr(slash + 1));
            }
            catch (...)
            {
                throw std::runtime_error("CIDR 前缀无效: " + token);
            }
            if (prefix < 0 || prefix > 32)
            {
                throw std::runtime_error("CIDR 前缀必须在 0 到 32 之间。");
            }
            const std::uint64_t count = std::uint64_t{1} << (32 - prefix);
            const std::uint64_t usable = prefix <= 30 ? count - 2 : count;
            if (usable == 0 || usable > max_hosts)
            {
                throw std::runtime_error("网段 " + token + " 包含超过 " + std::to_string(max_hosts) + " 个地址，请缩小范围。");
            }
            const std::uint32_t mask = prefix == 0 ? 0u : 0xffffffffu << (32 - prefix);
            const std::uint32_t first = (base & mask) + (prefix <= 30 ? 1u : 0u);
            for (std::uint64_t i = 0; i < usable; ++i)
            {
                push_ip(first + static_cast<std::uint32_t>(i));
            }
            continue;
        }

        const auto dash = token.find('-');
        if (dash != std::string::npos)
        {
            const auto left = token.substr(0, dash);
            const auto right = token.substr(dash + 1);
            const auto start_ip = ParseIpv4(left);
            std::uint32_t end_ip = 0;
            if (right.find('.') != std::string::npos)
            {
                end_ip = ParseIpv4(right);
            }
            else
            {
                int last_octet = -1;
                try
                {
                    last_octet = std::stoi(right);
                }
                catch (...)
                {
                    throw std::runtime_error("IP 区间结束值无效: " + token);
                }
                if (last_octet < 0 || last_octet > 255)
                {
                    throw std::runtime_error("IP 区间末段必须在 0 到 255 之间: " + token);
                }
                end_ip = (start_ip & 0xffffff00u) | static_cast<std::uint32_t>(last_octet);
            }
            if (end_ip < start_ip)
            {
                throw std::runtime_error("IP 区间起始地址大于结束地址: " + token);
            }
            const std::uint64_t span = static_cast<std::uint64_t>(end_ip) - static_cast<std::uint64_t>(start_ip) + 1;
            if (span > max_hosts)
            {
                throw std::runtime_error("IP 区间 " + token + " 超过单次最大限制 (" + std::to_string(max_hosts) + ")。");
            }
            for (std::uint64_t i = 0; i < span; ++i)
            {
                push_ip(start_ip + static_cast<std::uint32_t>(i));
            }
            continue;
        }

        // Single IP
        push_ip(ParseIpv4(token));
    }

    return result;
}

std::vector<int> ParsePortSpec(const std::string& spec, std::size_t max_ports)
{
    std::vector<int> out;
    std::unordered_set<int> seen;

    std::string cur;
    auto flush = [&]() {
        const auto token = Trim(cur);
        cur.clear();
        if (token.empty()) return;

        const auto dash = token.find('-');
        if (dash != std::string::npos)
        {
            int a = 0, b = 0;
            try
            {
                a = std::stoi(Trim(token.substr(0, dash)));
                b = std::stoi(Trim(token.substr(dash + 1)));
            }
            catch (...)
            {
                throw std::runtime_error("无效的端口范围: " + token);
            }
            if (a < 1 || b > 65535 || a > b)
            {
                throw std::runtime_error("端口范围必须在 1-65535 且起始 <= 结束: " + token);
            }
            for (int p = a; p <= b; ++p)
            {
                if (seen.insert(p).second)
                {
                    if (out.size() >= max_ports)
                    {
                        throw std::runtime_error("单次端口扫描最多支持 " + std::to_string(max_ports) + " 个端口。");
                    }
                    out.push_back(p);
                }
            }
        }
        else
        {
            int p = 0;
            try
            {
                p = std::stoi(token);
            }
            catch (...)
            {
                throw std::runtime_error("无效的端口号: " + token);
            }
            if (p < 1 || p > 65535)
            {
                throw std::runtime_error("端口号必须在 1-65535 之间: " + token);
            }
            if (seen.insert(p).second)
            {
                if (out.size() >= max_ports)
                {
                    throw std::runtime_error("单次端口扫描最多支持 " + std::to_string(max_ports) + " 个端口。");
                }
                out.push_back(p);
            }
        }
    };

    for (char c : spec)
    {
        if (c == ',' || c == ';' || std::isspace(static_cast<unsigned char>(c))) flush();
        else cur.push_back(c);
    }
    flush();
    return out;
}

std::string ServiceName(int port)
{
    static const std::unordered_map<int, std::string> names{
        {21, "FTP"},         {22, "SSH"},          {23, "Telnet"},     {25, "SMTP"},       {53, "DNS"},
        {67, "DHCP"},        {69, "TFTP"},         {80, "HTTP"},       {88, "Kerberos"},   {110, "POP3"},
        {111, "RPC"},        {123, "NTP"},         {135, "MSRPC"},     {139, "NetBIOS"},   {143, "IMAP"},
        {161, "SNMP"},       {389, "LDAP"},        {443, "HTTPS"},     {445, "SMB"},       {465, "SMTPS"},
        {514, "Syslog"},     {548, "AFP"},         {554, "RTSP"},      {587, "SMTP"},      {631, "IPP"},
        {636, "LDAPS"},      {873, "Rsync"},       {993, "IMAPS"},     {995, "POP3S"},     {1080, "SOCKS"},
        {1433, "MSSQL"},     {1521, "Oracle"},     {1883, "MQTT"},     {2049, "NFS"},      {2181, "ZooKeeper"},
        {2375, "Docker"},    {2376, "Docker-TLS"}, {2379, "etcd"},     {3000, "Web/Grafana"}, {3128, "Proxy"},
        {3306, "MySQL"},     {3389, "RDP"},        {4200, "Web"},      {5000, "Web/NAS"},  {5001, "HTTPS/NAS"},
        {5173, "Vite"},      {5432, "PostgreSQL"}, {5672, "RabbitMQ"}, {5900, "VNC"},      {6379, "Redis"},
        {6443, "K8s-API"},   {7890, "Proxy"},      {8000, "HTTP"},     {8006, "Proxmox"},  {8008, "HTTP"},
        {8080, "HTTP"},      {8081, "HTTP"},       {8096, "Jellyfin"}, {8123, "HomeAssistant"},
        {8443, "HTTPS"},     {8883, "MQTTS"},      {8888, "HTTP"},     {9000, "MinIO/Web"}, {9001, "Web"},
        {9090, "Prometheus"}, {9092, "Kafka"},     {9200, "Elasticsearch"}, {9443, "Portainer"},
        {11211, "Memcached"}, {15672, "RabbitMQ-UI"}, {27017, "MongoDB"}, {32400, "Plex"},
    };
    const auto found = names.find(port);
    return found == names.end() ? "TCP" : found->second;
}

bool IsHttpsPort(int port)
{
    return port == 443 || port == 5001 || port == 6443 || port == 8006 || port == 8443 || port == 9443;
}

bool IsHttpPort(int port)
{
    return port == 80 || port == 3000 || port == 4200 || port == 5000 || port == 5173 || port == 8000 ||
           port == 8008 || port == 8080 || port == 8081 || port == 8096 || port == 8123 || port == 8888 ||
           port == 9000 || port == 9001 || port == 9090 || port == 9200 || port == 15672 || port == 32400;
}

bool IsBannerFirstPort(int port)
{
    return port == 21 || port == 22 || port == 25 || port == 110 || port == 143 || port == 3306 || port == 5900;
}

std::string NormalizeMac(const std::string& raw)
{
    std::string trimmed = Trim(raw);
    if (trimmed.empty() || trimmed == "(incomplete)") return {};
    std::vector<std::string> octets;
    std::string cur;
    for (char c : trimmed)
    {
        if (c == ':' || c == '-' || c == '.')
        {
            if (!cur.empty())
            {
                octets.push_back(cur);
                cur.clear();
            }
        }
        else if (std::isxdigit(static_cast<unsigned char>(c)))
        {
            cur.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
        }
        else
        {
            return {};
        }
    }
    if (!cur.empty()) octets.push_back(cur);
    if (octets.size() != 6) return {};

    bool all_zero = true;
    bool all_ff = true;
    std::string out;
    out.reserve(17);
    for (std::size_t i = 0; i < 6; ++i)
    {
        if (octets[i].size() == 1) octets[i] = "0" + octets[i];
        if (octets[i].size() != 2) return {};
        if (octets[i] != "00") all_zero = false;
        if (octets[i] != "FF") all_ff = false;
        if (i > 0) out.push_back(':');
        out.append(octets[i]);
    }
    if (all_zero || all_ff) return {};
    return out;
}

std::string LookupOuiVendor(const std::string& mac)
{
    const auto norm = NormalizeMac(mac);
    if (norm.size() < 8) return {};
    const std::string prefix = norm.substr(0, 8); // "AA:BB:CC"

    static const std::unordered_map<std::string, std::string> oui{
        // Virtualization / Containers
        {"00:05:69", "VMware"}, {"00:0C:29", "VMware"}, {"00:1C:14", "VMware"}, {"00:50:56", "VMware"},
        {"08:00:27", "VirtualBox"}, {"0A:00:27", "VirtualBox"},
        {"52:54:00", "QEMU / KVM"}, {"00:1C:42", "Parallels"}, {"00:15:5D", "Microsoft Hyper-V"},
        {"02:42:AC", "Docker"}, {"BC:24:11", "Proxmox"},
        // Raspberry Pi & SBC / IoT
        {"B8:27:EB", "Raspberry Pi"}, {"DC:A6:32", "Raspberry Pi"}, {"E4:5F:01", "Raspberry Pi"},
        {"D8:3A:DD", "Raspberry Pi"}, {"28:CD:C1", "Raspberry Pi"}, {"2C:CF:67", "Raspberry Pi"},
        {"24:0A:C4", "Espressif"}, {"30:AE:A4", "Espressif"}, {"3C:71:BF", "Espressif"},
        {"7C:9E:BD", "Espressif"}, {"A4:CF:12", "Espressif"}, {"C8:C9:A3", "Espressif"},
        {"EC:62:60", "Espressif"}, {"40:22:D8", "Espressif"}, {"84:CC:A8", "Espressif"},
        {"60:01:94", "Espressif"}, {"AC:67:B2", "Espressif"},
        // NAS & Storage
        {"00:11:32", "Synology"}, {"90:09:D0", "Synology"},
        {"00:08:9B", "QNAP"}, {"24:5E:BE", "QNAP"},
        // Apple
        {"00:1C:B3", "Apple"}, {"00:25:00", "Apple"}, {"14:7D:DA", "Apple"}, {"28:CF:E9", "Apple"},
        {"3C:07:54", "Apple"}, {"3C:22:FB", "Apple"}, {"40:6C:8F", "Apple"}, {"5C:F9:38", "Apple"},
        {"60:03:08", "Apple"}, {"6C:40:08", "Apple"}, {"70:56:81", "Apple"}, {"78:31:C1", "Apple"},
        {"80:E6:50", "Apple"}, {"88:66:5A", "Apple"}, {"8C:85:90", "Apple"}, {"98:01:A7", "Apple"},
        {"A4:83:E7", "Apple"}, {"AC:BC:32", "Apple"}, {"B8:E8:56", "Apple"}, {"BC:D0:74", "Apple"},
        {"C8:69:CD", "Apple"}, {"D0:81:7A", "Apple"}, {"DC:A9:04", "Apple"}, {"E0:AC:CB", "Apple"},
        {"F0:18:98", "Apple"}, {"F4:5C:89", "Apple"}, {"F8:FF:C2", "Apple"},
        // Networking: Ubiquiti, TP-Link, ASUS, MikroTik, Netgear, Cisco, Huawei, Xiaomi, H3C
        {"00:15:6D", "Ubiquiti"}, {"04:18:D6", "Ubiquiti"}, {"18:E8:29", "Ubiquiti"}, {"24:5A:4C", "Ubiquiti"},
        {"44:D9:E7", "Ubiquiti"}, {"68:D7:9A", "Ubiquiti"}, {"74:83:C2", "Ubiquiti"}, {"78:8A:20", "Ubiquiti"},
        {"80:2A:A8", "Ubiquiti"}, {"B4:FB:E4", "Ubiquiti"}, {"DC:9F:DB", "Ubiquiti"}, {"F0:9F:C2", "Ubiquiti"},
        {"14:CC:20", "TP-Link"}, {"50:C7:BF", "TP-Link"}, {"60:E3:27", "TP-Link"}, {"70:4F:57", "TP-Link"},
        {"98:DA:C4", "TP-Link"}, {"A4:2B:B0", "TP-Link"}, {"B0:BE:76", "TP-Link"}, {"C0:25:E9", "TP-Link"},
        {"D8:07:B6", "TP-Link"}, {"EC:08:6B", "TP-Link"}, {"F4:F2:6D", "TP-Link"},
        {"04:D4:C4", "ASUS"}, {"08:60:6E", "ASUS"}, {"1C:87:2C", "ASUS"}, {"2C:56:DC", "ASUS"},
        {"38:D5:47", "ASUS"}, {"50:46:5D", "ASUS"}, {"60:45:CB", "ASUS"}, {"B0:6E:BF", "ASUS"},
        {"00:0C:42", "MikroTik"}, {"4C:5E:0C", "MikroTik"}, {"64:D1:54", "MikroTik"}, {"74:4D:28", "MikroTik"},
        {"B8:69:F4", "MikroTik"}, {"CC:2D:E0", "MikroTik"}, {"DC:2C:6E", "MikroTik"}, {"D4:01:C3", "MikroTik"},
        {"00:1E:2A", "Netgear"}, {"28:C6:8E", "Netgear"}, {"A0:04:60", "Netgear"}, {"C4:04:15", "Netgear"},
        {"00:1B:D5", "Cisco"}, {"00:26:0B", "Cisco"}, {"58:AC:78", "Cisco"},
        {"00:18:82", "Huawei"}, {"00:E0:FC", "Huawei"}, {"28:6E:D4", "Huawei"}, {"48:46:FB", "Huawei"},
        {"70:8C:B6", "Huawei"}, {"88:28:B3", "Huawei"}, {"C8:D1:5E", "Huawei"}, {"E0:24:7F", "Huawei"},
        {"04:CF:8C", "Xiaomi"}, {"14:F6:5A", "Xiaomi"}, {"28:6C:07", "Xiaomi"}, {"34:CE:00", "Xiaomi"},
        {"50:64:2B", "Xiaomi"}, {"64:09:80", "Xiaomi"}, {"78:11:DC", "Xiaomi"}, {"7C:1D:D9", "Xiaomi"},
        {"8C:BE:BE", "Xiaomi"}, {"9C:99:A0", "Xiaomi"}, {"C4:0B:CB", "Xiaomi"}, {"F8:A4:5F", "Xiaomi"},
        // Cameras / Smart Home
        {"28:57:BE", "Hikvision"}, {"44:19:B6", "Hikvision"}, {"54:C4:15", "Hikvision"}, {"C0:56:E3", "Hikvision"},
        {"3C:EF:8C", "Dahua"}, {"90:02:A9", "Dahua"}, {"A0:BD:1D", "Dahua"},
        {"54:EF:44", "Aqara"}, {"70:B8:F6", "Tuya"},
        // PC / NIC / Server Vendors
        {"00:1B:21", "Intel"}, {"00:1E:67", "Intel"}, {"3C:97:0E", "Intel"}, {"48:51:B7", "Intel"},
        {"68:05:CA", "Intel"}, {"8C:8D:28", "Intel"}, {"A4:BF:01", "Intel"}, {"D4:3D:7E", "Intel"},
        {"00:E0:4C", "Realtek"}, {"52:54:AB", "Realtek"}, {"74:D4:35", "Gigabyte"},
        {"00:14:22", "Dell"}, {"18:03:73", "Dell"}, {"B0:83:FE", "Dell"}, {"D4:BE:D9", "Dell"},
        {"00:17:A4", "HP"}, {"3C:D9:2B", "HP"}, {"9C:8E:99", "HP"},
        {"00:21:CC", "Lenovo"}, {"28:D2:44", "Lenovo"}, {"54:EE:75", "Lenovo"},
        {"00:25:90", "Supermicro"}, {"AC:1F:6B", "Supermicro"}, {"3C:EC:EF", "Supermicro"},
        {"00:16:3E", "Xen"}, {"D8:BB:C1", "MSI"}, {"B4:2E:99", "Gigabyte"},
        {"94:65:2D", "OnePlus"}, {"FC:F1:52", "Sony"}, {"7C:BB:8A", "Nintendo"},
        {"00:1A:11", "Google"}, {"3C:5A:B4", "Google"}, {"F4:F5:D8", "Google"},
        {"00:1D:D8", "Microsoft"}, {"28:18:78", "Microsoft"},
        {"00:16:6C", "Samsung"}, {"38:AA:3C", "Samsung"}, {"A8:06:00", "Samsung"}, {"CC:07:AB", "Samsung"},
    };

    if (const auto it = oui.find(prefix); it != oui.end())
    {
        return it->second;
    }

    // Check locally administered bit (bit 1 of first byte) -> randomized MAC (iOS/Android/macOS privacy MAC)
    const unsigned int first_byte = static_cast<unsigned int>(std::stoul(norm.substr(0, 2), nullptr, 16));
    if ((first_byte & 0x02u) != 0)
    {
        return "随机 MAC / 私有地址";
    }
    return {};
}

std::string SanitizeSingleLineBanner(const std::string& raw, std::size_t max_len)
{
    std::string out;
    out.reserve(std::min(raw.size(), max_len));
    bool prev_space = false;
    for (unsigned char c : raw)
    {
        if (c == '\r' || c == '\n')
        {
            if (!out.empty()) break;
            continue;
        }
        if (c == '\t' || c == ' ')
        {
            if (!out.empty() && !prev_space)
            {
                out.push_back(' ');
                prev_space = true;
            }
            continue;
        }
        if (c < 0x20 || c == 0x7F) continue;
        out.push_back(static_cast<char>(c));
        prev_space = false;
        if (out.size() >= max_len) break;
    }
    return Trim(out);
}

void ExtractHttpSummary(const std::string& raw_http, std::string& server_out, std::string& title_out)
{
    server_out.clear();
    title_out.clear();
    if (raw_http.empty()) return;

    const auto hdr_end = raw_http.find("\r\n\r\n");
    const std::string headers = hdr_end == std::string::npos ? raw_http : raw_http.substr(0, hdr_end);
    const std::string body = hdr_end == std::string::npos ? std::string{} : raw_http.substr(hdr_end + 4);

    // Extract Server header
    std::istringstream iss(headers);
    std::string line;
    while (std::getline(iss, line))
    {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const auto colon = line.find(':');
        if (colon == std::string::npos) continue;
        const auto key = ToLower(Trim(std::string_view(line).substr(0, colon)));
        if (key == "server")
        {
            server_out = SanitizeSingleLineBanner(line.substr(colon + 1), 64);
            break;
        }
    }

    // Extract <title>...</title> case-insensitively
    if (!body.empty())
    {
        const std::string lower_body = ToLower(body);
        const auto open_tag = lower_body.find("<title");
        if (open_tag != std::string::npos)
        {
            const auto gt = lower_body.find('>', open_tag);
            if (gt != std::string::npos)
            {
                const auto close_tag = lower_body.find("</title", gt + 1);
                if (close_tag != std::string::npos && close_tag > gt + 1)
                {
                    std::string raw_title = body.substr(gt + 1, close_tag - (gt + 1));
                    ReplaceAll(raw_title, "&amp;", "&");
                    ReplaceAll(raw_title, "&lt;", "<");
                    ReplaceAll(raw_title, "&gt;", ">");
                    ReplaceAll(raw_title, "&quot;", "\"");
                    ReplaceAll(raw_title, "&#39;", "'");
                    ReplaceAll(raw_title, "&nbsp;", " ");
                    // Replace newlines with spaces so multiline <title> parses cleanly
                    for (char& ch : raw_title)
                    {
                        if (ch == '\r' || ch == '\n' || ch == '\t') ch = ' ';
                    }
                    title_out = SanitizeSingleLineBanner(raw_title, 80);
                }
            }
        }
    }
}
} // namespace spacestation::network
