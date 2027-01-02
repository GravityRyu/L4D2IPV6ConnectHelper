#pragma once

#include <winsock2.h>
#include <windows.h>
#include <commctrl.h>
#include "Relay.hpp"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <cwchar>
#include <future>

namespace l4d {

class Window {
public:
#ifdef L4D2_DIAGNOSTICS
    static constexpr auto title = L"L4D2 IPv6 联机助手（诊断版）";
    static constexpr int clientHeight = 286;
#else
    static constexpr auto title = L"L4D2 IPv6 联机助手";
    static constexpr int clientHeight = 254;
#endif
    enum Id { Server = 1001, RemotePort, Local4, LocalPort, Local6, Command, Copy, Status, Endpoint,
              Toggle, Diagnostics, LoopbackCommand };

    explicit Window(const std::wstring &path = L"Software\\L4D2Helper") : settingsPath(path) {}

    HWND create(HINSTANCE instance)
    {
        INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_STANDARD_CLASSES | ICC_WIN95_CLASSES};
        InitCommonControlsEx(&controls);
        WNDCLASSW wc{};
        wc.hInstance = instance;
        wc.lpszClassName = L"L4D2Helper";
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(101));
        wc.hbrBackground = GetSysColorBrush(COLOR_BTNFACE);
        wc.lpfnWndProc = procedure;
        if (!RegisterClassW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
            return nullptr;
        hwnd = CreateWindowExW(0, wc.lpszClassName, title, style, CW_USEDEFAULT, CW_USEDEFAULT,
                               560, clientHeight, nullptr, nullptr, instance, this);
        if (!hwnd) return nullptr;
        createControls();
        loadSettings();
        layout(GetDpiForWindow(hwnd), nullptr);
        return hwnd;
    }

    ~Window()
    {
        if (hwnd) DestroyWindow(hwnd);
        if (font) DeleteObject(font);
    }

private:
    static constexpr DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    enum { ServerLabel = 1100, RemoteLabel, Local4Label, PortLabel, Local6Label, CommandLabel, Divider };
    enum { StartupTimer = 1, CopyTimer, DiagnosticsTimer };
    HWND hwnd = nullptr, tooltip = nullptr;
    HFONT font = nullptr;
    UINT dpi = 96;
    std::unique_ptr<Relay> relay;
    std::future<std::unique_ptr<Relay>> startup;
    const std::wstring settingsPath;
    std::wstring hiddenEndpoint, portSuffix;
    bool revealed = false;
    int commandOffset = 0;

#ifdef L4D2_DIAGNOSTICS
    RelayStats displayed{};

    void updateDiagnostics(bool initial = false)
    {
        const auto s = relay ? relay->stats() : RelayStats{};
        if (!initial && s.gameIn == displayed.gameIn && s.serverOut == displayed.serverOut &&
            s.serverIn == displayed.serverIn && s.gameOut == displayed.gameOut &&
            s.lastError == displayed.lastError) return;

        displayed = s;
        const auto line = L"游戏发来 " + std::to_wstring(s.gameIn) +
                          L"  发往服务器 " + std::to_wstring(s.serverOut) +
                          L"  服务器回包 " + std::to_wstring(s.serverIn) +
                          L"  回传游戏 " + std::to_wstring(s.gameOut) +
                          L"  错误码 " + std::to_wstring(s.lastError);
        SetWindowTextW(item(Diagnostics), line.c_str());
    }
#endif

    HWND item(int id) const { return GetDlgItem(hwnd, id); }
    int px(int dip) const { return MulDiv(dip, dpi, 96); }

    static std::wstring wide(const std::string &text)
    {
        int n = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
        std::wstring result(n, L'\0');
        MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(), n);
        return result;
    }

    static std::string utf8(const std::wstring &text)
    {
        int n = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
        std::string result(n, '\0');
        WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(), n, nullptr, nullptr);
        return result;
    }

    std::wstring text(int id) const
    {
        std::wstring value(GetWindowTextLengthW(item(id)) + 1, L'\0');
        value.resize(GetWindowTextW(item(id), value.data(), static_cast<int>(value.size())));
        auto first = value.find_first_not_of(L" \r\n\t");
        if (first == std::wstring::npos) return {};
        return value.substr(first, value.find_last_not_of(L" \r\n\t") - first + 1);
    }

    static bool isDomain(const std::wstring &host)
    {
        if (host.empty() || host.size() > 254 || host.front() == L'.' ||
            host.find(L"..") != std::wstring::npos)
            return false;
        for (wchar_t c : host) {
            if ((c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') ||
                (c >= L'0' && c <= L'9') || c == L'.' || c == L'-' || c == L'_' || c >= 0xA0)
                continue;
            return false;
        }
        IN_ADDR address{};
        return InetPtonW(AF_INET, host.c_str(), &address) != 1;
    }

    void loadSettings()
    {
        auto loadPort = [&](Id id, LPCWSTR name) {
            DWORD value = 0, bytes = sizeof(value);
            if (RegGetValueW(HKEY_CURRENT_USER, settingsPath.c_str(), name, RRF_RT_REG_DWORD,
                             nullptr, &value, &bytes) == ERROR_SUCCESS && bytes == sizeof(value) &&
                value > 0 && value <= 65535)
                SetDlgItemInt(hwnd, id, value, FALSE);
        };
        loadPort(LocalPort, L"LocalPort");
        loadPort(RemotePort, L"RemotePort");
        wchar_t host[255]{};
        DWORD bytes = sizeof(host);
        if (RegGetValueW(HKEY_CURRENT_USER, settingsPath.c_str(), L"Server", RRF_RT_REG_SZ,
                         nullptr, host, &bytes) == ERROR_SUCCESS &&
            bytes == (std::wcslen(host) + 1) * sizeof(wchar_t) && isDomain(host))
            SetWindowTextW(item(Server), host);
    }

    void saveSettings()
    {
        const auto host = text(Server);
        const bool rememberHost = isDomain(host);
        const DWORD local = port(LocalPort), remote = port(RemotePort);
        HKEY key = nullptr;
        if (RegCreateKeyExW(HKEY_CURRENT_USER, settingsPath.c_str(), 0, nullptr, REG_OPTION_NON_VOLATILE,
                            KEY_SET_VALUE, nullptr, &key, nullptr) != ERROR_SUCCESS)
            return;
        if (rememberHost)
            RegSetValueExW(key, L"Server", 0, REG_SZ, reinterpret_cast<const BYTE *>(host.c_str()),
                           static_cast<DWORD>((host.size() + 1) * sizeof(wchar_t)));
        else
            RegDeleteValueW(key, L"Server");
        RegSetValueExW(key, L"LocalPort", 0, REG_DWORD, reinterpret_cast<const BYTE *>(&local), sizeof(local));
        RegSetValueExW(key, L"RemotePort", 0, REG_DWORD, reinterpret_cast<const BYTE *>(&remote), sizeof(remote));
        RegCloseKey(key);
    }

    void createControls()
    {
        auto add = [&](int id, LPCWSTR type, LPCWSTR caption, DWORD flags, DWORD ex = 0) {
            return CreateWindowExW(ex, type, caption, WS_CHILD | WS_VISIBLE | flags, 0, 0, 0, 0,
                                   hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                                   GetModuleHandleW(nullptr), nullptr);
        };
        constexpr DWORD label = SS_RIGHT | SS_CENTERIMAGE;
        constexpr DWORD edit = WS_TABSTOP | ES_AUTOHSCROLL;
        constexpr DWORD combo = WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST;
        add(ServerLabel, L"STATIC", L"服务器(&S)", label);
        add(Server, L"EDIT", L"", edit, WS_EX_CLIENTEDGE);
        SendMessageW(item(Server), EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(L"域名或 IPv6 地址"));
        add(RemoteLabel, L"STATIC", L"远程端口(&R)", label);
        add(RemotePort, L"EDIT", std::to_wstring(defaultRemotePort).c_str(), edit | ES_NUMBER, WS_EX_CLIENTEDGE);
        add(Local4Label, L"STATIC", L"本地 IPv4(&4)", label);
        add(Local4, L"COMBOBOX", L"", combo);
        add(PortLabel, L"STATIC", L"本地端口(&P)", label);
        add(LocalPort, L"EDIT", std::to_wstring(defaultLocalPort).c_str(), edit | ES_NUMBER, WS_EX_CLIENTEDGE);
        add(Local6Label, L"STATIC", L"本地 IPv6(&6)", label);
        add(Local6, L"COMBOBOX", L"", combo);
        for (Id id : {Local4, Local6}) {
            HWND box = item(id);
            const auto *initial = id == Local4 ? L"127.0.0.1" : L"自动";
            SendMessageW(box, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(initial));
            for (const auto &address : localAddresses(id == Local4 ? AF_INET : AF_INET6)) {
                auto entry = wide(address);
                if (entry != initial)
                    SendMessageW(box, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(entry.c_str()));
            }
            LRESULT index = 0;
            if (id == Local4) {
                const auto preferred = wide(preferredIPv4());
                index = SendMessageW(box, CB_FINDSTRINGEXACT, -1, reinterpret_cast<LPARAM>(preferred.c_str()));
            }
            SendMessageW(box, CB_SETCURSEL, index == CB_ERR ? 0 : index, 0);
        }
        add(Divider, L"STATIC", L"", SS_ETCHEDHORZ);
        add(LoopbackCommand, L"BUTTON", L"使用回环兼容指令（实验性）", WS_TABSTOP | BS_AUTOCHECKBOX);
        updateLoopbackOption();
        add(CommandLabel, L"STATIC", L"游戏指令(&G)", label);
        add(Command, L"EDIT", L"", edit | ES_READONLY, WS_EX_CLIENTEDGE);
        SendMessageW(item(Command), EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(L"启动转发后生成"));
        add(Copy, L"BUTTON", L"复制(&C)", WS_TABSTOP | WS_DISABLED);
        add(Status, L"STATIC", L"未启动", SS_CENTERIMAGE | SS_NOPREFIX | SS_ENDELLIPSIS);
        add(Endpoint, L"STATIC", L"", SS_CENTERIMAGE | SS_NOPREFIX | SS_NOTIFY | SS_ENDELLIPSIS);
        ShowWindow(item(Endpoint), SW_HIDE);
        SetWindowSubclass(item(Endpoint), endpointProc, 1, reinterpret_cast<DWORD_PTR>(this));
        tooltip = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr, WS_POPUP | TTS_ALWAYSTIP,
                                 0, 0, 0, 0, hwnd, nullptr, GetModuleHandleW(nullptr), nullptr);
        endpointTip(TTM_ADDTOOLW, L"双击显示 IPv6 地址");
        add(Toggle, L"BUTTON", L"启动转发(&T)", WS_TABSTOP | WS_DISABLED | BS_DEFPUSHBUTTON);
#ifdef L4D2_DIAGNOSTICS
        add(Diagnostics, L"STATIC", L"", SS_CENTERIMAGE | SS_NOPREFIX | SS_ENDELLIPSIS);
        updateDiagnostics(true);
#endif
    }

    void updateLoopbackOption()
    {
        HWND box = item(Local4);
        // CBN_SELCHANGE may be sent before Windows updates the combo box's displayed text.
        const auto loopback = SendMessageW(box, CB_FINDSTRINGEXACT, -1, reinterpret_cast<LPARAM>(L"127.0.0.1"));
        const bool selected = loopback != CB_ERR && SendMessageW(box, CB_GETCURSEL, 0, 0) == loopback;
        if (!selected) CheckDlgButton(hwnd, LoopbackCommand, BST_UNCHECKED);
        ShowWindow(item(LoopbackCommand), selected ? SW_SHOWNA : SW_HIDE);
        const int offset = selected ? 28 : 0;
        if (commandOffset == offset) return;
        commandOffset = offset;
        if (font) {
            RECT current{};
            GetWindowRect(hwnd, &current);
            layout(dpi, &current);
        }
    }

    void updateCommand()
    {
        std::wstring value = relay ? wide(relay->command()) : L"";
        if (value.rfind(L"connect 127.0.0.1:", 0) == 0 &&
            IsDlgButtonChecked(hwnd, LoopbackCommand) == BST_CHECKED)
            value.insert(0, L"net_usesocketsforloopback 1; ");
        SetWindowTextW(item(Command), value.c_str());
        KillTimer(hwnd, CopyTimer);
        SetWindowTextW(item(Copy), L"复制(&C)");
    }

    void layout(UINT newDpi, const RECT *suggested)
    {
        dpi = newDpi;
        NONCLIENTMETRICSW metrics{sizeof(metrics)};
        SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0, dpi);
        HFONT old = font;
        font = CreateFontIndirectW(&metrics.lfMessageFont);
        for (HWND child = GetWindow(hwnd, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT))
            SendMessageW(child, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
        if (old) DeleteObject(old);

        RECT bounds{0, 0, px(580), px(clientHeight + commandOffset)};
        AdjustWindowRectExForDpi(&bounds, style, FALSE, 0, dpi);
        int w = bounds.right - bounds.left, h = bounds.bottom - bounds.top;
        MONITORINFO monitor{sizeof(monitor)};
        GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &monitor);
        const auto &area = monitor.rcWork;
        int x = suggested ? suggested->left : area.left + (area.right - area.left - w) / 2;
        int y = suggested ? suggested->top : area.top + (area.bottom - area.top - h) / 2;
        SetWindowPos(hwnd, nullptr, x, y, w, h, SWP_NOZORDER | SWP_NOACTIVATE);

        auto place = [&](int id, int left, int top, int width, int height = 26) {
            MoveWindow(item(id), px(left), px(top), px(width), px(height), TRUE);
        };
        place(ServerLabel, 16, 20, 82);   place(Server, 108, 20, 254);
        place(RemoteLabel, 372, 20, 82);  place(RemotePort, 464, 20, 96);
        place(Local4Label, 16, 60, 82);   place(Local4, 108, 60, 254, 260);
        place(PortLabel, 372, 60, 82);    place(LocalPort, 464, 60, 96);
        place(Local6Label, 16, 100, 82);  place(Local6, 108, 100, 452, 260);
        place(Divider, 20, 144, 540, 2);
        place(CommandLabel, 16, 162, 82);
        place(LoopbackCommand, 108, 162, 346);
        // Give the longer command the full row below its label and checkbox.
        const int commandLeft = commandOffset ? 20 : 108;
        place(Command, commandLeft, 162 + commandOffset, 454 - commandLeft);
        place(Copy, 464, 160 + commandOffset, 96, 30);
        place(Toggle, 464, 204 + commandOffset, 96, 30);
#ifdef L4D2_DIAGNOSTICS
        place(Diagnostics, 20, 240 + commandOffset, 540, 26);
#endif
        for (Id id : {Local4, Local6}) SendMessageW(item(id), CB_SETITEMHEIGHT, -1, px(20));
        for (Id id : {Server, RemotePort, LocalPort, Command})
            SendMessageW(item(id), EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(px(5), px(5)));
        positionStatus();
    }

    void positionStatus()
    {
        MoveWindow(item(Status), px(20), px(204 + commandOffset), px(relay ? 46 : 434), px(30), TRUE);
        if (!relay) return;
        HDC dc = GetDC(hwnd);
        auto old = SelectObject(dc, font);
        SIZE size{};
        auto value = text(Endpoint);
        GetTextExtentPoint32W(dc, value.c_str(), static_cast<int>(value.size()), &size);
        SelectObject(dc, old);
        ReleaseDC(hwnd, dc);
        int height = size.cy;
        int width = std::min<int>(size.cx + 1, px(382));
        MoveWindow(item(Endpoint), px(72), px(219 + commandOffset) - height / 2, width, height, TRUE);
    }

    void endpointTip(UINT message, LPCWSTR hint)
    {
        TOOLINFOW info{sizeof(info)};
        info.hwnd = hwnd;
        info.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
        info.uId = reinterpret_cast<UINT_PTR>(item(Endpoint));
        info.lpszText = const_cast<LPWSTR>(hint);
        SendMessageW(tooltip, message, 0, reinterpret_cast<LPARAM>(&info));
    }

    void showEndpoint(bool reveal)
    {
        revealed = reveal;
        std::wstring host = reveal ? L"[" + wide(relay->remoteAddress()) + L"]" : hiddenEndpoint;
        SetWindowTextW(item(Endpoint), (host + portSuffix).c_str());
        endpointTip(TTM_UPDATETIPTEXTW, reveal ? L"双击隐藏 IPv6 地址" : L"双击显示 IPv6 地址");
        positionStatus();
        ShowWindow(item(Endpoint), SW_SHOWNA);
    }

    static LRESULT CALLBACK endpointProc(HWND field, UINT msg, WPARAM wp, LPARAM lp,
                                         UINT_PTR, DWORD_PTR data)
    {
        auto &self = *reinterpret_cast<Window *>(data);
        if (msg == WM_SETCURSOR) {
            SetCursor(LoadCursorW(nullptr, IDC_HAND));
            return TRUE;
        }
        if (msg == WM_LBUTTONDBLCLK) {
            RECT bounds{};
            GetClientRect(field, &bounds);
            POINT point{static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp))};
            if (self.relay && IsWindowEnabled(field) && (GetWindowLongW(field, GWL_STYLE) & WS_VISIBLE)
                && PtInRect(&bounds, point))
                self.showEndpoint(!self.revealed);
            return 0;
        }
        return DefSubclassProc(field, msg, wp, lp);
    }

    int port(Id id) const
    {
        auto value = text(id);
        if (value.empty() || value.size() > 5 || value.find_first_not_of(L"0123456789") != std::wstring::npos)
            return 0;
        int number = std::stoi(value);
        return number <= 65535 ? number : 0;
    }

    void setEditing(bool enabled)
    {
        for (Id id : {Server, RemotePort, Local4, LocalPort, Local6}) EnableWindow(item(id), enabled);
    }

    void idle(LPCWSTR message)
    {
#ifdef L4D2_DIAGNOSTICS
        KillTimer(hwnd, DiagnosticsTimer);
        updateDiagnostics();
#endif
        ShowWindow(item(Endpoint), SW_HIDE);
        SetWindowTextW(item(Endpoint), L"");
        endpointTip(TTM_UPDATETIPTEXTW, L"");
        updateCommand();
        EnableWindow(item(Copy), FALSE);
        SetWindowTextW(item(Toggle), L"启动转发(&T)");
        EnableWindow(item(Toggle), !text(Server).empty());
        setEditing(true);
        positionStatus();
        SetWindowTextW(item(Status), message);
    }

    void toggle()
    {
        if (relay) {
            relay.reset();
            idle(L"已停止");
            return;
        }
        updateLoopbackOption();
        Config config;
        auto host = text(Server);
        config.server = utf8(host);
        config.localPort = port(LocalPort);
        config.remotePort = port(RemotePort);
        if (!config.localPort || !config.remotePort) {
            SetWindowTextW(item(Status), L"端口必须是 1 到 65535 的整数");
            SetFocus(item(config.localPort ? RemotePort : LocalPort));
            return;
        }
        config.local4 = utf8(text(Local4));
        if (SendMessageW(item(Local6), CB_GETCURSEL, 0, 0) > 0) config.local6 = utf8(text(Local6));
        hiddenEndpoint = host.find(L':') == std::wstring::npos ? host : L"已隐藏";
        portSuffix = L":" + std::to_wstring(config.remotePort);
        setEditing(false);
        EnableWindow(item(Toggle), FALSE);
        SetWindowTextW(item(Status), L"正在启动…");
        // Only the UI thread accesses HWNDs. A pending DNS lookup can safely outlive WM_DESTROY.
        if (!SetTimer(hwnd, StartupTimer, 40, nullptr)) return idle(L"无法启动，请重试");
        try {
            startup = std::async(std::launch::async, [config] { return std::make_unique<Relay>(config); });
        } catch (const std::exception &) {
            KillTimer(hwnd, StartupTimer);
            idle(L"无法启动转发线程，请重试");
        }
    }

    void pollStartup()
    {
        if (!startup.valid() || startup.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
            return;
        KillTimer(hwnd, StartupTimer);
        try {
            relay = startup.get();
        } catch (const std::exception &error) {
            return idle(wide(error.what()).c_str());
        }
        saveSettings();
        updateCommand();
        EnableWindow(item(Copy), TRUE);
        SetWindowTextW(item(Status), L"转发中");
        SetWindowTextW(item(Toggle), L"停止转发(&T)");
        EnableWindow(item(Toggle), TRUE);
        showEndpoint(false);
#ifdef L4D2_DIAGNOSTICS
        SetTimer(hwnd, DiagnosticsTimer, 500, nullptr);
#endif
        SetFocus(item(Copy));
    }

    bool copyCommand()
    {
        auto value = text(Command);
        auto bytes = (value.size() + 1) * sizeof(wchar_t);
        HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes);
        if (!memory) return false;
        if (auto data = GlobalLock(memory)) {
            std::memcpy(data, value.c_str(), bytes);
            GlobalUnlock(memory);
            if (OpenClipboard(hwnd)) {
                bool copied = EmptyClipboard() && SetClipboardData(CF_UNICODETEXT, memory);
                CloseClipboard();
                if (copied) return true;
            }
        }
        GlobalFree(memory);
        return false;
    }

    static LRESULT CALLBACK procedure(HWND window, UINT msg, WPARAM wp, LPARAM lp)
    {
        if (msg == WM_NCCREATE) {
            auto *self = static_cast<Window *>(reinterpret_cast<CREATESTRUCTW *>(lp)->lpCreateParams);
            SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
            self->hwnd = window;
        }
        auto *self = reinterpret_cast<Window *>(GetWindowLongPtrW(window, GWLP_USERDATA));
        if (!self) return DefWindowProcW(window, msg, wp, lp);
        switch (msg) {
        case WM_COMMAND:
            if (LOWORD(wp) == Server && HIWORD(wp) == EN_CHANGE)
                EnableWindow(self->item(Toggle), !self->text(Server).empty() && !self->startup.valid());
            if (LOWORD(wp) == Local4 && HIWORD(wp) == CBN_SELCHANGE)
                self->updateLoopbackOption();
            if (LOWORD(wp) == LoopbackCommand && HIWORD(wp) == BN_CLICKED)
                self->updateCommand();
            if (HIWORD(wp) == BN_CLICKED && LOWORD(wp) == Toggle && IsWindowEnabled(self->item(Toggle)))
                self->toggle();
            if (HIWORD(wp) == BN_CLICKED && LOWORD(wp) == Copy && self->relay) {
                SetWindowTextW(self->item(Copy), self->copyCommand() ? L"已复制" : L"复制失败");
                SetTimer(window, CopyTimer, 1500, nullptr);
            }
            return 0;
        case DM_GETDEFID:
            return MAKELONG(Toggle, DC_HASDEFID);
        case WM_TIMER:
            if (wp == StartupTimer) self->pollStartup();
#ifdef L4D2_DIAGNOSTICS
            if (wp == DiagnosticsTimer && self->relay) self->updateDiagnostics();
#endif
            if (wp == CopyTimer) {
                KillTimer(window, CopyTimer);
                SetWindowTextW(self->item(Copy), L"复制(&C)");
            }
            return 0;
        case WM_DPICHANGED:
            self->layout(HIWORD(wp), reinterpret_cast<const RECT *>(lp));
            return 0;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
        case WM_NCDESTROY:
            self->hwnd = nullptr;
            SetWindowLongPtrW(window, GWLP_USERDATA, 0);
            break;
        }
        return DefWindowProcW(window, msg, wp, lp);
    }
};

} // namespace l4d
