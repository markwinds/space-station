#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace spacestation::network
{
inline constexpr std::size_t kMaximumScanHosts = 4096;
inline constexpr std::size_t kMaximumQuickPorts = 64;
inline constexpr std::size_t kMaximumDeepPorts = 4096;

std::uint32_t ParseIpv4(const std::string& text);
std::string FormatIpv4(std::uint32_t address);
std::string AddressScope(std::uint32_t address);

// Expands comma/whitespace-separated targets supporting:
// - Single IP: 192.168.1.1
// - CIDR: 192.168.1.0/24
// - Short range: 192.168.1.10-100
// - Full range: 192.168.1.10-192.168.2.5
std::vector<std::string> ExpandTargets(const std::string& input, std::size_t max_hosts = kMaximumScanHosts);

// Expands comma-separated ports and ranges like "22,80,443,8000-8100"
std::vector<int> ParsePortSpec(const std::string& spec, std::size_t max_ports = kMaximumDeepPorts);

std::string ServiceName(int port);
bool IsHttpPort(int port);
bool IsHttpsPort(int port);
bool IsBannerFirstPort(int port);

std::string NormalizeMac(const std::string& raw);
std::string LookupOuiVendor(const std::string& mac);

void ExtractHttpSummary(const std::string& raw_http, std::string& server_out, std::string& title_out);
std::string SanitizeSingleLineBanner(const std::string& raw, std::size_t max_len = 96);
} // namespace spacestation::network
