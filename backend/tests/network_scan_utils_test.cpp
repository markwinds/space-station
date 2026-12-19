#include "network/network_scan_utils.hpp"

#include <cassert>
#include <iostream>
#include <string>

using namespace spacestation::network;

int main()
{
    // 1. ExpandTargets: CIDR, single IP, short range, full range, deduplication
    {
        const auto single = ExpandTargets("192.168.1.42");
        assert(single.size() == 1 && single[0] == "192.168.1.42");

        const auto short_range = ExpandTargets("192.168.1.10-12");
        assert(short_range.size() == 3);
        assert(short_range[0] == "192.168.1.10" && short_range[2] == "192.168.1.12");

        const auto full_range = ExpandTargets("10.0.0.254-10.0.1.1");
        assert(full_range.size() == 4);
        assert(full_range[0] == "10.0.0.254" && full_range[3] == "10.0.1.1");

        const auto combo = ExpandTargets("192.168.1.0/30, 192.168.1.1, 192.168.1.5-6");
        assert(combo.size() == 4); // .1, .2, .5, .6 (deduped .1)
    }

    // 2. ParsePortSpec
    {
        const auto ports = ParsePortSpec("22, 80, 443, 8000-8002, 80");
        assert(ports.size() == 6);
        assert(ports[0] == 22 && ports[3] == 8000 && ports[5] == 8002);
    }

    // 3. MAC normalization & OUI lookup
    {
        assert(NormalizeMac("b8:27:eb:1:2:a") == "B8:27:EB:01:02:0A");
        assert(LookupOuiVendor("b8:27:eb:1:2:a") == "Raspberry Pi");
        assert(LookupOuiVendor("00-11-32-aa-bb-cc") == "Synology");
        assert(LookupOuiVendor("02:11:22:33:44:55") == "随机 MAC / 私有地址");
        assert(NormalizeMac("(incomplete)").empty());
    }

    // 4. HTTP summary extraction
    {
        std::string server, title;
        ExtractHttpSummary(
            "HTTP/1.1 200 OK\r\nServer: nginx/1.25\r\nContent-Type: text/html\r\n\r\n"
            "<html><head><TITLE>  Space &amp; Station \n</TITLE></head></html>",
            server, title);
        assert(server == "nginx/1.25");
        assert(title == "Space & Station");
    }

    std::cout << "network-scan-utils-test passed\n";
    return 0;
}
