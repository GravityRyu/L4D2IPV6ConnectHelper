#include "Window.hpp"

#include <iostream>

int main()
{
    using l4d::Window;
    Window app;
    HWND hwnd = app.create(GetModuleHandleW(nullptr));
    if (!hwnd) return 1;
    auto item = [hwnd](Window::Id id) { return GetDlgItem(hwnd, id); };
    auto text = [hwnd](Window::Id id) {
        wchar_t buffer[256]{};
        GetDlgItemTextW(hwnd, id, buffer, 256);
        return std::wstring(buffer);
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
        text(Window::Local4) != L"127.0.0.1" || text(Window::Local6) != L"自动" ||
        text(Window::LocalPort) != L"33233" || text(Window::RemotePort) != L"50721")
        return 2;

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
    for (auto literal : {L"::1", L"[::1]"}) {
        SetWindowTextW(item(Window::Server), literal);
        if (!toggle() || text(Window::Endpoint) != L"已隐藏:50721" || text(Window::Server) != literal)
            return 14;
        click();
        if (text(Window::Endpoint) != L"[::1]:50721" || !toggle()) return 15;
    }
    std::cout << "Win32 window tests passed\n";
    return 0;
}
