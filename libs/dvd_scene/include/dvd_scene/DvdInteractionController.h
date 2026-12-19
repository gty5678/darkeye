#pragma once
#include "DvdCaseFactory.h"
#include "motion/Motion.h"
#include "render3d/Animator.h"
#include "render3d/Camera.h"
#include <functional>
#include <optional>

namespace darkeye::dvd_scene {
class DvdInteractionController {
public:
    enum class State { Idle, Selected, Focusing, Focused, Returning };
    enum class Sound { Pull, Open, Close, Insert, HoverOut, HoverIn };
    using SoundPlayer = std::function<void(Sound)>;
    DvdInteractionController(render3d::Scene &scene,std::map<QString,DvdCaseInstance> &cases,
                             SoundPlayer playSound={});
    bool select(const QString &id,const render3d::Camera &camera,double now);
    void returnToShelf(double now,float closeSpeed=1.0f);
    void toggleOpen(double now);
    void closeToBack(double now);
    void hover(const QString &id,double now,bool playFeedback=true);
    void setHome(DvdCaseInstance &instance, const render3d::Transform &home);
    void setDiscHasLocalVideo(DvdCaseInstance &instance,bool hasLocalVideo,double now);
    [[nodiscard]] render3d::Transform shelfPose(const DvdCaseInstance &instance) const;
    void advance(const render3d::Camera &camera,double now);
    void followCamera(const render3d::Camera &camera);
    static constexpr float focusVerticalOffset=-0.0915f;
    void setFocusHorizontalOffset(float offset) { m_focusHorizontalOffset=offset; }
    void setFocusDistance(float distance) { m_focusDistance=distance; }
    void setMotionLevel(motion::MotionLevel level,const render3d::Camera &camera,double now);
    [[nodiscard]] motion::MotionLevel motionLevel() const { return m_motionLevel; }
    [[nodiscard]] bool immediateMotion() const { return m_motionLevel!=motion::MotionLevel::Full; }
    void reset();
    [[nodiscard]] bool active() const { return m_animator.active() || !m_returns.empty(); }
    [[nodiscard]] bool active(const DvdCaseInstance &instance) const;
    [[nodiscard]] QString selectedId() const { return m_selected; }
    [[nodiscard]] QString hoveredId() const { return m_hovered; }
    [[nodiscard]] State state() const { return m_state; }
    [[nodiscard]] static QString stateName(State state);
private:
    struct ReturnMotion {
        enum class Phase { Closing, WaitingToAlign, Aligning, Inserting };
        QString stableId;
        render3d::NodeId root=0, back=0, spine=0, front=0;
        Phase phase=Phase::WaitingToAlign;
        bool alignStarted=false;
        bool insertStarted=false;
        bool insertSoundPending=false;
        double closeDeadline=0;
        double alignStart=0;
        double alignDuration=0;
        double alignDeadline=0;
        double insertStart=0;
        double insertDuration=0;
        double insertDeadline=0;
    };
    render3d::Transform focusTransform(const render3d::Camera &camera) const;
    void animateHinges(DvdCaseInstance &instance,double now,double duration,std::optional<Sound> sound,
                       render3d::Animator::Easing easing=render3d::Animator::Easing::SmoothStep);
    std::vector<render3d::NodeId> advanceAnimations(double now);
    void pinFrontHinge(const DvdCaseInstance &instance);
    void close(DvdCaseInstance &instance,double now,double duration);
    static render3d::Transform alignedPose(const render3d::Transform &home);
    bool needsClose(const DvdCaseInstance &instance) const;
    void registerReturn(DvdCaseInstance &instance,double closeDeadline,double alignStart,
                        double alignDuration,double insertDuration,bool closing);
    void startDisplacedReturn(DvdCaseInstance &instance,double now);
    void startDueReturnTracks(double now);
    void flushInsertSounds();
    void purgeInvalidReturns();
    void cancelReturnMotion(const QString &id);
    void finishDueReturns(double now);
    void settle(double now,const render3d::Camera &camera);
    void resetDiscPose(DvdCaseInstance &instance);
    const ReturnMotion *motionFor(const DvdCaseInstance &instance) const;
    render3d::Scene &m_scene;
    std::map<QString,DvdCaseInstance> &m_cases;
    SoundPlayer m_playSound;
    render3d::Animator m_animator;
    std::map<render3d::NodeId,Sound> m_hingeSounds;
    std::map<QString,ReturnMotion> m_returns;
    QString m_selected,m_hovered;
    State m_state=State::Idle;
    motion::MotionLevel m_motionLevel=motion::MotionLevel::Full;
    bool m_pullingOut=false;
    float m_focusDistance=0.2f;
    float m_focusHorizontalOffset=0.0075f;
};
} // namespace darkeye::dvd_scene
