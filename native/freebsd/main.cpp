#include "Window.hpp"

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    app.setDesktopFileName("l4d2-helper");
    app.setApplicationDisplayName("L4D2 IPv6 联机助手");
    app.setWindowIcon(QIcon::fromTheme("l4d2-helper", QIcon(":/icons/256/l4d2-helper.png")));
    Window window;
    window.show();
    return app.exec();
}
