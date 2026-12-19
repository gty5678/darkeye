#pragma once

#include <QPointer>
#include <QPoint>
#include <QWidget>
#include "motion/Motion.h"

class QLabel;
class QPropertyAnimation;
class QTimer;

namespace darkeye {

class ThemeService;

class ToastNotification final : public QWidget
{
    Q_OBJECT

public:
    enum class Level { Info, Success, Warning, Error };

    explicit ToastNotification(QWidget *anchor, const QString &message,
                               Level level = Level::Info,
                               int durationMilliseconds = 2500,
                               ThemeService *themeService = nullptr);
    ~ToastNotification() override;

    static ToastNotification *showMessage(QWidget *anchor, const QString &message,
                                          Level level = Level::Info,
                                          int durationMilliseconds = 2500,
                                          ThemeService *themeService = nullptr);
    static ToastNotification *showSuccess(QWidget *anchor, const QString &message,
                                          ThemeService *themeService = nullptr,
                                          int durationMilliseconds = 2500);
    static ToastNotification *showWarning(QWidget *anchor, const QString &message,
                                          ThemeService *themeService = nullptr,
                                          int durationMilliseconds = 3000);
    static ToastNotification *showError(QWidget *anchor, const QString &message,
                                        ThemeService *themeService = nullptr,
                                        int durationMilliseconds = 3500);

    [[nodiscard]] Level level() const noexcept;

protected:
    void paintEvent(QPaintEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;
    void closeEvent(QCloseEvent *event) override;
    void enterEvent(QEnterEvent *event) override;
    void leaveEvent(QEvent *event) override;

private:
    friend class ToastNotificationAccess;
    void prepareShow();
    void startEnterAnimation();
    void setTargetPosition(const QPoint &target);
    void pauseDwell();
    void resumeDwell();
    void startExitTransition();
    void settleForMotionLevel(motion::MotionLevel level);
    void completeExit();
    void cleanupOnce(bool repositionRemaining);
    void dismissForDestroyedAnchor(const QObject *anchor);
    [[nodiscard]] QPoint groupTargetPosition(int offset) const;
    static void repositionGroup(QWidget *anchor);

    QPointer<QWidget> m_anchor;
    const QObject *m_anchorIdentity = nullptr;
    QPointer<ThemeService> m_themeService;
    QLabel *m_label = nullptr;
    QTimer *m_timer = nullptr;
    QPropertyAnimation *m_positionAnimation = nullptr;
    QPropertyAnimation *m_opacityAnimation = nullptr;
    QPoint m_targetPosition;
    bool m_hasTargetPosition = false;
    bool m_shownOnce = false;
    bool m_entering = false;
    bool m_closing = false;
    bool m_closed = false;
    bool m_cleaned = false;
    bool m_hovered = false;
    int m_durationMilliseconds = 0;
    int m_remainingMilliseconds = 0;
    Level m_level = Level::Info;
};

using Toast = ToastNotification;
using Notification = ToastNotification;

} // namespace darkeye
