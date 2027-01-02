#include "Relay.hpp"

#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <stdexcept>
#include <thread>

namespace l4d {
namespace {

[[noreturn]] void fail(const char *action)
{
    const int error = errno;
    throw std::runtime_error(std::string(action) + "：" + std::strerror(error));
}

std::string numericAddress(const sockaddr *address)
{
    char host[NI_MAXHOST];
    if (getnameinfo(address, address->sa_len, host, sizeof(host), nullptr, 0, NI_NUMERICHOST))
        return {};
    return host;
}

sockaddr_in6 lookup(std::string host, bool local = false)
{
    if (host.size() >= 2 && host.front() == '[' && host.back() == ']')
        host = host.substr(1, host.size() - 2);
    if (host.empty() || host.find('\0') != std::string::npos)
        throw std::runtime_error("请输入 IPv6 地址或域名");

    addrinfo hints{};
    hints.ai_family = AF_INET6;
    hints.ai_socktype = SOCK_DGRAM;
    hints.ai_flags = local ? AI_NUMERICHOST : 0;
    addrinfo *results = nullptr;
    const int error = getaddrinfo(host.c_str(), nullptr, &hints, &results);
    if (error)
        throw std::runtime_error(std::string("无法解析 IPv6 地址：") + gai_strerror(error));
    const auto address = *reinterpret_cast<sockaddr_in6 *>(results->ai_addr);
    freeaddrinfo(results);
    if (IN6_IS_ADDR_V4MAPPED(&address.sin6_addr) || IN6_IS_ADDR_UNSPECIFIED(&address.sin6_addr))
        throw std::runtime_error("请输入有效的 IPv6 地址");
    return address;
}

} // namespace

std::vector<std::string> localAddresses(int family)
{
    std::vector<std::string> addresses;
    ifaddrs *interfaces = nullptr;
    if (getifaddrs(&interfaces) != 0)
        return addresses;
    std::unique_ptr<ifaddrs, decltype(&freeifaddrs)> guard(interfaces, freeifaddrs);
    for (auto *item = interfaces; item; item = item->ifa_next) {
        if (!(item->ifa_flags & IFF_UP) || !item->ifa_addr || item->ifa_addr->sa_family != family)
            continue;
        auto address = numericAddress(item->ifa_addr);
        if (!address.empty() && std::find(addresses.begin(), addresses.end(), address) == addresses.end())
            addresses.push_back(address);
    }
    return addresses;
}

std::string preferredIPv4()
{
    constexpr auto fallback = "127.0.0.1";
    const int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) return fallback;

    // UDP connect to TEST-NET-1 asks the kernel for a route without sending a datagram.
    sockaddr_in target{};
    target.sin_len = sizeof(target);
    target.sin_family = AF_INET;
    target.sin_port = htons(9);
    inet_pton(AF_INET, "192.0.2.1", &target.sin_addr);
    sockaddr_in source{};
    socklen_t size = sizeof(source);
    const bool routed = connect(fd, reinterpret_cast<const sockaddr *>(&target), sizeof(target)) == 0 &&
                        getsockname(fd, reinterpret_cast<sockaddr *>(&source), &size) == 0;
    close(fd);
    if (!routed) return fallback;

    const auto ip = numericAddress(reinterpret_cast<const sockaddr *>(&source));
    if (ip == "0.0.0.0" || ip.rfind("127.", 0) == 0 || ip.rfind("169.254.", 0) == 0)
        return fallback;
    const auto addresses = localAddresses(AF_INET);
    return std::find(addresses.begin(), addresses.end(), ip) != addresses.end() ? ip : fallback;
}

std::string resolveIPv6(const std::string &server)
{
    const auto address = lookup(server);
    return numericAddress(reinterpret_cast<const sockaddr *>(&address));
}

struct Relay::State {
    int ipv4 = -1;
    int ipv6 = -1;
    int stop[2] = {-1, -1};
    std::thread worker;
    std::string command;
    std::string remote;

    ~State()
    {
        // Closing the pipe wakes poll even when there is no game traffic.
        if (stop[1] >= 0) close(stop[1]);
        if (worker.joinable()) worker.join();
        if (stop[0] >= 0) close(stop[0]);
        if (ipv6 >= 0) close(ipv6);
        if (ipv4 >= 0) close(ipv4);
    }

    void run() const
    {
        pollfd fds[] = {{stop[0], POLLIN, 0}, {ipv4, POLLIN, 0}, {ipv6, POLLIN, 0}};
        sockaddr_in game{};
        char packet[65536];
        while (true) {
            if (poll(fds, 3, -1) < 0) {
                if (errno == EINTR) continue;
                return;
            }
            if (fds[0].revents) return;

            if (fds[1].revents) {
                sockaddr_in sender{};
                socklen_t size = sizeof(sender);
                const auto n = recvfrom(ipv4, packet, sizeof(packet), MSG_DONTWAIT,
                                        reinterpret_cast<sockaddr *>(&sender), &size);
                if (n >= 0) {
                    game = sender; // The game may change its source port on reconnect.
                    send(ipv6, packet, n, MSG_DONTWAIT);
                }
            }
            if (fds[2].revents) {
                const auto n = recv(ipv6, packet, sizeof(packet), MSG_DONTWAIT);
                if (n >= 0 && game.sin_port)
                    sendto(ipv4, packet, n, MSG_DONTWAIT,
                           reinterpret_cast<const sockaddr *>(&game), sizeof(game));
            }
        }
    }
};

Relay::Relay(const Config &config) : state(std::make_unique<State>())
{
    if (config.localPort < 1 || config.localPort > 65535 ||
        config.remotePort < 1 || config.remotePort > 65535)
        throw std::runtime_error("端口应在 1 到 65535 之间");

    sockaddr_in local4{};
    local4.sin_len = sizeof(local4);
    local4.sin_family = AF_INET;
    local4.sin_port = htons(config.localPort);
    if (inet_pton(AF_INET, config.local4.c_str(), &local4.sin_addr) != 1 ||
        local4.sin_addr.s_addr == INADDR_ANY)
        throw std::runtime_error("请选择有效的本地 IPv4 地址");

    auto remote = lookup(config.server);
    remote.sin6_port = htons(config.remotePort);
    sockaddr_in6 local6{};
    local6.sin6_len = sizeof(local6);
    local6.sin6_family = AF_INET6;
    if (!config.local6.empty())
        local6 = lookup(config.local6, true);

    state->ipv4 = socket(AF_INET, SOCK_DGRAM, 0);
    if (state->ipv4 < 0)
        fail("创建 IPv4 套接字失败");
    state->ipv6 = socket(AF_INET6, SOCK_DGRAM, 0);
    if (state->ipv6 < 0)
        fail("创建 IPv6 套接字失败");
    if (bind(state->ipv4, reinterpret_cast<const sockaddr *>(&local4), sizeof(local4)) < 0)
        fail("绑定本地 IPv4 端口失败");
    // Leave the IPv6 source port at zero so the OS allocates an unused port.
    if (bind(state->ipv6, reinterpret_cast<const sockaddr *>(&local6), sizeof(local6)) < 0)
        fail("绑定本地 IPv6 地址失败");
    if (connect(state->ipv6, reinterpret_cast<const sockaddr *>(&remote), sizeof(remote)) < 0)
        fail("连接 IPv6 服务器失败");
    if (pipe(state->stop) < 0)
        fail("创建停止信号管道失败");

    state->command = "connect " + config.local4 + ":" + std::to_string(config.localPort);
    state->remote = numericAddress(reinterpret_cast<const sockaddr *>(&remote));
    state->worker = std::thread(&State::run, state.get());
}

Relay::~Relay() = default;

std::string Relay::command() const { return state->command; }
std::string Relay::remoteAddress() const { return state->remote; }

} // namespace l4d
