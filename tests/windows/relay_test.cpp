#include "Relay.hpp"

#include <algorithm>
#include <iostream>
#include <stdexcept>

namespace {

void check(bool ok, const char *message)
{
    if (!ok) throw std::runtime_error(message);
}

struct Socket {
    SOCKET fd;

    explicit Socket(int family) : fd(socket(family, SOCK_DGRAM, IPPROTO_UDP))
    {
        check(fd != INVALID_SOCKET, "socket failed");
        const DWORD timeout = 2000;
        check(setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char *>(&timeout),
                         sizeof(timeout)) == 0, "setsockopt failed");
    }

    ~Socket() { closesocket(fd); }
};

// Probe without sending. Relay must acquire its own exclusive bind before any test traffic.
int availablePort(sockaddr_in local)
{
    Socket probe(AF_INET);
    const BOOL exclusive = TRUE;
    check(setsockopt(probe.fd, SOL_SOCKET, SO_EXCLUSIVEADDRUSE,
                     reinterpret_cast<const char *>(&exclusive), sizeof(exclusive)) == 0,
          "Cannot make IPv4 probe exclusive");
    int length = sizeof(local);
    if (bind(probe.fd, reinterpret_cast<const sockaddr *>(&local), length) == SOCKET_ERROR) {
        const int error = WSAGetLastError();
        if (local.sin_port && (error == WSAEADDRINUSE || error == WSAEACCES)) return 0;
        throw std::runtime_error("IPv4 probe failed: " + std::to_string(error));
    }
    check(getsockname(probe.fd, reinterpret_cast<sockaddr *>(&local), &length) == 0,
          "Cannot determine IPv4 probe port");
    return ntohs(local.sin_port);
}

void expectFailure(const l4d::Config &config)
{
    try {
        l4d::Relay relay(config);
    } catch (const std::runtime_error &error) {
        const std::string text = error.what();
        check(config.server.empty() || text.find(config.server) == std::string::npos,
              "Error disclosed the server input");
        check(text.find("::1") == std::string::npos, "Error disclosed the resolved address");
        return;
    }
    throw std::runtime_error("Invalid or conflicting configuration was accepted");
}

void roundTrip(SOCKET game, SOCKET server, const sockaddr_in &local, const std::string &payload)
{
    const int size = static_cast<int>(payload.size());
    check(sendto(game, payload.data(), size, 0, reinterpret_cast<const sockaddr *>(&local),
                 sizeof(local)) == size, "game send failed");
    sockaddr_in6 peer{};
    int length = sizeof(peer);
    char buffer[256];
    check(recvfrom(server, buffer, sizeof(buffer), 0, reinterpret_cast<sockaddr *>(&peer), &length) == size
          && std::string(buffer, size) == payload, "IPv6 packet missing or damaged");
    check(peer.sin6_port != 0 && IN6_IS_ADDR_LOOPBACK(&peer.sin6_addr), "Unexpected IPv6 sender");
    check(sendto(server, buffer, size, 0, reinterpret_cast<const sockaddr *>(&peer),
                 length) == size, "server send failed");
    sockaddr_in source{};
    length = sizeof(source);
    check(recvfrom(game, buffer, sizeof(buffer), 0, reinterpret_cast<sockaddr *>(&source), &length) == size
          && std::string(buffer, size) == payload, "IPv4 reply missing or damaged");
    check(source.sin_port == local.sin_port && source.sin_addr.s_addr == local.sin_addr.s_addr,
          "Unexpected IPv4 reply source");
}

void test()
{
    // The resolver must initialize Winsock on its own for socatCmdGenerator.
    check(l4d::resolveIPv6("[::1]") == "::1", "Bracketed literal failed");
    check(l4d::resolveIPv6("localhost") == "::1", "localhost lookup failed");
    const auto addresses = l4d::localAddresses(AF_INET);
    check(std::find(addresses.begin(), addresses.end(), "127.0.0.1") != addresses.end(),
          "IPv4 loopback address missing");
    const auto preferred = l4d::preferredIPv4();
    std::cout << "Preferred IPv4: " << preferred << '\n';
    check(std::find(addresses.begin(), addresses.end(), preferred) != addresses.end(),
          "Preferred IPv4 is not a local interface address");
    check(preferred == "127.0.0.1" || (preferred != "0.0.0.0" &&
          preferred.rfind("127.", 0) != 0 && preferred.rfind("169.254.", 0) != 0),
          "Invalid preferred IPv4");

    l4d::Config config;
    check(config.localPort == 33233 && config.remotePort == 50721, "Wrong default ports");
    expectFailure(config);
    config.server = "2001:db8::typo";
    expectFailure(config);
    config.server = "::ffff:127.0.0.1";
    expectFailure(config);
    config.server = "::";
    expectFailure(config);
    config.server = "localhost";
    config.remotePort = 65536;
    expectFailure(config);

    Socket server(AF_INET6);
    sockaddr_in6 endpoint{};
    endpoint.sin6_family = AF_INET6;
    endpoint.sin6_addr = in6addr_loopback;
    int length = sizeof(endpoint);
    check(bind(server.fd, reinterpret_cast<const sockaddr *>(&endpoint), length) == 0,
          "Cannot bind IPv6 loopback");
    check(getsockname(server.fd, reinterpret_cast<sockaddr *>(&endpoint), &length) == 0,
          "Cannot determine server port");
    config.remotePort = ntohs(endpoint.sin6_port);
    config.localPort = 0;
    expectFailure(config);
    sockaddr_in local{};
    local.sin_family = AF_INET;
    local.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    local.sin_port = htons(l4d::defaultLocalPort);
    config.localPort = availablePort(local);
    if (!config.localPort) {
        local.sin_port = 0;
        config.localPort = availablePort(local);
        local.sin_port = htons(static_cast<unsigned short>(config.localPort));
        std::cout << "33233 unavailable, using port " << config.localPort << '\n';
    }
    Socket game(AF_INET);
    {
        l4d::Relay relay(config);
        check(relay.command() == "connect 127.0.0.1:" + std::to_string(config.localPort),
              "Wrong game command");
        check(relay.remoteAddress() == "::1", "Wrong remote address");
        expectFailure(config);
        roundTrip(game.fd, server.fd, local, std::string("one\0two", 7));
        Socket reconnected(AF_INET);
        roundTrip(reconnected.fd, server.fd, local, "new game port");
    }
    config.server = "[::1]";
    config.local6 = "::1";
    l4d::Relay restarted(config);
    roundTrip(game.fd, server.fd, local, "");
    roundTrip(game.fd, server.fd, local, "restarted");
}

} // namespace

int main()
{
    try {
        test();
        std::cout << "Windows relay tests passed\n";
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
