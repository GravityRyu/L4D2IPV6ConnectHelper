#include "Window.hpp"

#include <QElapsedTimer>
#include <QPixmap>
#include <QTemporaryDir>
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
    QTemporaryDir temporary;
    if (!temporary.isValid()) return 12;
    qputenv("XDG_CONFIG_HOME", temporary.path().toUtf8());
    QSettings::setPath(QSettings::NativeFormat, QSettings::UserScope, temporary.path());
    QApplication app(argc, argv);
    QSettings saved("cyanreco", "L4D2Helper");
    saved.setFallbacksEnabled(false);
    if (!saved.fileName().startsWith(temporary.path() + "/")) return 12;
    if (QIcon(":/icons/256/l4d2-helper.png").pixmap(32).isNull()) {
        std::cerr << "Cannot load the embedded application icon\n";
        return 6;
    }
    Window window;
    window.show();
    app.processEvents();
    auto *server = window.findChild<QLineEdit *>("server");
    auto *port = window.findChild<QSpinBox *>("localPort");
    auto *remote = window.findChild<QSpinBox *>("remotePort");
    auto *local4 = window.findChild<QComboBox *>("local4");
    auto *local6 = window.findChild<QComboBox *>("local6");
    auto *command = window.findChild<QLineEdit *>("command");
    auto *copy = window.findChild<QPushButton *>("copy");
    auto *toggle = window.findChild<QPushButton *>("toggle");
    auto *status = window.findChild<QLabel *>("status");
    auto *endpoint = window.findChild<QLabel *>("endpoint");
    const auto preferred = QString::fromStdString(l4d::preferredIPv4());
    if (!server || !port || !remote || !local4 || !local6 || !command || !copy || !toggle || !status || !endpoint ||
        endpoint->isVisible() || !endpoint->text().isEmpty() ||
        !server->text().isEmpty() || remote->value() != 50721 ||
        local4->currentText() != preferred || local6->currentText() != "自动" ||
        toggle->isEnabled() || copy->isEnabled() || port->value() != 33233)
        return 1;
    local4->setCurrentText("127.0.0.1");
    if (local4->currentData().toString() != "127.0.0.1") return 13;

    auto restored = [&](const QString &host, int remotePort, int localPort) {
        Window next;
        return next.findChild<QLineEdit *>("server")->text() == host &&
               next.findChild<QSpinBox *>("remotePort")->value() == remotePort &&
               next.findChild<QSpinBox *>("localPort")->value() == localPort &&
               next.findChild<QComboBox *>("local4")->currentText() == preferred;
    };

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

    server->setText("  localhost  ");
    port->setValue(43234);
    remote->setValue(50723);
    if (!start() || !copy->isEnabled()) return 14;
    toggle->click();
    if (!restored("localhost", 50723, 43234)) return 15;

    server->setText("::");
    port->setValue(43235);
    remote->setValue(50724);
    if (!start() || copy->isEnabled() || !server->isEnabled() || !command->text().isEmpty() ||
        endpoint->isVisible() || !restored("localhost", 50723, 43234))
        return 2;
    server->setText("  localhost  ");
    remote->setValue(50721);
    for (int number : {43233, 43234}) {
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
        saved.sync();
        if (saved.allKeys().size() != 3 || !restored("localhost", 50721, number)) return 16;
    }
    for (const char *literal : {"::1", "[::1]"}) {
        port->setValue(43235);
        remote->setValue(50722);
        server->setText(literal);
        if (!start() || endpoint->text() != "已隐藏:50722" || server->text() != literal)
            return 10;
        click(endpoint);
        if (endpoint->text() != "[::1]:50722")
            return 11;
        toggle->click();
        saved.sync();
        if (saved.contains("serverDomain") || saved.allKeys().size() != 2 || !restored("", 50722, 43235))
            return 17;
    }
    saved.setValue("serverDomain", "[::1]");
    saved.setValue("remotePort", 65536);
    saved.setValue("localPort", "12abc");
    saved.sync();
    if (!restored("", 50721, 33233)) return 18;
    return 0;
}
