#include "Relay.hpp"

#include <algorithm>
#include <cstring>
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

sockaddr_in6 bind6(SOCKET fd, const in6_addr &address)
{
    sockaddr_in6 endpoint{};
    endpoint.sin6_family = AF_INET6;
    endpoint.sin6_addr = address;
    int length = sizeof(endpoint);
    check(bind(fd, reinterpret_cast<const sockaddr *>(&endpoint), length) == 0 &&
          getsockname(fd, reinterpret_cast<sockaddr *>(&endpoint), &length) == 0,
          "Cannot allocate local IPv6 port");
    return endpoint;
}

template<class Address>
void sendPacket(SOCKET fd, const Address &target, const std::string &payload)
{
    const int size = static_cast<int>(payload.size());
    check(sendto(fd, payload.data(), size, 0, reinterpret_cast<const sockaddr *>(&target),
                 sizeof(target)) == size, "UDP send failed");
}

template<class Address>
Address receivePacket(SOCKET fd, const std::string &payload)
{
    Address source{};
    int length = sizeof(source);
    char buffer[256];
    int n = recvfrom(fd, buffer, sizeof(buffer), 0, reinterpret_cast<sockaddr *>(&source), &length);
    check(n >= 0 && std::string(buffer, n) == payload, "UDP datagram missing or damaged");
    return source;
}

void expectReply(SOCKET game, const sockaddr_in &local, const std::string &payload)
{
    const auto source = receivePacket<sockaddr_in>(game, payload);
    check(source.sin_port == local.sin_port && source.sin_addr.s_addr == local.sin_addr.s_addr,
          "Unexpected IPv4 reply source");
}

void independentServer(l4d::Config config, const sockaddr_in &local)
{
    // Two local addresses on one /64 allow separate sockets to use the same UDP port.
    const auto addresses = l4d::localAddresses(AF_INET6);
    for (const auto &a : addresses) {
        in6_addr source{};
        if (inet_pton(AF_INET6, a.c_str(), &source) != 1 || IN6_IS_ADDR_LOOPBACK(&source) ||
            IN6_IS_ADDR_LINKLOCAL(&source) || IN6_IS_ADDR_UNSPECIFIED(&source)) continue;
        for (const auto &b : addresses) {
            in6_addr target{};
            if (a == b || inet_pton(AF_INET6, b.c_str(), &target) != 1 ||
                std::memcmp(&source, &target, 8) != 0) continue;
            Socket server(AF_INET6), first(AF_INET), second(AF_INET);
            const auto endpoint = bind6(server.fd, target);
            config.local6 = a;
            config.server = b;
            config.remotePort = ntohs(endpoint.sin6_port);
            l4d::Relay relay(config);
            for (SOCKET sender : {first.fd, second.fd}) {
                const std::string payload = sender == first.fd ? "first" : "second";
                sendPacket(sender, local, payload);
                const auto peer = receivePacket<sockaddr_in6>(server.fd, payload);
                check(peer.sin6_port == endpoint.sin6_port &&
                      std::memcmp(&peer.sin6_addr, &source, sizeof(source)) == 0,
                      "Wrong IPv6 source address or port");
                sendPacket(server.fd, peer, payload);
                expectReply(first.fd, local, payload);
            }
            std::cout << "Separate local IPv6 server passed\n";
            return;
        }
    }
    std::cout << "SKIP: no pair of local non-loopback IPv6 addresses on one /64\n";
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
    sockaddr_in6 endpoint{};
    {
        Socket occupied(AF_INET6);
        endpoint = bind6(occupied.fd, in6addr_loopback);
        config.remotePort = ntohs(endpoint.sin6_port);
        expectFailure(config); // An occupied IPv6 port must not trigger ephemeral fallback.
    }
    auto invalid = config;
    invalid.localPort = 0;
    expectFailure(invalid);

    Socket first(AF_INET), second(AF_INET);
    {
        l4d::Relay relay(config);
        check(relay.command() == "connect 127.0.0.1:" + std::to_string(config.localPort),
              "Wrong game command");
        check(relay.remoteAddress() == "::1", "Wrong remote address");
        auto conflict = config;
        conflict.remotePort = ntohs(bind6(Socket(AF_INET6).fd, in6addr_loopback).sin6_port);
        expectFailure(conflict);
        // The relay sends to its own ::1 socket, not a separate server.
        const std::string binary("one\0two", 7);
        sendPacket(first.fd, local, binary);
        expectReply(first.fd, local, binary);
        sendPacket(second.fd, local, "second client");
        expectReply(first.fd, local, "second client");
        Socket other(AF_INET6);
        const auto alternate = bind6(other.fd, in6addr_loopback);
        check(alternate.sin6_port != endpoint.sin6_port, "Expected a different source port");
        sendPacket(other.fd, endpoint, "reply from another port");
        expectReply(first.fd, local, "reply from another port");
    }
    {
        config.server = "[::1]";
        config.local6 = "::1";
        l4d::Relay restarted(config);
        sendPacket(second.fd, local, "");
        expectReply(second.fd, local, "");
        sendPacket(first.fd, local, "restarted");
        expectReply(second.fd, local, "restarted");
    }
    std::cout << "IPv6 self-loop and alternate source passed\n";
    independentServer(config, local);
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
