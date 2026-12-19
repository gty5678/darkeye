#include "motion/Motion.h"

#include <algorithm>

namespace darkeye::motion
{

Motion::Motion(QObject *parent) : QObject(parent)
{
    qRegisterMetaType<MotionLevel>("darkeye::motion::MotionLevel");
}

Motion &Motion::instance()
{
    static Motion motion;
    return motion;
}

MotionLevel Motion::level() noexcept
{
    return instance().m_level;
}

void Motion::setLevel(MotionLevel level)
{
    Motion &motion = instance();
    if (motion.m_level == level) return;
    motion.m_level = level;
    emit motion.levelChanged(level);
}

MotionLevel Motion::fromSettings(const QString &value) noexcept
{
    const QString normalized = value.trimmed().toUpper();
    if (normalized == QStringLiteral("REDUCED")) return MotionLevel::Reduced;
    if (normalized == QStringLiteral("OFF")) return MotionLevel::Off;
    return MotionLevel::Full;
}

QString Motion::toSettings(MotionLevel level)
{
    switch (level)
    {
    case MotionLevel::Reduced: return QStringLiteral("REDUCED");
    case MotionLevel::Off: return QStringLiteral("OFF");
    case MotionLevel::Full: break;
    }
    return QStringLiteral("FULL");
}

bool Motion::isFull() noexcept { return level() == MotionLevel::Full; }
bool Motion::isReduced() noexcept { return level() == MotionLevel::Reduced; }
bool Motion::isOff() noexcept { return level() == MotionLevel::Off; }
bool Motion::enabled() noexcept { return level() != MotionLevel::Off; }

int Motion::transformDuration(int fullDurationMs) noexcept
{
    return isFull() ? std::max(0, fullDurationMs) : 0;
}

int Motion::feedbackDuration(int fullDurationMs) noexcept
{
    const int base = std::max(0, fullDurationMs);
    if (isFull()) return base;
    if (isReduced()) return std::min(base, 100);
    return 0;
}

} // namespace darkeye::motion
