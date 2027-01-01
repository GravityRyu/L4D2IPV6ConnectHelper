#include "Window.hpp"

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    app.setDesktopFileName("l4d2-helper");
    app.setApplicationDisplayName("L4D2 IPv6 联机助手");
    app.setWindowIcon(QIcon::fromTheme("network-server"));
    Window window;
    window.show();
    return app.exec();
}
