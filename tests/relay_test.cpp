#include "Relay.hpp"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <unistd.h>

#include <algorithm>
#include <iostream>
#include <stdexcept>

namespace {

void check(bool ok, const char *message)
{
    if (!ok) throw std::runtime_error(message);
}

void expectFailure(const l4d::Config &config)
{
    try {
        l4d::Relay relay(config);
    } catch (const std::runtime_error &) {
        return;
    }
    throw std::runtime_error("Invalid or conflicting configuration was accepted");
}

struct Socket {
    explicit Socket(int family) : fd(socket(family, SOCK_DGRAM, 0))
    {
        check(fd >= 0, "socket failed");
    }
    ~Socket() { close(fd); }
    int fd;
};

void roundTrip(int game, int server, const sockaddr_in &local, const std::string &payload)
{
    const auto size = static_cast<ssize_t>(payload.size());
    check(sendto(game, payload.data(), payload.size(), 0, reinterpret_cast<const sockaddr *>(&local),
                 sizeof(local)) == size, "game send failed");
    pollfd incoming{server, POLLIN, 0};
    check(poll(&incoming, 1, 2000) == 1, "IPv6 server timed out");
    sockaddr_in6 peer{};
    socklen_t length = sizeof(peer);
    char buffer[256];
    check(recvfrom(server, buffer, sizeof(buffer), 0, reinterpret_cast<sockaddr *>(&peer), &length) == size
          && std::string(buffer, payload.size()) == payload, "IPv6 payload mismatch");
    check(sendto(server, buffer, payload.size(), 0, reinterpret_cast<const sockaddr *>(&peer),
                 length) == size, "server send failed");
    pollfd response{game, POLLIN, 0};
    check(poll(&response, 1, 2000) == 1, "IPv4 client timed out");
    sockaddr_in source{};
    length = sizeof(source);
    check(recvfrom(game, buffer, sizeof(buffer), 0, reinterpret_cast<sockaddr *>(&source), &length) == size
          && std::string(buffer, payload.size()) == payload, "IPv4 payload mismatch");
    check(source.sin_port == local.sin_port && source.sin_addr.s_addr == local.sin_addr.s_addr,
          "Unexpected game reply source");
}

void test()
{
    l4d::Config config;
    check(config.localPort == 33233 && config.remotePort == 50721, "Wrong default ports");
    check(l4d::resolveIPv6("[::1]") == "::1", "Bracketed literal failed");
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
    expectFailure(config);
    config.server = "::ffff:127.0.0.1";
    expectFailure(config);
    config.server = "::1";
    config.remotePort = 65536;
    expectFailure(config);

    Socket server(AF_INET6);
    sockaddr_in6 endpoint{};
    endpoint.sin6_len = sizeof(endpoint);
    endpoint.sin6_family = AF_INET6;
    endpoint.sin6_addr = in6addr_loopback;
    socklen_t length = sizeof(endpoint);
    check(bind(server.fd, reinterpret_cast<const sockaddr *>(&endpoint), length) == 0,
          "Cannot bind IPv6 loopback");
    check(getsockname(server.fd, reinterpret_cast<sockaddr *>(&endpoint), &length) == 0,
          "Cannot determine server port");
    config.remotePort = ntohs(endpoint.sin6_port);
    config.localPort = 0;
    expectFailure(config);
    config.localPort = l4d::defaultLocalPort;
    sockaddr_in local{};
    local.sin_len = sizeof(local);
    local.sin_family = AF_INET;
    local.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    local.sin_port = htons(config.localPort);
    Socket game(AF_INET);
    {
        l4d::Relay relay(config);
        check(relay.command() == "connect 127.0.0.1:33233", "Wrong game command");
        check(relay.remoteAddress() == "::1", "Wrong remote address");
        expectFailure(config);
        roundTrip(game.fd, server.fd, local, std::string("one\0two", 7));
        Socket reconnected(AF_INET);
        roundTrip(reconnected.fd, server.fd, local, "new game port");
    }
    config.local6 = "::1";
    l4d::Relay restarted(config);
    roundTrip(game.fd, server.fd, local, "");
}

} // namespace

int main()
{
    try {
        test();
        std::cout << "Relay tests passed\n";
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
