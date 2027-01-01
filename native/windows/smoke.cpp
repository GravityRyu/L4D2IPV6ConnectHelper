#include "Window.hpp"

#include <iostream>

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

int main()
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
               bool(IsWindowEnabled(GetDlgItem(other, Window::Toggle))) == (*host != 0);
    };
    auto toggle = [&] {
        SendMessageW(item(Window::Toggle), BM_CLICK, 0, 0);
        auto deadline = GetTickCount64() + 4000;
        while (!IsWindowEnabled(item(Window::Toggle)) && GetTickCount64() < deadline) {
            MSG message{};
            while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }
            MsgWaitForMultipleObjects(0, nullptr, FALSE, 10, QS_ALLINPUT);
        }
        return IsWindowEnabled(item(Window::Toggle));
    };
    HWND endpoint = item(Window::Endpoint);
    auto click = [&] { SendMessageW(endpoint, WM_LBUTTONDBLCLK, MK_LBUTTON, MAKELPARAM(2, 2)); };
    auto visible = [&] { return (GetWindowLongW(endpoint, GWL_STYLE) & WS_VISIBLE) != 0; };

    if (!endpoint || visible() || IsWindowEnabled(item(Window::Toggle)) || IsWindowEnabled(item(Window::Copy)) ||
        text(Window::Local4) != initial4 || text(Window::Local6) != L"自动" ||
        text(Window::LocalPort) != L"33233" || text(Window::RemotePort) != L"50721")
        return 2;

    SendMessageW(item(Window::Local4), CB_SELECTSTRING, -1, reinterpret_cast<LPARAM>(L"127.0.0.1"));
    if (text(Window::Local4) != L"127.0.0.1") return 17;
    SetWindowTextW(item(Window::Server), L"::");
    if (!toggle() || visible() || !IsWindowEnabled(item(Window::Server)) || IsWindowEnabled(item(Window::Copy)))
        return 3;
    SetWindowTextW(item(Window::Server), L"  localhost  ");
    SetWindowTextW(item(Window::LocalPort), L"65536");
    if (!toggle() || visible() || text(Window::Status).find(L"65535") == std::wstring::npos) return 4;
    for (int port : {33233, 33234}) {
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
    if (!toggle() || !visible() || !toggle() || !restored(L"localhost", 33234, 27015))
        return 18;
    SetWindowTextW(item(Window::Server), L"::");
    SetWindowTextW(item(Window::RemotePort), L"27016");
    if (!toggle() || visible() || !restored(L"localhost", 33234, 27015)) return 19;

    for (auto literal : {L"::1", L"[::1]"}) {
        SetWindowTextW(item(Window::Server), literal);
        if (!toggle() || text(Window::Endpoint) != L"已隐藏:27016" || text(Window::Server) != literal)
            return 14;
        click();
        if (text(Window::Endpoint) != L"[::1]:27016" || !toggle()) return 15;
        DWORD values = 0;
        if (RegQueryInfoKeyW(settings.key, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
                             &values, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS ||
            values != 2 || !restored(L"", 33234, 27016)) return 20;
    }
    const DWORD invalid = 65536, zero = 0;
    const wchar_t badHost[] = L"::1";
    RegSetValueExW(settings.key, L"Server", 0, REG_SZ, reinterpret_cast<const BYTE *>(badHost), sizeof(badHost));
    RegSetValueExW(settings.key, L"LocalPort", 0, REG_DWORD, reinterpret_cast<const BYTE *>(&invalid), sizeof(invalid));
    RegSetValueExW(settings.key, L"RemotePort", 0, REG_DWORD, reinterpret_cast<const BYTE *>(&zero), sizeof(zero));
    if (!restored(L"", 33233, 50721)) return 21;
    std::cout << "Win32 window tests passed\n";
    return 0;
}
