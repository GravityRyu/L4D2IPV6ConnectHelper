#pragma once

#include "Relay.hpp"

#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QFontDatabase>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPushButton>
#include <QRegularExpression>
#include <QSettings>
#include <QSpinBox>
#include <QThreadPool>
#include <QTimer>

#include <exception>
#include <memory>

class Window final : public QWidget {
    QSettings settings{"cyanreco", "L4D2Helper"};
    QLineEdit *server = new QLineEdit;
    QSpinBox *remotePort = new QSpinBox;
    QComboBox *local4 = new QComboBox;
    QSpinBox *localPort = new QSpinBox;
    QComboBox *local6 = new QComboBox;
    QLineEdit *command = new QLineEdit;
    QPushButton *copy = new QPushButton(QIcon::fromTheme("edit-copy"), "复制");
    QLabel *status = new QLabel;
    QLabel *endpoint = new QLabel;
    bool addressVisible = false;
    QPushButton *toggle = new QPushButton;
    std::shared_ptr<l4d::Relay> relay;
    QThreadPool startup;

    static QLabel *label(const QString &text, QWidget *field)
    {
        auto *title = new QLabel(text);
        title->setBuddy(field);
        return title;
    }

    static void addAddresses(QComboBox *field, int family)
    {
        for (const auto &ip : l4d::localAddresses(family)) {
            const QString address = QString::fromStdString(ip);
            if (field->findData(address) == -1)
                field->addItem(address, address);
        }
    }

    static QString domain(const QString &value)
    {
        // Only a hostname may persist, never a literal or the result of a DNS lookup.
        static const QRegularExpression host(
            R"(\A(?![0-9.]+\z)[\p{L}\p{N}_-]{1,63}(?:\.[\p{L}\p{N}_-]{1,63})*\.?\z)");
        return value.size() <= 254 && host.match(value).hasMatch() ? value : QString();
    }

    int savedPort(const QString &key, int fallback) const
    {
        const QString text = settings.value(key).toString();
        const int n = text.toInt();
        return n > 0 && n <= 65535 && QString::number(n) == text ? n : fallback;
    }

    void saveConnection()
    {
        const QString host = domain(server->text().trimmed());
        if (host.isEmpty())
            settings.remove("serverDomain");
        else
            settings.setValue("serverDomain", host);
        settings.setValue("remotePort", remotePort->value());
        settings.setValue("localPort", localPort->value());
        settings.sync();
    }

    void updateActions()
    {
        toggle->setEnabled(relay || !server->text().trimmed().isEmpty());
        toggle->setText(relay ? "停止转发" : "启动转发");
        toggle->setIcon(QIcon::fromTheme(relay ? "media-playback-stop" : "media-playback-start"));
        copy->setEnabled(bool(relay));
        copy->setText("复制");
    }

    void setEditing(bool enabled)
    {
        server->setEnabled(enabled);
        remotePort->setEnabled(enabled);
        local4->setEnabled(enabled);
        localPort->setEnabled(enabled);
        local6->setEnabled(enabled);
    }

    void showAddress(bool reveal)
    {
        addressVisible = reveal;
        if (!relay) {
            endpoint->hide();
            endpoint->clear();
            endpoint->setToolTip({});
            return;
        }

        QString host = server->text().trimmed();
        if (reveal)
            host = "[" + QString::fromStdString(relay->remoteAddress()) + "]";
        else if (host.contains(':'))
            host = "已隐藏";
        endpoint->setText(host + ":" + QString::number(remotePort->value()));
        endpoint->setToolTip(reveal ? "双击隐藏 IPv6 地址" : "双击显示 IPv6 地址");
        endpoint->show();
    }

    bool eventFilter(QObject *object, QEvent *event) override
    {
        if (object == endpoint && event->type() == QEvent::MouseButtonDblClick &&
            relay && endpoint->isVisible() && endpoint->isEnabled()) {
            auto *mouse = static_cast<QMouseEvent *>(event);
            if (mouse->button() == Qt::LeftButton &&
                endpoint->contentsRect().contains(mouse->position().toPoint())) {
                showAddress(!addressVisible);
                return true;
            }
        }
        return QWidget::eventFilter(object, event);
    }

    void toggleRelay()
    {
        if (relay) {
            relay.reset();
            command->clear();
            showAddress(false);
            status->setText("已停止");
            setEditing(true);
            updateActions();
            return;
        }

        l4d::Config config;
        config.server = server->text().trimmed().toStdString();
        config.remotePort = remotePort->value();
        config.local4 = local4->currentData().toString().toStdString();
        config.localPort = localPort->value();
        config.local6 = local6->currentData().toString().toStdString();
        setEditing(false);
        toggle->setEnabled(false);
        status->setText("正在启动…");

        // DNS can block. Only the queued callback touches the controls.
        startup.start([this, config] {
            std::shared_ptr<l4d::Relay> result;
            QString error;
            try {
                result = std::make_shared<l4d::Relay>(config);
            } catch (const std::exception &e) {
                error = QString::fromUtf8(e.what());
            }
            QMetaObject::invokeMethod(this, [this, result, error] {
                relay = result;
                if (relay) {
                    command->setText(QString::fromStdString(relay->command()));
                    status->setText("转发中");
                    showAddress(false);
                    saveConnection();
                } else {
                    status->setText(error);
                    setEditing(true);
                }
                updateActions();
            }, Qt::QueuedConnection);
        });
    }

public:
    Window()
    {
        setWindowTitle("L4D2 IPv6 联机助手");
        server->setObjectName("server");
        remotePort->setObjectName("remotePort");
        local4->setObjectName("local4");
        local6->setObjectName("local6");
        localPort->setObjectName("localPort");
        command->setObjectName("command");
        copy->setObjectName("copy");
        status->setObjectName("status");
        endpoint->setObjectName("endpoint");
        toggle->setObjectName("toggle");
        server->setPlaceholderText("域名或 IPv6 地址");
        server->setClearButtonEnabled(true);
        for (auto *port : {remotePort, localPort})
            port->setRange(1, 65535);
        settings.setFallbacksEnabled(false);
        server->setText(domain(settings.value("serverDomain").toString()));
        remotePort->setValue(savedPort("remotePort", l4d::defaultRemotePort));
        localPort->setValue(savedPort("localPort", l4d::defaultLocalPort));
        const QString preferred = QString::fromStdString(l4d::preferredIPv4());
        local4->addItem(preferred, preferred);
        if (preferred != "127.0.0.1")
            local4->addItem("127.0.0.1", "127.0.0.1");
        local6->addItem("自动", QString());
        addAddresses(local4, AF_INET);
        addAddresses(local6, AF_INET6);
        command->setReadOnly(true);
        command->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
        command->setPlaceholderText("启动后生成");
        status->setTextFormat(Qt::PlainText);
        status->setTextInteractionFlags(Qt::TextSelectableByMouse);
        status->setWordWrap(true);
        status->setText("未启动");
        endpoint->setTextFormat(Qt::PlainText);
        endpoint->setTextInteractionFlags(Qt::NoTextInteraction);
        endpoint->setCursor(Qt::PointingHandCursor);
        endpoint->setMinimumWidth(1);
        endpoint->installEventFilter(this);
        endpoint->hide();
        toggle->setDefault(true);

        auto *layout = new QGridLayout(this);
        layout->setColumnStretch(1, 1);
        layout->setColumnMinimumWidth(1, fontMetrics().horizontalAdvance('0') * 28);
        layout->addWidget(label("服务器", server), 0, 0, Qt::AlignRight);
        layout->addWidget(server, 0, 1);
        layout->addWidget(label("远程端口", remotePort), 0, 2);
        layout->addWidget(remotePort, 0, 3);
        layout->addWidget(label("本地 IPv4", local4), 1, 0, Qt::AlignRight);
        layout->addWidget(local4, 1, 1);
        layout->addWidget(label("本地端口", localPort), 1, 2);
        layout->addWidget(localPort, 1, 3);
        layout->addWidget(label("本地 IPv6", local6), 2, 0, Qt::AlignRight);
        layout->addWidget(local6, 2, 1, 1, 3);
        auto *line = new QFrame;
        line->setFrameShape(QFrame::HLine);
        layout->addWidget(line, 3, 0, 1, 4);
        layout->addWidget(label("游戏指令", command), 4, 0, Qt::AlignRight);
        layout->addWidget(command, 4, 1, 1, 2);
        layout->addWidget(copy, 4, 3);
        auto *statusRow = new QHBoxLayout;
        statusRow->addWidget(status);
        statusRow->addWidget(endpoint, 0, Qt::AlignLeft | Qt::AlignVCenter);
        statusRow->addStretch();
        layout->addLayout(statusRow, 5, 0, 1, 3);
        layout->addWidget(toggle, 5, 3);

        connect(server, &QLineEdit::textChanged, this, &Window::updateActions);
        connect(server, &QLineEdit::returnPressed, toggle, &QPushButton::click);
        connect(toggle, &QPushButton::clicked, this, &Window::toggleRelay);
        connect(copy, &QPushButton::clicked, this, [this] {
            QApplication::clipboard()->setText(command->text());
            copy->setText("已复制");
            QTimer::singleShot(1400, copy, [this] { copy->setText("复制"); });
        });
        updateActions();
    }

    ~Window() override
    {
        startup.waitForDone();
    }
};
