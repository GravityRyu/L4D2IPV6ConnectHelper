#include "Window.hpp"

#include <QElapsedTimer>
#include <QPixmap>
#include <QThread>
#include <iostream>

int main(int argc, char **argv)
{
    // Never replace the user's clipboard when running the test directly.
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);
    if (QIcon(":/icons/256/l4d2-helper.png").pixmap(32).isNull()) {
        std::cerr << "Cannot load the embedded application icon\n";
        return 6;
    }
    Window window;
    window.show();
    app.processEvents();
    auto *server = window.findChild<QLineEdit *>("server");
    auto *port = window.findChild<QSpinBox *>("localPort");
    auto *command = window.findChild<QLineEdit *>("command");
    auto *copy = window.findChild<QPushButton *>("copy");
    auto *toggle = window.findChild<QPushButton *>("toggle");
    auto *status = window.findChild<QLabel *>("status");
    if (!server || !port || !command || !copy || !toggle || !status ||
        toggle->isEnabled() || copy->isEnabled() || port->value() != 33233)
        return 1;

    auto start = [&] {
        toggle->click();
        QElapsedTimer timer;
        timer.start();
        while (!toggle->isEnabled() && timer.elapsed() < 3000) {
            app.processEvents();
            QThread::msleep(5);
        }
        std::cout << status->text().toStdString() << '\n';
        return toggle->isEnabled();
    };

    server->setText("::");
    if (!start() || copy->isEnabled() || !server->isEnabled() || !command->text().isEmpty())
        return 2;
    server->setText("::1");
    for (int number : {33233, 33234}) {
        port->setValue(number);
        const auto expected = QString("connect 127.0.0.1:%1").arg(number);
        if (!start() || !copy->isEnabled() || port->isEnabled() ||
            command->text() != expected || !status->text().contains("::1"))
            return 3;
        copy->click();
        if (QApplication::clipboard()->text() != expected)
            return 4;
        toggle->click();
        if (!port->isEnabled() || copy->isEnabled() || !command->text().isEmpty())
            return 5;
    }
    return 0;
}
