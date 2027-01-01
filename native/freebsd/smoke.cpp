#include "Window.hpp"

#include <QElapsedTimer>
#include <QPixmap>
#include <QThread>
#include <iostream>

static void click(QWidget *widget, QEvent::Type type = QEvent::MouseButtonDblClick,
                  Qt::MouseButton button = Qt::LeftButton)
{
    const QPoint point = widget->rect().center();
    QMouseEvent event(type, point, widget->mapToGlobal(point), button, button, Qt::NoModifier);
    QApplication::sendEvent(widget, &event);
    QMouseEvent release(QEvent::MouseButtonRelease, point, widget->mapToGlobal(point),
                        button, Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(widget, &release);
    QApplication::processEvents();
}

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
    auto *endpoint = window.findChild<QLabel *>("endpoint");
    if (!server || !port || !command || !copy || !toggle || !status || !endpoint ||
        endpoint->isVisible() || !endpoint->text().isEmpty() ||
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
        app.processEvents();
        std::cout << status->text().toStdString() << '\n';
        return toggle->isEnabled();
    };

    server->setText("::");
    if (!start() || copy->isEnabled() || !server->isEnabled() || !command->text().isEmpty() ||
        endpoint->isVisible())
        return 2;
    server->setText("  localhost  ");
    for (int number : {33233, 33234}) {
        port->setValue(number);
        const auto expected = QString("connect 127.0.0.1:%1").arg(number);
        if (!start() || !copy->isEnabled() || port->isEnabled() ||
            command->text() != expected || status->text() != "转发中" || !endpoint->isVisible() ||
            endpoint->text() != "localhost:50721" || endpoint->toolTip() != "双击显示 IPv6 地址" ||
            endpoint->textInteractionFlags() != Qt::NoTextInteraction)
            return 3;
        copy->click();
        click(endpoint, QEvent::MouseButtonPress);
        click(endpoint, QEvent::MouseButtonDblClick, Qt::RightButton);
        click(status);
        click(&window);
        endpoint->setEnabled(false);
        click(endpoint);
        endpoint->setEnabled(true);
        if (endpoint->text() != "localhost:50721")
            return 7;
        click(endpoint);
        if (endpoint->text() != "[::1]:50721" || endpoint->toolTip() != "双击隐藏 IPv6 地址")
            return 8;
        click(endpoint);
        if (endpoint->text() != "localhost:50721" || endpoint->toolTip() != "双击显示 IPv6 地址" ||
            endpoint->accessibleName().contains("::1") || endpoint->accessibleDescription().contains("::1"))
            return 9;
        if (QApplication::clipboard()->text() != expected || command->text() != expected)
            return 4;
        click(endpoint);
        toggle->click();
        click(endpoint);
        if (!port->isEnabled() || copy->isEnabled() || !command->text().isEmpty() ||
            endpoint->isVisible() || !endpoint->text().isEmpty() || !endpoint->toolTip().isEmpty())
            return 5;
    }
    for (const char *literal : {"::1", "[::1]"}) {
        server->setText(literal);
        if (!start() || endpoint->text() != "已隐藏:50721" || server->text() != literal)
            return 10;
        click(endpoint);
        if (endpoint->text() != "[::1]:50721")
            return 11;
        toggle->click();
    }
    return 0;
}
