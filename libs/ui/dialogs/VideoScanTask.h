#pragma once

#include <QApplication>
#include <QPointer>
#include <QProgressDialog>
#include <QThreadPool>
#include <QTimer>
#include <atomic>
#include <memory>

namespace darkeye {

// Poll counters on the GUI thread so a large directory cannot flood its event queue.
struct VideoScanState {
    std::atomic_bool cancelled{false};
    std::atomic_int videos{0};
    std::atomic_bool matching{false};
};

template<class Scan, class Finish>
void runVideoScan(QWidget *owner, Scan scan, Finish finish)
{
    auto state = std::make_shared<VideoScanState>();
    auto *dialog = new QProgressDialog(QApplication::translate("Darkeye", "正在扫描视频…"),
        QApplication::translate("Darkeye", "取消"), 0, 0, owner);
    dialog->setWindowModality(Qt::WindowModal);
    dialog->setMinimumDuration(0);
    QObject::connect(dialog, &QProgressDialog::canceled, dialog, [state] { state->cancelled = true; });
    QObject::connect(dialog, &QObject::destroyed, [state] { state->cancelled = true; });
    auto *timer = new QTimer(dialog);
    QObject::connect(timer, &QTimer::timeout, dialog, [state, dialog] {
        if (state->cancelled) return;
        dialog->setLabelText((state->matching
            ? QApplication::translate("Darkeye", "正在匹配 %1 个视频…")
            : QApplication::translate("Darkeye", "正在扫描，已找到 %1 个视频…")).arg(state->videos.load()));
    });
    timer->start(150);
    dialog->show();
    QThreadPool::globalInstance()->start([=, progress = QPointer(dialog)] {
        auto result = scan(*state);
        QMetaObject::invokeMethod(qApp, [=, result = std::move(result)] {
            if (!progress) return;
            progress->hide();
            progress->deleteLater();
            finish(result, state->cancelled.load());
        }, Qt::QueuedConnection);
    });
}

} // namespace darkeye
