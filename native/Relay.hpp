#pragma once

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <sys/socket.h>
#endif

#include <memory>
#include <string>
#include <vector>
#if defined(_WIN32) && defined(L4D2_DIAGNOSTICS)
#include <cstdint>
#endif

namespace l4d {

inline constexpr int defaultLocalPort = 33233;
inline constexpr int defaultRemotePort = 50721;

struct Config {
    std::string server;
    int remotePort = defaultRemotePort;
    std::string local4 = "127.0.0.1";
    std::string local6; // Empty selects the source address via the routing table.
    int localPort = defaultLocalPort;
};

std::vector<std::string> localAddresses(int family);
std::string preferredIPv4();
std::string resolveIPv6(const std::string &server);

#if defined(_WIN32) && defined(L4D2_DIAGNOSTICS)
struct RelayStats {
    std::uint64_t gameIn, serverOut, serverIn, gameOut;
    int lastError;
};
#endif

class Relay {
public:
    explicit Relay(const Config &config);
    ~Relay();

    std::string command() const;
    std::string remoteAddress() const;
#if defined(_WIN32) && defined(L4D2_DIAGNOSTICS)
    RelayStats stats() const;
#endif

private:
    struct State;
    std::unique_ptr<State> state;
};

} // namespace l4d
