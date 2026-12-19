#pragma once

#include <QMetaType>
#include <QObject>
#include <QString>

namespace darkeye::motion
{

// Shared, lightweight motion timing tokens. Libraries that own physical
// timelines keep their own parameters and receive the preference from their
// caller instead of depending on the desktop application.
struct MotionTokens final
{
    static constexpr int immediate = 80;
    static constexpr int shortFeedback = 120;
    static constexpr int control = 160;
    static constexpr int layout = 220;
    static constexpr int locate = 300;
};

enum class MotionLevel
{
    Full,
    Reduced,
    Off,
};

class Motion final : public QObject
{
    Q_OBJECT

public:
    static Motion &instance();
    [[nodiscard]] static MotionLevel level() noexcept;
    static void setLevel(MotionLevel level);

    [[nodiscard]] static MotionLevel fromSettings(const QString &value) noexcept;
    [[nodiscard]] static QString toSettings(MotionLevel level);

    [[nodiscard]] static bool isFull() noexcept;
    [[nodiscard]] static bool isReduced() noexcept;
    [[nodiscard]] static bool isOff() noexcept;
    [[nodiscard]] static bool enabled() noexcept;

    // Decorative transforms (slide, bounce, shake, rotation) are removed in
    // Reduced mode and skipped in Off mode.
    [[nodiscard]] static int transformDuration(int fullDurationMs) noexcept;
    // Necessary color/opacity feedback stays brief in Reduced mode.
    [[nodiscard]] static int feedbackDuration(int fullDurationMs) noexcept;

signals:
    void levelChanged(darkeye::motion::MotionLevel level);

private:
    explicit Motion(QObject *parent = nullptr);

    MotionLevel m_level = MotionLevel::Full;
};

} // namespace darkeye::motion

Q_DECLARE_METATYPE(darkeye::motion::MotionLevel)
