// SPDX-License-Identifier: GPL-2.0-or-later
#include "controller.h"
#include "guidance.h"
#include <QApplication>
#include <QComboBox>
#include <QDesktopServices>
#include <QLabel>
#include <QFile>
#include <QLineEdit>
#include <QPushButton>
#include <QProcess>
#include <QMessageBox>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

namespace {
SetupGuidance desktopGuidance() {
    QFile release("/etc/os-release");
    auto releaseOpened = release.open(QIODevice::ReadOnly);
    if (!releaseOpened) {
        release.setFileName("/usr/lib/os-release");
        releaseOpened = release.open(QIODevice::ReadOnly);
    }
    auto sessionType = qEnvironmentVariable("XDG_SESSION_TYPE");
    if (sessionType.isEmpty() && !qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY")) {
        sessionType = "wayland";
    }
    return setupGuidance(
        {QString::fromUtf8(releaseOpened ? release.readAll() : QByteArray{}),
         qEnvironmentVariable("XDG_CURRENT_DESKTOP"), sessionType,
         ibusRunning() || qEnvironmentVariable("GTK_IM_MODULE") == "ibus" ||
             qEnvironmentVariable("QT_IM_MODULE") == "ibus"},
        [](const QString &name) { return QStandardPaths::findExecutable(name); });
}

class Window : public QWidget {
    QLabel *status = new QLabel;
    QComboBox *method = new QComboBox;
    QPushButton *apply = new QPushButton;
    QPushButton *remove = new QPushButton("&Gỡ khỏi nhóm bàn phím");
    QPushButton *retry = new QPushButton("&Kiểm tra lại");
    QPushButton *choose = new QPushButton;
    QLabel *prompt = new QLabel;
    QLineEdit *field = new QLineEdit;
    QLabel *feedback = new QLabel;
    QWidget *settings = new QWidget;
    QWidget *practice = new QWidget;
    QString group;
    QString shortcut;
    SetupGuidance guidance;

    void fail(const QString &message) {
        if (running()) {
            guidance = {};
            status->setText(message);
        } else {
            guidance = desktopGuidance();
            status->setText(guidance.message);
        }
        const bool hasTool = !guidance.executable.isEmpty();
        choose->setText(hasTool ? guidance.button : guidance.guideLabel);
        choose->setVisible(hasTool || !guidance.guideUrl.isEmpty());
        remove->hide();
        settings->hide();
        practice->hide();
        retry->setFocus();
    }

    void refresh() {
        practice->hide();
        field->clear();
        try {
            const auto state = inspect();
            group = state.group;
            shortcut = state.shortcut;
            choose->hide();
            settings->show();
            status->setText(state.enabled
                ? QString("Đã thêm UniKey (qduc) vào nhóm “%1” của Fcitx 5.").arg(group)
                : QString("Thêm UniKey (qduc) vào nhóm “%1” của Fcitx 5. Các bộ gõ khác vẫn được giữ lại.").arg(group));
            method->setCurrentIndex(method->findText(state.method));
            remove->setVisible(state.enabled);
            apply->setText(state.enabled ? "&Bật và gõ thử" : "&Bật UniKey (qduc)");
            apply->setEnabled(method->currentIndex() >= 0);
            method->setFocus();
        } catch (const QString &error) {
            fail(error);
        }
    }

    void change(bool enable) {
        try {
            const auto choice = method->currentText();
            updateGroup(group, choice, enable);
            refresh();
            if (!enable || settings->isHidden()) {
                return;
            }
            prompt->setText(QString("Gõ <b>%1</b> rồi bấm phím cách. Kết quả đúng sẽ là <b>cá</b>.")
                                .arg(practiceKeys(choice)));
            practice->show();
            feedback->setText(switchHint());
            field->setFocus();
            // The Qt input module reports focus to Fcitx asynchronously.
            QTimer::singleShot(100, field, [this] {
                if (field->hasFocus() && isActiveWindow()) {
                    try {
                        activateFork();
                    } catch (const QString &error) {
                        fail(error);
                    }
                }
            });
        } catch (const QString &error) {
            fail(error);
        }
    }

    QString switchHint() const {
        auto hint = QString("Nếu chữ chưa có dấu, chọn UniKey (qduc) từ biểu tượng bàn phím.");
        if (!shortcut.isEmpty()) {
            hint += "\nPhím chuyển bộ gõ trên máy này: " + shortcut;
        }
        return hint;
    }

public:
    Window() {
        setWindowTitle("Thiết lập UniKey (qduc)");
        setWindowIcon(QIcon::fromTheme("input-keyboard"));
        auto *layout = new QVBoxLayout(this);
        layout->setContentsMargins(28, 24, 28, 20);
        auto *closeButton = new QPushButton("Đóng");
        layout->setSpacing(16);
        for (QWidget *control : QList<QWidget *>{apply, method, field, choose}) {
            control->setMinimumHeight(fontMetrics().height() + 18);
        }
        for (auto *button : {retry, remove, closeButton}) {
            button->setMinimumHeight(fontMetrics().height() + 12);
        }
        auto *heading = new QLabel("UniKey (qduc)");
        auto font = heading->font();
        font.setPointSizeF(font.pointSizeF() * 1.5);
        font.setBold(true);
        heading->setFont(font);
        layout->addWidget(heading);
        for (auto *label : {status, feedback, prompt}) {
            label->setWordWrap(true);
            label->setTextFormat(Qt::PlainText);
        }
        prompt->setTextFormat(Qt::RichText);
        layout->addWidget(status);
        layout->addWidget(choose);
        connect(choose, &QPushButton::clicked, this, [this] {
            if (!guidance.executable.isEmpty()) {
                if (!QProcess::startDetached(guidance.executable, guidance.arguments)) {
                    QMessageBox::warning(this, "UniKey (qduc)",
                                         "Không mở được cài đặt. Hãy mở mục này từ menu ứng dụng.");
                }
            } else if (!guidance.guideUrl.isEmpty() &&
                       !QDesktopServices::openUrl(QUrl(guidance.guideUrl))) {
                QMessageBox::warning(this, "UniKey (qduc)",
                                     QString("Không mở được trình duyệt. Hãy tự mở địa chỉ %1 trong trình duyệt.")
                                         .arg(guidance.guideUrl));
            }
        });
        auto *form = new QVBoxLayout(settings);
        form->setContentsMargins(0, 0, 0, 0);
        auto *label = new QLabel("Kiểu gõ · Unicode");
        label->setBuddy(method);
        form->addWidget(label);
        method->setPlaceholderText("Chọn kiểu gõ");
        method->addItems({"Telex", "VNI", "VIQR"});
        auto *row = new QHBoxLayout;
        row->addWidget(method, 1);
        row->addWidget(apply);
        form->addLayout(row);
        layout->addWidget(settings);
        auto *test = new QVBoxLayout(practice);
        test->setContentsMargins(0, 0, 0, 0);
        test->addWidget(prompt);
        field->setPlaceholderText("Gõ thử tại đây");
        field->setAccessibleName("Gõ thử tiếng Việt");
        test->addWidget(field);
        test->addWidget(feedback);
        layout->addWidget(practice);
        layout->addStretch();
        auto *bottom = new QHBoxLayout;
        bottom->addWidget(retry);
        bottom->addWidget(remove);
        bottom->addStretch();

        bottom->addWidget(closeButton);
        layout->addLayout(bottom);
        connect(closeButton, &QPushButton::clicked, this, &QWidget::close);
        connect(apply, &QPushButton::clicked, this, [this] { change(true); });
        connect(remove, &QPushButton::clicked, this, [this] { change(false); });
        connect(retry, &QPushButton::clicked, this, [this] { refresh(); });
        connect(method, &QComboBox::currentIndexChanged, this, [this](int index) {
            apply->setEnabled(index >= 0);
            practice->hide();
        });
        connect(field, &QLineEdit::textEdited, this, [this](const QString &text) {
            try {
                if (text.trimmed() == "cá" && usingFork()) {
                    feedback->setText(shortcut.isEmpty()
                        ? QString("Đã gõ được tiếng Việt trong ô này.")
                        : QString("Đã gõ được tiếng Việt trong ô này.\nChuyển bộ gõ bằng %1.").arg(shortcut));
                } else {
                    feedback->setText(switchHint());
                }
            } catch (const QString &error) {
                fail(error);
            }
        });
        resize(490, 355);
        refresh();
    }
};
} // namespace

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    Window window;
    window.show();
    return app.exec();
}
