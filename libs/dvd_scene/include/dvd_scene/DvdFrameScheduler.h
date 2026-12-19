#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace darkeye::dvd_scene
{

// Small, injectable-time frame scheduler shared by the DVD scene. It never
// owns a timer: the widget arms a single single-shot timer from the returned
// delays. Motion advances only from monotonic observation times and prefers
// frameSubmitted feedback, with a bounded fallback if no frame arrives.
class DvdFrameScheduler final
{
public:
    static constexpr double defaultRefreshRateHz = 60.0;
    static constexpr int minFallbackDelayMs = 8;
    static constexpr int maxFallbackDelayMs = 100;

    void setRefreshRate(double hz)
    {
        // Ignore unknown/invalid screen values and keep a bounded display rate.
        if (std::isfinite(hz) && hz >= 10.0 && hz <= 1000.0)
            m_refreshRateHz = hz;
        else
            m_refreshRateHz = defaultRefreshRateHz;
    }

    [[nodiscard]] double refreshRateHz() const { return m_refreshRateHz; }
    [[nodiscard]] double frameIntervalMs() const { return 1000.0 / m_refreshRateHz; }

    [[nodiscard]] int fallbackDelayMs() const
    {
        const double delay = frameIntervalMs() * 2.0;
        return std::clamp(static_cast<int>(std::ceil(delay)),
                          minFallbackDelayMs, maxFallbackDelayMs);
    }

    void reset()
    {
        m_waitingForFrame = false;
        m_hasSubmission = false;
        m_hasRequest = false;
        m_lastSubmissionMs = 0.0;
        m_lastRequestMs = 0.0;
    }

    // A tick requested a frame at monotonic time nowMs. Returns the bounded
    // fallback delay to arm until frameSubmitted cancels it.
    int onFrameRequested(double nowMs)
    {
        m_waitingForFrame = true;
        m_hasRequest = true;
        m_lastRequestMs = nowMs;
        return fallbackDelayMs();
    }

    // Frame feedback arrived. Cancels the fallback and returns the delay until
    // the next tick so ticks are spaced at least one display refresh interval
    // apart, without adding latency when rendering is already slower.
    int onFrameSubmitted(double nowMs)
    {
        m_waitingForFrame = false;
        m_hasSubmission = true;
        m_lastSubmissionMs = nowMs;
        if (!m_hasRequest || !std::isfinite(nowMs)) {
            m_hasRequest = true;
            m_lastRequestMs = nowMs;
            return 0;
        }
        const double elapsed = nowMs - m_lastRequestMs;
        if (elapsed < 0.0) {
            m_lastRequestMs = nowMs;
            return 0;
        }
        if (elapsed >= frameIntervalMs()) return 0;
        return static_cast<int>(std::ceil(frameIntervalMs() - elapsed));
    }

    // The fallback timer fired without frame feedback. Drop the pending frame
    // state and start a fresh feedback window after the next tick.
    void onFallback(double nowMs)
    {
        (void)nowMs;
        m_waitingForFrame = false;
        m_hasSubmission = false;
        m_hasRequest = false;
        m_lastSubmissionMs = 0.0;
        m_lastRequestMs = 0.0;
    }

    [[nodiscard]] bool waitingForFrame() const { return m_waitingForFrame; }
    [[nodiscard]] bool hasSubmissionClock() const { return m_hasSubmission; }

    [[nodiscard]] static int delayUntilMs(double nowMs, double deadlineMs)
    {
        if (!std::isfinite(nowMs) || !std::isfinite(deadlineMs)) return 1;
        if (deadlineMs <= nowMs) return 0;
        return std::max(1, static_cast<int>(std::ceil((deadlineMs - nowMs) * 1000.0)));
    }

private:
    double m_refreshRateHz = defaultRefreshRateHz;
    double m_lastSubmissionMs = 0.0;
    double m_lastRequestMs = 0.0;
    bool m_hasSubmission = false;
    bool m_hasRequest = false;
    bool m_waitingForFrame = false;
};

} // namespace darkeye::dvd_scene
