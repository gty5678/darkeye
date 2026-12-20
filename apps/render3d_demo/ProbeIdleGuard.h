#pragma once
#include <QtGlobal>

// Pure timing state used by the visual probe. The total deadline never resets
// when frames arrive; only the quiet observation window restarts on a frame.
class ProbeIdleGuard {
public:
    enum class State { Waiting, Quiet, TimedOut };

    struct Observation {
        State state = State::Waiting;
        qint64 elapsedMs = 0;
        qint64 quietElapsedMs = 0;
        quint64 frames = 0;
        quint64 framesDelta = 0;
        QString reason;
    };

    ProbeIdleGuard(qint64 quietMs, qint64 totalTimeoutMs, quint64 initialFrames = 0)
        : m_quietMs(qMax<qint64>(1, quietMs)),
          m_totalTimeoutMs(qMax<qint64>(1, totalTimeoutMs)),
          m_initialFrames(initialFrames), m_lastFrames(initialFrames)
    {
    }

    // nowMs is a monotonic timestamp supplied by the caller so tests can use a
    // controlled clock/frame cadence without sleeping for the real timeout.
    Observation observe(qint64 nowMs, quint64 frames)
    {
        if (!m_started) {
            m_started = true;
            m_startedAtMs = nowMs;
            m_lastFrameAtMs = nowMs;
            m_lastFrames = frames;
        }
        if (frames != m_lastFrames) {
            m_lastFrames = frames;
            m_lastFrameAtMs = nowMs;
        }
        Observation result;
        result.elapsedMs = qMax<qint64>(0, nowMs - m_startedAtMs);
        result.quietElapsedMs = qMax<qint64>(0, nowMs - m_lastFrameAtMs);
        result.frames = frames;
        result.framesDelta = frames >= m_initialFrames ? frames - m_initialFrames : 0;
        if (result.quietElapsedMs >= m_quietMs) {
            result.state = State::Quiet;
            result.reason = QStringLiteral("quiet_window_reached");
        } else if (result.elapsedMs >= m_totalTimeoutMs) {
            result.state = State::TimedOut;
            result.reason = QStringLiteral("scene_never_idle_before_absolute_deadline");
        } else {
            result.state = State::Waiting;
        }
        return result;
    }

    qint64 quietMs() const { return m_quietMs; }
    qint64 totalTimeoutMs() const { return m_totalTimeoutMs; }

private:
    qint64 m_quietMs = 600;
    qint64 m_totalTimeoutMs = 60000;
    quint64 m_initialFrames = 0;
    quint64 m_lastFrames = 0;
    qint64 m_startedAtMs = 0;
    qint64 m_lastFrameAtMs = 0;
    bool m_started = false;
};
