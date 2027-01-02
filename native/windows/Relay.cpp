#include "Relay.hpp"

#include <iphlpapi.h>

#include <algorithm>
#include <stdexcept>
#include <thread>
#if defined(_WIN32) && defined(L4D2_DIAGNOSTICS)
#include <atomic>
#endif

namespace l4d {
namespace {

void ensureWinsock()
{
    struct Winsock {
        Winsock()
        {
            WSADATA data{};
            if (WSAStartup(MAKEWORD(2, 2), &data) != 0)
                throw std::runtime_error("初始化 Winsock 失败");
        }
        ~Winsock() { WSACleanup(); }
    };
    static Winsock winsock;
}

[[noreturn]] void fail(const char *action)
{
    const int error = WSAGetLastError();
    throw std::runtime_error(std::string(action) + "（Winsock " + std::to_string(error) + "）");
}

std::string numericAddress(const sockaddr *address, int length)
{
    char host[NI_MAXHOST];
    if (getnameinfo(address, length, host, sizeof(host), nullptr, 0, NI_NUMERICHOST) != 0)
        throw std::runtime_error("读取 IP 地址失败");
    return host;
}

enum class Lookup { First, RelayTarget, LocalAddress };

sockaddr_in6 lookup(std::string host, Lookup mode = Lookup::First)
{
    ensureWinsock();
    if (host.size() >= 2 && host.front() == '[' && host.back() == ']')
        host = host.substr(1, host.size() - 2);
    if (host.empty() || host.size() >= NI_MAXHOST || host.find('\0') != std::string::npos)
        throw std::runtime_error("请输入 IPv6 地址或域名");

    wchar_t name[NI_MAXHOST];
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, host.c_str(), -1, name, NI_MAXHOST))
        throw std::runtime_error("域名编码无效");

    ADDRINFOW hints{};
    hints.ai_family = AF_INET6;
    hints.ai_socktype = SOCK_DGRAM;
    hints.ai_flags = mode == Lookup::LocalAddress ? AI_NUMERICHOST : 0;
    ADDRINFOW *results = nullptr;
    if (GetAddrInfoW(name, nullptr, &hints, &results) != 0)
        throw std::runtime_error("无法解析 IPv6 地址，请检查域名和网络连接");
    // Qt 1.0's server field kept the last IPv6 answer. The command generator uses the first.
    sockaddr_in6 address{};
    for (auto *entry = results; entry; entry = entry->ai_next) {
        const auto &candidate = *reinterpret_cast<const sockaddr_in6 *>(entry->ai_addr);
        if (!IN6_IS_ADDR_V4MAPPED(&candidate.sin6_addr) && !IN6_IS_ADDR_UNSPECIFIED(&candidate.sin6_addr))
            address = candidate;
        if (mode != Lookup::RelayTarget) break;
    }
    FreeAddrInfoW(results);
    if (IN6_IS_ADDR_UNSPECIFIED(&address.sin6_addr))
        throw std::runtime_error("请输入有效的 IPv6 地址");
    return address;
}

sockaddr_in6 routedSource(const sockaddr_in6 &destination)
{
    // Only the temporary socket is connected. No datagram is sent during route selection.
    const SOCKET probe = socket(AF_INET6, SOCK_DGRAM, IPPROTO_UDP);
    if (probe == INVALID_SOCKET) fail("创建 IPv6 路由查询套接字失败");
    sockaddr_in6 source{};
    int length = sizeof(source);
    const bool routed = connect(probe, reinterpret_cast<const sockaddr *>(&destination), sizeof(destination)) == 0 &&
                        getsockname(probe, reinterpret_cast<sockaddr *>(&source), &length) == 0;
    const int error = routed ? 0 : WSAGetLastError();
    closesocket(probe);
    if (!routed) {
        WSASetLastError(error);
        fail("自动选择本地 IPv6 地址失败");
    }
    if (IN6_IS_ADDR_UNSPECIFIED(&source.sin6_addr) || IN6_IS_ADDR_V4MAPPED(&source.sin6_addr))
        throw std::runtime_error("请选择有效的本地 IPv6 地址");
    return source;
}

} // namespace

std::vector<std::string> localAddresses(int family)
{
    ensureWinsock();
    std::vector<std::string> addresses;
    ULONG size = 15 * 1024;
    std::vector<unsigned char> storage;
    IP_ADAPTER_ADDRESSES *adapters = nullptr;
    constexpr ULONG flags = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER;
    ULONG result;
    do {
        storage.resize(size);
        adapters = reinterpret_cast<IP_ADAPTER_ADDRESSES *>(storage.data());
        result = GetAdaptersAddresses(family, flags, nullptr, adapters, &size);
    } while (result == ERROR_BUFFER_OVERFLOW);
    if (result != NO_ERROR)
        return addresses;

    for (auto *adapter = adapters; adapter; adapter = adapter->Next) {
        if (adapter->OperStatus != IfOperStatusUp) continue;
        for (auto *entry = adapter->FirstUnicastAddress; entry; entry = entry->Next) {
            const auto &address = entry->Address;
            if (!address.lpSockaddr || address.lpSockaddr->sa_family != family) continue;
            auto ip = numericAddress(address.lpSockaddr, address.iSockaddrLength);
            if (std::find(addresses.begin(), addresses.end(), ip) == addresses.end())
                addresses.push_back(ip);
        }
    }
    return addresses;
}

std::string preferredIPv4()
{
    ensureWinsock();
    constexpr auto fallback = "127.0.0.1";
    const SOCKET fd = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (fd == INVALID_SOCKET) return fallback;

    // UDP connect to TEST-NET-1 asks the kernel for a route without sending a datagram.
    sockaddr_in target{};
    target.sin_family = AF_INET;
    target.sin_port = htons(9);
    inet_pton(AF_INET, "192.0.2.1", &target.sin_addr);
    sockaddr_in source{};
    int size = sizeof(source);
    const bool routed = connect(fd, reinterpret_cast<const sockaddr *>(&target), sizeof(target)) == 0 &&
                        getsockname(fd, reinterpret_cast<sockaddr *>(&source), &size) == 0;
    closesocket(fd);
    if (!routed) return fallback;

    const auto ip = numericAddress(reinterpret_cast<const sockaddr *>(&source), size);
    if (ip == "0.0.0.0" || ip.rfind("127.", 0) == 0 || ip.rfind("169.254.", 0) == 0)
        return fallback;
    const auto addresses = localAddresses(AF_INET);
    return std::find(addresses.begin(), addresses.end(), ip) != addresses.end() ? ip : fallback;
}

std::string resolveIPv6(const std::string &server)
{
    const auto address = lookup(server);
    return numericAddress(reinterpret_cast<const sockaddr *>(&address), sizeof(address));
}

struct Relay::State {
    SOCKET ipv4 = INVALID_SOCKET;
    SOCKET ipv6 = INVALID_SOCKET;
    sockaddr_in6 destination{};
    WSAEVENT events[3]{}; // Stop, IPv4 readable, IPv6 readable.
    std::thread worker;
    std::string command;
    std::string remote;

    enum Stage { GameIn, ServerOut, ServerIn, GameOut, StageCount };
#if defined(_WIN32) && defined(L4D2_DIAGNOSTICS)
    std::atomic<std::uint64_t> packets[StageCount]{{0}, {0}, {0}, {0}};
    std::atomic<int> lastError{0};

    void recordError(int error = WSAGetLastError())
    {
        if (error && error != WSAEWOULDBLOCK)
            lastError.store(error, std::memory_order_relaxed);
    }

    void recordPacket(Stage stage, int result)
    {
        if (result == SOCKET_ERROR) recordError();
        else packets[stage].fetch_add(1, std::memory_order_relaxed); // Includes zero-length datagrams.
    }
#else
    static void recordError() {}
    static void recordPacket(Stage, int) {}
#endif

    ~State()
    {
        if (worker.joinable()) {
            WSASetEvent(events[0]);
            worker.join();
        }
        if (ipv4 != INVALID_SOCKET) closesocket(ipv4);
        if (ipv6 != INVALID_SOCKET) closesocket(ipv6);
        for (auto event : events)
            if (event != WSA_INVALID_EVENT) WSACloseEvent(event);
    }

    bool readEvents(SOCKET fd, WSAEVENT event, WSANETWORKEVENTS &pending)
    {
        const int result = WSAEnumNetworkEvents(fd, event, &pending);
#if defined(_WIN32) && defined(L4D2_DIAGNOSTICS)
        if (result == SOCKET_ERROR) recordError();
        else if (pending.lNetworkEvents & FD_READ) recordError(pending.iErrorCode[FD_READ_BIT]);
#endif
        return result != SOCKET_ERROR;
    }

    void run()
    {
        sockaddr_in game{};
        bool haveGame = false;
        char packet[65536];
        for (;;) {
            const auto ready = WSAWaitForMultipleEvents(3, events, FALSE, WSA_INFINITE, FALSE);
            if (ready == WSA_WAIT_EVENT_0) return;
            if (ready == WSA_WAIT_FAILED) {
                recordError();
                return;
            }

            // Check both directions on each wake so an active client cannot starve replies.
            WSANETWORKEVENTS pending{};
            if (!readEvents(ipv4, events[1], pending)) return;
            if (pending.lNetworkEvents & FD_READ) {
                sockaddr_in sender{};
                int length = sizeof(sender);
                const int n = recvfrom(ipv4, packet, sizeof(packet), 0,
                                       reinterpret_cast<sockaddr *>(&sender), &length);
                recordPacket(GameIn, n);
                if (n >= 0) {
                    // Match Qt 1.0: only the first sender owns the return path until restart.
                    if (!haveGame) {
                        game = sender;
                        haveGame = true;
                    }
                    recordPacket(ServerOut, sendto(ipv6, packet, n, 0,
                        reinterpret_cast<const sockaddr *>(&destination), sizeof(destination)));
                }
            }
            if (!readEvents(ipv6, events[2], pending)) return;
            if (pending.lNetworkEvents & FD_READ) {
                const int n = recvfrom(ipv6, packet, sizeof(packet), 0, nullptr, nullptr);
                recordPacket(ServerIn, n);
                if (n >= 0 && haveGame) {
                    recordPacket(GameOut, sendto(ipv4, packet, n, 0,
                        reinterpret_cast<const sockaddr *>(&game), sizeof(game)));
                }
            }
        }
    }
};

Relay::Relay(const Config &config) : state(std::make_unique<State>())
{
    ensureWinsock();
    if (config.localPort < 1 || config.localPort > 65535 ||
        config.remotePort < 1 || config.remotePort > 65535)
        throw std::runtime_error("端口应在 1 到 65535 之间");

    sockaddr_in local4{};
    local4.sin_family = AF_INET;
    local4.sin_port = htons(static_cast<unsigned short>(config.localPort));
    if (inet_pton(AF_INET, config.local4.c_str(), &local4.sin_addr) != 1 ||
        local4.sin_addr.s_addr == INADDR_ANY)
        throw std::runtime_error("请选择有效的本地 IPv4 地址");

    auto &remote = state->destination;
    remote = lookup(config.server, Lookup::RelayTarget);
    remote.sin6_port = htons(static_cast<unsigned short>(config.remotePort));
    auto local6 = config.local6.empty() ? routedSource(remote) : lookup(config.local6, Lookup::LocalAddress);
    local6.sin6_port = remote.sin6_port;

    state->ipv6 = socket(AF_INET6, SOCK_DGRAM, IPPROTO_UDP);
    if (state->ipv6 == INVALID_SOCKET)
        fail("创建 IPv6 套接字失败");
    const BOOL exclusive = TRUE;
    if (setsockopt(state->ipv6, SOL_SOCKET, SO_EXCLUSIVEADDRUSE,
                   reinterpret_cast<const char *>(&exclusive), sizeof(exclusive)) == SOCKET_ERROR ||
        bind(state->ipv6, reinterpret_cast<const sockaddr *>(&local6), sizeof(local6)) == SOCKET_ERROR)
        fail("绑定本地 IPv6 端口失败");

    state->ipv4 = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (state->ipv4 == INVALID_SOCKET)
        fail("创建 IPv4 套接字失败");
    if (setsockopt(state->ipv4, SOL_SOCKET, SO_EXCLUSIVEADDRUSE,
                   reinterpret_cast<const char *>(&exclusive), sizeof(exclusive)) == SOCKET_ERROR ||
        bind(state->ipv4, reinterpret_cast<const sockaddr *>(&local4), sizeof(local4)) == SOCKET_ERROR)
        fail("绑定本地 IPv4 端口失败");

    for (auto &event : state->events) {
        event = WSACreateEvent();
        if (event == WSA_INVALID_EVENT) fail("创建网络事件失败");
    }
    // WSAEventSelect also switches each socket to nonblocking mode.
    if (WSAEventSelect(state->ipv4, state->events[1], FD_READ) == SOCKET_ERROR ||
        WSAEventSelect(state->ipv6, state->events[2], FD_READ) == SOCKET_ERROR)
        fail("监听 UDP 事件失败");

    state->command = "connect " + config.local4 + ":" + std::to_string(config.localPort);
    state->remote = numericAddress(reinterpret_cast<const sockaddr *>(&remote), sizeof(remote));
    state->worker = std::thread(&State::run, state.get());
}

Relay::~Relay() = default;

std::string Relay::command() const { return state->command; }
std::string Relay::remoteAddress() const { return state->remote; }

#if defined(_WIN32) && defined(L4D2_DIAGNOSTICS)
RelayStats Relay::stats() const
{
    return {state->packets[State::GameIn].load(std::memory_order_relaxed),
            state->packets[State::ServerOut].load(std::memory_order_relaxed),
            state->packets[State::ServerIn].load(std::memory_order_relaxed),
            state->packets[State::GameOut].load(std::memory_order_relaxed),
            state->lastError.load(std::memory_order_relaxed)};
}
#endif

} // namespace l4d
