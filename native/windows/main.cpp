#include "Window.hpp"

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show)
{
    l4d::Window window;
    HWND hwnd = window.create(instance);
    if (!hwnd) {
        MessageBoxW(nullptr, L"无法创建联机助手窗口。", l4d::Window::title, MB_ICONERROR);
        return 1;
    }
    ShowWindow(hwnd, show);
    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(hwnd, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    return static_cast<int>(msg.wParam);
}
