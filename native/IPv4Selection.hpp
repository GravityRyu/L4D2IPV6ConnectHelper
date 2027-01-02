#pragma once

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <sys/socket.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#endif

#include <string>
#include <vector>

namespace l4d {

// Prefer LAN ranges. The route breaks ties within a range, then enumeration order wins.
inline std::string selectIPv4(const std::vector<std::string> &addresses, const std::string &routed)
{
    std::string selected = "127.0.0.1";
    int best = 4;
    for (const auto &address : addresses) {
        in_addr parsed{};
        if (address.find_first_not_of("0123456789.") != std::string::npos ||
            inet_pton(AF_INET, address.c_str(), &parsed) != 1)
            continue;
        const auto ip = ntohl(parsed.s_addr);
        const auto first = ip >> 24;
        const auto second = (ip >> 16) & 255;
        if (first == 0 || first == 127 || first >= 224 || (first == 169 && second == 254))
            continue;

        int rank = 3;
        if (first == 192 && second == 168) rank = 0;
        else if (first == 10) rank = 1;
        else if (first == 172 && second >= 16 && second <= 31) rank = 2;
        if (rank < best || (rank == best && address == routed)) {
            selected = address;
            best = rank;
        }
    }
    return selected;
}

} // namespace l4d
