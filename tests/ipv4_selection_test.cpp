#include "IPv4Selection.hpp"

#include <iostream>
#include <string>
#include <vector>

int main()
{
#ifdef _WIN32
    WSADATA data{};
    if (WSAStartup(MAKEWORD(2, 2), &data) != 0) {
        std::cerr << "WSAStartup failed\n";
        return 1;
    }
#endif
    int failures = 0;
    auto expect = [&](const std::vector<std::string> &addresses, const std::string &routed,
                      const std::string &expected) {
        const auto actual = l4d::selectIPv4(addresses, routed);
        if (actual == expected) return;
        std::cerr << "Addresses:";
        for (const auto &ip : addresses) std::cerr << " [" << ip << "]";
        std::cerr << ", route [" << routed << "], expected " << expected << ", got " << actual << '\n';
        ++failures;
    };

    // The route breaks ties only within the highest-priority available group.
    expect({"127.0.0.1", "172.17.0.1", "10.1.2.3", "192.168.1.8"}, "10.1.2.3", "192.168.1.8");
    expect({"172.31.2.3", "10.255.1.2"}, "172.31.2.3", "10.255.1.2");
    expect({"192.168.9.8", "192.168.1.7"}, "192.168.1.7", "192.168.1.7");
    expect({"192.168.9.8", "192.168.1.7"}, "", "192.168.9.8");
    expect({"10.3.0.1", "10.2.0.1"}, "10.2.0.1", "10.2.0.1");
    expect({"10.3.0.1", "10.2.0.1"}, "192.168.1.8", "10.3.0.1");
    expect({"172.16.0.1", "172.31.0.1"}, "172.31.0.1", "172.31.0.1");
    expect({"198.51.100.2", "192.0.2.3"}, "192.0.2.3", "192.0.2.3");

    // Other 192/8 and 172/8 addresses still qualify as ordinary unicast.
    expect({"192.167.1.2", "172.16.0.1"}, "192.167.1.2", "172.16.0.1");
    expect({"192.169.1.2", "172.31.0.1"}, "192.169.1.2", "172.31.0.1");
    expect({"198.51.100.2", "172.15.255.254", "172.32.0.1"}, "", "198.51.100.2");
    expect({"172.32.0.1", "192.0.2.3"}, "", "172.32.0.1");
    expect({"127.0.0.1", "192.0.2.3"}, "127.0.0.1", "192.0.2.3");
    expect({"169.254.1.1", "169.253.1.1"}, "169.254.1.1", "169.253.1.1");
    expect({"224.0.0.1", "223.255.255.254"}, "224.0.0.1", "223.255.255.254");

    expect({}, "192.168.1.1", "127.0.0.1");
    expect({"0.0.0.0", "0.1.2.3", "127.0.0.2", "169.254.0.1", "224.0.0.1",
            "239.1.1.1", "240.0.0.1", "255.255.255.255"}, "127.0.0.2", "127.0.0.1");
    expect({"", "::1", "localhost", "10.0.0", "192.168.0.256", "10.1.1.1:33233"}, "", "127.0.0.1");

#ifdef _WIN32
    WSACleanup();
#endif
    return failures ? 1 : 0;
}
