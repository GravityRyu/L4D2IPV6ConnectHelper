#include "Window.hpp"

#include <cstring>
#include <iostream>
#include <stdexcept>
#include <type_traits>

namespace {

void require(bool ok, const char *message)
{
    if (!ok) throw std::runtime_error(message);
}

struct Udp {
    SOCKET fd;
    explicit Udp(int family) : fd(socket(family, SOCK_DGRAM, IPPROTO_UDP))
    {
        require(fd != INVALID_SOCKET, "Cannot create test socket");
    }
    ~Udp() { closesocket(fd); }
    Udp(const Udp &) = delete;
    Udp &operator=(const Udp &) = delete;

    template<class Address>
    void bindEphemeral(Address &address)
    {
        auto *sa = reinterpret_cast<sockaddr *>(&address);
        int size = sizeof(address);
        require(bind(fd, sa, size) == 0 && getsockname(fd, sa, &size) == 0, "Cannot bind local test port");
    }
};

sockaddr_in localEndpoint(const std::wstring &ip)
{
    sockaddr_in local{};
    local.sin_family = AF_INET;
    require(InetPtonW(AF_INET, ip.c_str(), &local.sin_addr) == 1, "Invalid IPv4 selection");
    Udp(AF_INET).bindEphemeral(local); // Release the assigned port before clicking Start.
    return local;
}

template<class Address, class Peer, int N>
void transfer(SOCKET from, const Address &target, SOCKET to, Peer &sender, const char (&bytes)[N])
{
    const DWORD timeout = 2000;
    require(setsockopt(to, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char *>(&timeout),
                       sizeof(timeout)) == 0, "Cannot set test receive timeout");
    require(sendto(from, bytes, N, 0, reinterpret_cast<const sockaddr *>(&target), sizeof(target)) == N,
            "Cannot send test datagram");
    char data[N];
    int size = sizeof(sender);
    int received = recvfrom(to, data, N, 0, reinterpret_cast<sockaddr *>(&sender), &size);
    if (received == SOCKET_ERROR) {
        const int error = WSAGetLastError();
        std::cerr << (std::is_same_v<Peer, sockaddr_in6> ? "IPv6 server" : "IPv4 game")
                  << (error == WSAETIMEDOUT ? " timed out" : " receive failed") << " (Winsock " << error << ")\n";
    }
    require(received == N && std::memcmp(bytes, data, N) == 0, "Missing or damaged UDP datagram");
}

} // namespace

struct TestSettings {
    const std::wstring path = L"Software\\L4D2Helper-Smoke-" + std::to_wstring(GetCurrentProcessId()) +
                              L"-" + std::to_wstring(GetTickCount64());
    HKEY key = nullptr;

    bool create()
    {
        DWORD disposition = 0;
        if (RegCreateKeyExW(HKEY_CURRENT_USER, path.c_str(), 0, nullptr, REG_OPTION_VOLATILE,
                            KEY_READ | KEY_SET_VALUE, nullptr, &key, &disposition) != ERROR_SUCCESS)
            return false;
        if (disposition == REG_CREATED_NEW_KEY) return true;
        RegCloseKey(key);
        key = nullptr;
        return false;
    }

    ~TestSettings()
    {
        if (key) {
            RegCloseKey(key);
            RegDeleteKeyW(HKEY_CURRENT_USER, path.c_str());
        }
    }
};

int run()
{
    using l4d::Window;
    TestSettings settings;
    if (!settings.create()) return 16;
    Window app(settings.path);
    HWND hwnd = app.create(GetModuleHandleW(nullptr));
    if (!hwnd) return 1;
    auto item = [hwnd](Window::Id id) { return GetDlgItem(hwnd, id); };
    auto field = [](HWND window, Window::Id id) {
        wchar_t buffer[256]{};
        GetDlgItemTextW(window, id, buffer, 256);
        return std::wstring(buffer);
    };
    auto text = [&](Window::Id id) { return field(hwnd, id); };
    const auto preferred = l4d::preferredIPv4();
    const std::wstring initial4(preferred.begin(), preferred.end());
    auto restored = [&](LPCWSTR host, int local, int remote) {
        Window reopened(settings.path);
        HWND other = reopened.create(GetModuleHandleW(nullptr));
        return other && field(other, Window::Server) == host &&
               field(other, Window::LocalPort) == std::to_wstring(local) &&
               field(other, Window::RemotePort) == std::to_wstring(remote) &&
               field(other, Window::Local4) == initial4 && field(other, Window::Local6) == L"自动" &&
               IsDlgButtonChecked(other, Window::LoopbackCommand) == BST_UNCHECKED &&
               bool(IsWindowEnabled(GetDlgItem(other, Window::Toggle))) == (*host != 0);
    };
    auto waitFor = [](auto ready, DWORD timeout) {
        const auto deadline = GetTickCount64() + timeout;
        while (!ready() && GetTickCount64() < deadline) {
            MSG message{};
            while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }
            MsgWaitForMultipleObjects(0, nullptr, FALSE, 10, QS_ALLINPUT);
        }
        return ready();
    };
    auto toggle = [&] {
        SendMessageW(item(Window::Toggle), BM_CLICK, 0, 0);
        return waitFor([&] { return IsWindowEnabled(item(Window::Toggle)); }, 4000);
    };
    HWND endpoint = item(Window::Endpoint);
    HWND option = item(Window::LoopbackCommand);
    auto optionVisible = [&] { return (GetWindowLongW(option, GWL_STYLE) & WS_VISIBLE) != 0; };
    auto selectAddress = [&](const std::wstring &ip) {
        HWND box = item(Window::Local4);
        auto index = SendMessageW(box, CB_FINDSTRINGEXACT, -1, reinterpret_cast<LPARAM>(ip.c_str()));
        if (index == CB_ERR || SendMessageW(box, CB_SETCURSEL, index, 0) != index) return false;
        SendMessageW(hwnd, WM_COMMAND, MAKEWPARAM(Window::Local4, CBN_SELCHANGE), reinterpret_cast<LPARAM>(box));
        return text(Window::Local4) == ip && optionVisible() == (ip == L"127.0.0.1");
    };
    auto click = [&] { SendMessageW(endpoint, WM_LBUTTONDBLCLK, MK_LBUTTON, MAKELPARAM(2, 2)); };
    auto visible = [&] { return (GetWindowLongW(endpoint, GWL_STYLE) & WS_VISIBLE) != 0; };

    if (!endpoint || visible() || !option || optionVisible() != (initial4 == L"127.0.0.1") ||
        IsDlgButtonChecked(hwnd, Window::LoopbackCommand) != BST_UNCHECKED ||
        IsWindowEnabled(item(Window::Toggle)) || IsWindowEnabled(item(Window::Copy)) ||
        text(Window::Local4) != initial4 || text(Window::Local6) != L"自动" ||
        text(Window::LocalPort) != L"33233" || text(Window::RemotePort) != L"50721")
        return 2;
#ifdef L4D2_DIAGNOSTICS
    const auto zeroStats = L"游戏发来 0  发往服务器 0  服务器回包 0  回传游戏 0  错误码 0";
    if (text(Window::Diagnostics) != zeroStats) return 23;
    auto waitForStats = [&](LPCWSTR expected) {
        return waitFor([&] { return text(Window::Diagnostics) == expected; }, 1800);
    };
#else
    if (item(Window::Diagnostics)) return 23;
#endif

    if (!selectAddress(L"127.0.0.1")) return 17;
    SetWindowTextW(item(Window::Server), L"::");
    if (!toggle() || visible() || !IsWindowEnabled(item(Window::Server)) || IsWindowEnabled(item(Window::Copy)))
        return 3;
    SetWindowTextW(item(Window::Server), L"  localhost  ");
    SetWindowTextW(item(Window::LocalPort), L"65536");
    if (!toggle() || visible() || text(Window::Status).find(L"65535") == std::wstring::npos) return 4;
    int port = 0;
    for (int attempt = 0; attempt < 2; ++attempt) {
        port = ntohs(localEndpoint(L"127.0.0.1").sin_port);
        SetWindowTextW(item(Window::LocalPort), std::to_wstring(port).c_str());
        if (!toggle() || !visible() || !IsWindowEnabled(item(Window::Copy)) ||
            IsWindowEnabled(item(Window::LocalPort)) || text(Window::Status) != L"转发中" ||
            text(Window::Command) != L"connect 127.0.0.1:" + std::to_wstring(port) ||
            text(Window::Endpoint) != L"localhost:50721") return 5;
        SendMessageW(endpoint, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(2, 2));
        SendMessageW(endpoint, WM_LBUTTONUP, 0, MAKELPARAM(2, 2));
        if (text(Window::Endpoint) != L"localhost:50721") return 6;
        SendMessageW(endpoint, WM_RBUTTONDBLCLK, MK_RBUTTON, MAKELPARAM(2, 2));
        if (text(Window::Endpoint) != L"localhost:50721") return 7;
        SendMessageW(item(Window::Status), WM_LBUTTONDBLCLK, MK_LBUTTON, MAKELPARAM(2, 2));
        if (text(Window::Endpoint) != L"localhost:50721") return 8;
        EnableWindow(endpoint, FALSE);
        click();
        EnableWindow(endpoint, TRUE);
        if (text(Window::Endpoint) != L"localhost:50721") return 9;
        click();
        if (text(Window::Endpoint) != L"[::1]:50721") return 10;
        click();
        if (text(Window::Endpoint) != L"localhost:50721") return 11;
        click();
        if (!toggle()) return 12;
        click();
        if (visible() || !text(Window::Endpoint).empty() || !text(Window::Command).empty() ||
            !IsWindowEnabled(item(Window::LocalPort)) || IsWindowEnabled(item(Window::Copy))) return 13;
    }
    SetWindowTextW(item(Window::RemotePort), L"27015");
    if (!toggle() || !visible() || !toggle() || !restored(L"localhost", port, 27015))
        return 18;
    SetWindowTextW(item(Window::Server), L"::");
    SetWindowTextW(item(Window::RemotePort), L"27016");
    if (!toggle() || visible() || !restored(L"localhost", port, 27015)) return 19;

    for (auto literal : {L"::1", L"[::1]"}) {
        SetWindowTextW(item(Window::Server), literal);
        if (!toggle() || text(Window::Endpoint) != L"已隐藏:27016" || text(Window::Server) != literal)
            return 14;
        click();
        if (text(Window::Endpoint) != L"[::1]:27016" || !toggle()) return 15;
        DWORD values = 0;
        if (RegQueryInfoKeyW(settings.key, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
                             &values, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS ||
            values != 2 || !restored(L"", port, 27016)) return 20;
    }
    const DWORD invalid = 65536, zero = 0;
    const wchar_t badHost[] = L"::1";
    RegSetValueExW(settings.key, L"Server", 0, REG_SZ, reinterpret_cast<const BYTE *>(badHost), sizeof(badHost));
    RegSetValueExW(settings.key, L"LocalPort", 0, REG_DWORD, reinterpret_cast<const BYTE *>(&invalid), sizeof(invalid));
    RegSetValueExW(settings.key, L"RemotePort", 0, REG_DWORD, reinterpret_cast<const BYTE *>(&zero), sizeof(zero));
    if (!restored(L"", 33233, 50721)) return 21;

    auto roundTrip = [&](const std::wstring &ip) {
        Udp server(AF_INET6), game(AF_INET);
        sockaddr_in6 remote{};
        remote.sin6_family = AF_INET6;
        remote.sin6_addr = in6addr_loopback;
        server.bindEphemeral(remote);
        const auto local = localEndpoint(ip);
        const auto portText = std::to_wstring(ntohs(local.sin_port));
        require(selectAddress(ip), "Incorrect loopback option visibility");
        require(IsDlgButtonChecked(hwnd, Window::LoopbackCommand) == BST_UNCHECKED, "Stale loopback option");
        SetWindowTextW(item(Window::Server), L"::1");
        SetWindowTextW(item(Window::RemotePort), std::to_wstring(ntohs(remote.sin6_port)).c_str());
        SetWindowTextW(item(Window::LocalPort), portText.c_str());
        const auto standard = L"connect " + ip + L":" + portText;
        require(toggle() && text(Window::Command) == standard, "Incorrect game command");
        if (ip == L"127.0.0.1") {
            const auto compatible = L"net_usesocketsforloopback 1; " + standard;
            SetWindowTextW(item(Window::Copy), L"已复制");
            SendMessageW(option, BM_CLICK, 0, 0);
            require(text(Window::Command) == compatible && text(Window::Copy) == L"复制(&C)",
                    "Loopback command or copy state not updated");
            SendMessageW(option, BM_CLICK, 0, 0);
            require(text(Window::Command) == standard, "Cannot restore standard command");
            SendMessageW(option, BM_CLICK, 0, 0);
            require(text(Window::Command) == compatible && text(Window::Endpoint).find(L"::1") == std::wstring::npos,
                    "Compatibility toggle changed private endpoint");
        }
#ifdef L4D2_DIAGNOSTICS
        require(text(Window::Diagnostics) == zeroStats, "Counters not reset on start");
#endif

        const char request[23] = "game\0request", reply[56] = "server\0reply";
        sockaddr_in6 peer{};
        transfer(game.fd, local, server.fd, peer, request);
        require(IN6_IS_ADDR_LOOPBACK(&peer.sin6_addr) && peer.sin6_port, "Wrong IPv6 sender");
#ifdef L4D2_DIAGNOSTICS
        require(waitForStats(L"游戏发来 1  发往服务器 1  服务器回包 0  回传游戏 0  错误码 0"),
                "Incorrect outbound counters");
#endif
        sockaddr_in source{};
        transfer(server.fd, peer, game.fd, source, reply);
        require(source.sin_addr.s_addr == local.sin_addr.s_addr && source.sin_port == local.sin_port,
                "Wrong IPv4 reply address or port");
#ifdef L4D2_DIAGNOSTICS
        require(waitForStats(L"游戏发来 1  发往服务器 1  服务器回包 1  回传游戏 1  错误码 0"),
                "Incorrect reply counters");
#endif
        require(toggle() && text(Window::Command).empty(), "Cannot stop forwarding");
        require(restored(L"", ntohs(local.sin_port), ntohs(remote.sin6_port)), "Unexpected persisted options");
#ifdef L4D2_DIAGNOSTICS
        require(text(Window::Diagnostics) == zeroStats, "Counters not reset on stop");
#endif
    };
    roundTrip(L"127.0.0.1");
    if (initial4 != L"127.0.0.1") roundTrip(initial4);
    std::cout << "Win32 window tests passed\n";
    return 0;
}

int main()
{
    try {
        return run();
    } catch (const std::exception &error) {
        std::cerr << "Win32 relay test: " << error.what() << '\n';
        return 22;
    }
}
