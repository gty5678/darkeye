#include "dvd_scene/DvdInteractionController.h"
#include <algorithm>
#include <cmath>
#include <utility>

namespace darkeye::dvd_scene {
using namespace render3d;

namespace {
// Animator times are measured in seconds.
constexpr double hoverOutDuration=0.15;
constexpr double hoverInDuration=0.15;
constexpr double pullOutDuration=0.17;
constexpr double focusDuration=0.27;
constexpr double openDuration=0.45;
constexpr double closeDuration=0.35;
constexpr double alignmentDuration=0.23;
constexpr double insertDuration=0.17;
constexpr double displacedCloseDuration=0.14;
constexpr double displacedAlignDelay=0.08;
constexpr double displacedAlignDuration=0.20;
constexpr double displacedInsertDuration=0.12;
constexpr float hoverDistance=0.015f;
}

DvdInteractionController::DvdInteractionController(Scene &scene,std::map<QString,DvdCaseInstance> &cases,
                                                   SoundPlayer playSound)
    :m_scene(scene),m_cases(cases),m_playSound(std::move(playSound)) {}

Transform DvdInteractionController::focusTransform(const Camera &camera) const
{
    const auto cameraRotation=QQuaternion::fromEulerAngles(camera.pitch,camera.yaw,0);
    Transform result;
    result.rotation=cameraRotation*QQuaternion::fromAxisAndAngle(0,1,0,-90);
    const auto it=m_cases.find(m_selected);
    const float extra=it==m_cases.end()?0:extraMillimeters(it->second.caseSize)*0.0005f;
    // In the focus pose local X points towards the viewer. Keep the same
    // front-to-back viewing depth for all covers, including the closed pose.
    // The opened spine spans local Z, so it retains its full width.
    result.scale.setX(0.014f/(0.014f+2*extra));
    const QVector3D printPlane(-0.007f-extra,0,-0.000293f);
    const auto anchor=camera.position()+cameraRotation.rotatedVector(
        QVector3D(m_focusHorizontalOffset,focusVerticalOffset,-m_focusDistance-0.000293f));
    result.translation=anchor-result.rotation.rotatedVector(printPlane*result.scale);
    return result;
}

bool DvdInteractionController::select(const QString &id,const Camera &camera,double now)
{
    purgeInvalidReturns();
    const auto it=m_cases.find(id);
    if(it==m_cases.end()) return false;
    if(id==m_selected && m_state!=State::Returning) return true;

    if(immediateMotion()) {
        // Reduced/Off complete focus immediately, clearing any old trajectory,
        // return, hover or hinge state before applying the logical visual target.
        m_selected=id;
        m_state=State::Focusing;
        m_pullingOut=false;
        settle(now,camera);
        it->second.hoverAnimating=false;
        if(m_playSound) m_playSound(Sound::Pull);
        return true;
    }

    // Sample every in-flight pose at 'now' before canceling or retargeting
    // tracks so a newly selected case continues from its current pose.
    startDueReturnTracks(now);
    advanceAnimations(now);

    const auto previous=m_cases.find(m_selected);
    const bool reselectingReturningSelf=(id==m_selected && m_state==State::Returning);
    if(previous!=m_cases.end() && m_selected!=id) {
        if(!motionFor(previous->second)) startDisplacedReturn(previous->second,now);
        // An existing return trajectory keeps running independently; the new
        // selection must not interrupt or restart it.
    }
    if(m_returns.contains(id)) {
        cancelReturnMotion(id);
    }
    if(reselectingReturningSelf && m_state==State::Returning) {
        m_state=State::Idle;
    }
    flushInsertSounds();

    if(m_hovered!=id) hover({},now);
    m_selected=id;
    m_hovered.clear();
    m_state=State::Selected;
    it->second.hoverAnimating=false;
    auto pulled=it->second.home;
    pulled.translation.setZ(pulled.translation.z()+0.14f);
    m_animator.animateTo(m_scene,it->second.root,pulled,now,pullOutDuration);
    m_pullingOut=true;
    m_state=State::Focusing;
    if(m_playSound) m_playSound(Sound::Pull);
    return true;
}

void DvdInteractionController::close(DvdCaseInstance &instance,double now,double duration)
{
    const bool needsCloseSound=instance.expanded || m_hingeSounds.contains(instance.front);
    instance.expanded=false;
    instance.backFolded=false;
    animateHinges(instance,now,duration,needsCloseSound?std::optional{Sound::Close}:std::nullopt,
                  render3d::Animator::Easing::EaseInOutQuint);
}

void DvdInteractionController::animateHinges(DvdCaseInstance &instance,double now,double duration,
                                             std::optional<Sound> sound,render3d::Animator::Easing easing)
{
    m_hingeSounds.erase(instance.front);
    const auto openRotation=QQuaternion::fromAxisAndAngle(0,1,0,-90);
    // Use exact zero for the half-turn so interpolation consistently swings
    // the right panel toward the viewer before it settles over the left.
    const QQuaternion backRotation(0,0,-1,0);
    for(const auto id:{instance.back,instance.spine,instance.front}) {
        if(const auto *node=m_scene.node(id)) {
            auto transform=node->transform;
            transform.rotation={};
            if(id==instance.back) {
                transform.translation=instance.backHomeTranslation;
                if(instance.backFolded) transform.rotation=backRotation;
            } else if(instance.expanded) {
                // As the back folds, these two hinges counter-rotate so
                // the front stays facing the viewer on the left.
                transform.rotation=openRotation;
            }
            if(m_animator.animateTo(m_scene,id,transform,now,duration,easing)
                && id==instance.front && sound && m_playSound)
                m_hingeSounds.emplace(id,*sound);
        }
    }
    // Retargeting can sample an in-flight track before the next frame.
    pinFrontHinge(instance);
}

void DvdInteractionController::pinFrontHinge(const DvdCaseInstance &instance)
{
    const auto *back=m_scene.node(instance.back);
    if(!back || back->transform.rotation.isIdentity()) return;
    const auto *spine=m_scene.node(instance.spine);
    const auto *front=m_scene.node(instance.front);
    if(!spine || !front) return;

    auto pose=back->transform;
    const auto frontHinge=spine->transform.matrix().map(front->transform.translation);
    // The spine counter-rotates by half the back's turn. Translate the
    // assembly by the difference so the front hinge stays in place.
    const auto halfTurn=QQuaternion::slerp(QQuaternion(),pose.rotation,0.5f);
    pose.translation=instance.backHomeTranslation
        +halfTurn.rotatedVector(frontHinge)-pose.rotation.rotatedVector(frontHinge);
    m_scene.setTransform(instance.back,pose);
}

Transform DvdInteractionController::alignedPose(const Transform &home)
{
    auto aligned=home;
    aligned.translation.setZ(aligned.translation.z()+0.14f);
    return aligned;
}

bool DvdInteractionController::needsClose(const DvdCaseInstance &instance) const
{
    return instance.expanded || instance.backFolded
        || m_animator.active(instance.back) || m_animator.active(instance.spine)
        || m_animator.active(instance.front);
}

void DvdInteractionController::registerReturn(DvdCaseInstance &instance,double closeDeadline,
                                              double alignStart,double alignDuration,
                                              double insertDuration,bool closing)
{
    ReturnMotion motion;
    motion.stableId=instance.stableId;
    motion.root=instance.root;
    motion.back=instance.back;
    motion.spine=instance.spine;
    motion.front=instance.front;
    motion.phase=closing?ReturnMotion::Phase::Closing:ReturnMotion::Phase::WaitingToAlign;
    motion.closeDeadline=closeDeadline;
    motion.alignStart=alignStart;
    motion.alignDuration=alignDuration;
    motion.alignDeadline=alignStart+alignDuration;
    motion.insertStart=std::max(motion.alignDeadline,closeDeadline);
    motion.insertDuration=insertDuration;
    motion.insertDeadline=motion.insertStart+insertDuration;
    m_returns[instance.stableId]=motion;
}

void DvdInteractionController::startDisplacedReturn(DvdCaseInstance &instance,double now)
{
    const bool closing=needsClose(instance);
    m_animator.cancel(instance.root);
    instance.hoverAnimating=false;
    double closeDeadline=now;
    if(closing) {
        close(instance,now,displacedCloseDuration);
        closeDeadline=now+displacedCloseDuration;
    }
    registerReturn(instance,closeDeadline,now+displacedAlignDelay,
                   displacedAlignDuration,displacedInsertDuration,closing);
}

void DvdInteractionController::startDueReturnTracks(double now)
{
    for(auto &[id,motion]:m_returns) {
        const auto it=m_cases.find(id);
        if(it==m_cases.end() || it->second.root!=motion.root || !m_scene.node(motion.root))
            continue;
        auto &instance=it->second;
        if(!motion.alignStarted && now>=motion.alignStart) {
            motion.alignStarted=true;
            motion.phase=ReturnMotion::Phase::Aligning;
            m_animator.animateTo(m_scene,motion.root,alignedPose(instance.home),
                                 motion.alignStart,motion.alignDuration);
        }
        if(!motion.insertStarted && now>=motion.insertStart) {
            motion.insertStarted=true;
            motion.insertSoundPending=true;
            motion.phase=ReturnMotion::Phase::Inserting;
            m_animator.animateTo(m_scene,motion.root,instance.home,
                                 motion.insertStart,motion.insertDuration);
        }
    }
}

void DvdInteractionController::flushInsertSounds()
{
    for(auto &[_,motion]:m_returns) {
        if(!motion.insertSoundPending) continue;
        motion.insertSoundPending=false;
        if(m_playSound) m_playSound(Sound::Insert);
    }
}

void DvdInteractionController::purgeInvalidReturns()
{
    for(auto it=m_returns.begin();it!=m_returns.end();) {
        const auto &motion=it->second;
        const auto caseIt=m_cases.find(it->first);
        const bool valid=caseIt!=m_cases.end() && caseIt->second.root==motion.root
            && m_scene.node(motion.root);
        if(valid) {
            ++it;
            continue;
        }
        for(const auto node:{motion.root,motion.back,motion.spine,motion.front}) {
            m_animator.cancel(node);
            m_hingeSounds.erase(node);
        }
        if(m_state==State::Returning && it->first==m_selected) {
            m_selected.clear();
            m_state=State::Idle;
        }
        it=m_returns.erase(it);
    }
}

void DvdInteractionController::cancelReturnMotion(const QString &id)
{
    const auto it=m_returns.find(id);
    if(it==m_returns.end()) return;
    const auto caseIt=m_cases.find(it->first);
    if(caseIt!=m_cases.end() && caseIt->second.root==it->second.root) {
        m_animator.cancel(caseIt->second.root);
        m_hingeSounds.erase(caseIt->second.front);
    }
    if(m_state==State::Returning && id==m_selected) {
        m_state=State::Idle;
    }
    m_returns.erase(it);
}

void DvdInteractionController::finishDueReturns(double now)
{
    for(auto it=m_returns.begin();it!=m_returns.end();) {
        const auto &motion=it->second;
        if(!motion.insertStarted || now<motion.insertDeadline) {
            ++it;
            continue;
        }
        const auto caseIt=m_cases.find(it->first);
        if(caseIt!=m_cases.end() && caseIt->second.root==motion.root
            && m_scene.node(motion.root))
            m_scene.setTransform(motion.root,caseIt->second.home);
        if(m_state==State::Returning && it->first==m_selected) {
            m_selected.clear();
            m_state=State::Idle;
        }
        it=m_returns.erase(it);
    }
}

void DvdInteractionController::resetDiscPose(DvdCaseInstance &instance)
{
    if(!instance.disc) return;
    auto pose=instance.discHome;
    // Keep the authored disc center, scale and orientation; only the local
    // video artwork twist is controlled here.
    pose.rotation=QQuaternion::fromAxisAndAngle(1,0,0,instance.hasLocalVideo?0:30)*pose.rotation;
    m_scene.setTransform(instance.disc,pose);
}

void DvdInteractionController::settle(double now,const Camera &camera)
{
    const bool wasReturning=m_state==State::Returning;
    m_animator.clear();
    m_hingeSounds.clear();
    m_returns.clear();
    m_hovered.clear();
    m_pullingOut=false;
    const bool hasSelected=!m_selected.isEmpty() && m_cases.contains(m_selected);
    if(wasReturning || !hasSelected) {
        m_selected.clear();
        m_state=State::Idle;
    } else if(m_state==State::Focusing) {
        m_state=State::Focused;
    }
    for(auto &[id,instance]:m_cases) {
        instance.hoverAnimating=false;
        const bool selected=!wasReturning && id==m_selected
            && (m_state==State::Focused || m_state==State::Selected);
        if(!selected) {
            instance.expanded=false;
            instance.backFolded=false;
            m_scene.setTransform(instance.root,instance.home);
            animateHinges(instance,now,0,std::nullopt);
            if(instance.disc) {
                m_scene.setVisible(instance.disc,false);
                resetDiscPose(instance);
            }
        } else {
            m_scene.setTransform(instance.root,focusTransform(camera));
            animateHinges(instance,now,0,std::nullopt);
            if(instance.disc) {
                m_scene.setVisible(instance.disc,instance.expanded);
                resetDiscPose(instance);
            }
            if(m_state==State::Selected) m_state=State::Focused;
        }
    }
}

void DvdInteractionController::setMotionLevel(motion::MotionLevel level,
                                              const Camera &camera,double now)
{
    m_motionLevel=level;
    // Reduced/Off always settle the logical target; even a same-level call can
    // be used to complete a temporarily pending focus before consuming a queued
    // open request.
    if(level!=motion::MotionLevel::Full)
        settle(now,camera);
}

const DvdInteractionController::ReturnMotion *
DvdInteractionController::motionFor(const DvdCaseInstance &instance) const
{
    const auto it=m_returns.find(instance.stableId);
    if(it==m_returns.end() || it->second.root!=instance.root)
        return nullptr;
    if(!m_scene.node(instance.root)) return nullptr;
    return &it->second;
}

void DvdInteractionController::returnToShelf(double now,float closeSpeed)
{
    if(m_state==State::Returning) return;
    purgeInvalidReturns();
    const auto it=m_cases.find(m_selected);
    if(it==m_cases.end()) return;
    if(immediateMotion()) {
        m_state=State::Returning;
        settle(now,Camera{});
        return;
    }
    const bool closing=needsClose(it->second);
    advanceAnimations(now);
    m_animator.cancel(it->second.root);
    double closeDeadline=now;
    double alignStart=now;
    if(closing) {
        const float speed=std::isfinite(closeSpeed)?std::clamp(closeSpeed,0.1f,10.0f):1.0f;
        const double duration=closeDuration/speed;
        close(it->second,now,duration);
        closeDeadline=now+duration;
        alignStart=closeDeadline;
    }
    registerReturn(it->second,closeDeadline,alignStart,
                   alignmentDuration,insertDuration,closing);
    m_state=State::Returning;
    m_pullingOut=false;
}

void DvdInteractionController::toggleOpen(double now)
{
    const auto it=m_cases.find(m_selected);
    if(it==m_cases.end() || m_state!=State::Focused) return;
    auto &instance=it->second;
    if(immediateMotion()) {
        if(instance.expanded) {
            close(instance,now,0);
            if(instance.disc) m_scene.setVisible(instance.disc,false);
        } else {
            instance.expanded=true;
            instance.backFolded=false;
            if(instance.disc) m_scene.setVisible(instance.disc,true);
            animateHinges(instance,now,0,std::nullopt);
        }
        return;
    }
    if(instance.expanded) {
        close(instance,now,closeDuration);
    } else {
        instance.expanded=true;
        instance.backFolded=false;
        if(instance.disc) m_scene.setVisible(instance.disc,true);
        animateHinges(instance,now,openDuration,Sound::Open);
    }
}

void DvdInteractionController::closeToBack(double now)
{
    const auto it=m_cases.find(m_selected);
    if(it==m_cases.end() || m_state!=State::Focused || !it->second.expanded || !it->second.back) return;
    auto &instance=it->second;
    instance.expanded=false;
    instance.backFolded=true;
    if(immediateMotion()) {
        if(instance.disc) m_scene.setVisible(instance.disc,false);
        animateHinges(instance,now,0,std::nullopt);
        return;
    }
    animateHinges(instance,now,closeDuration,Sound::Close);
}

Transform DvdInteractionController::shelfPose(const DvdCaseInstance &instance) const
{
    auto pose=instance.home;
    if(!immediateMotion() && instance.stableId==m_hovered && instance.stableId!=m_selected)
        pose.translation.setZ(pose.translation.z()+hoverDistance);
    return pose;
}

void DvdInteractionController::setHome(DvdCaseInstance &instance, const Transform &home)
{
    const Transform previousHome=instance.home;
    const float dx=home.translation.x()-previousHome.translation.x();
    instance.home=home;
    if(const auto *motion=motionFor(instance)) {
        if(motion->insertStarted) {
            // Follow the moving slot's world transform so the lateral offset and
            // orientation stay aligned while depth continues monotonically.
            m_animator.retargetFollowingSlot(instance.root,previousHome,home);
        } else if(motion->alignStarted) {
            m_animator.setTarget(instance.root,alignedPose(home));
        }
        // Before alignment starts the trajectory reads the latest home when it
        // begins, and while waiting the frozen pose must not jump to the slot.
        return;
    }
    const bool selected=instance.stableId==m_selected;
    if(m_animator.active(instance.root)) {
        // The pull and return use the moving slot. The presentation pose is
        // fixed in front of the camera.
        if(instance.hoverAnimating) {
            m_animator.setTargetX(instance.root,home.translation.x(),true);
            auto pose=m_scene.node(instance.root)->transform;
            pose.translation.setX(pose.translation.x()+dx);
            m_scene.setTransform(instance.root,pose);
        } else if(!selected || m_pullingOut || m_state==State::Returning) {
            m_animator.setTargetX(instance.root,home.translation.x());
        }
    } else if(!selected) {
        m_scene.setTransform(instance.root,shelfPose(instance));
    }
}

void DvdInteractionController::setDiscHasLocalVideo(DvdCaseInstance &instance,bool hasLocalVideo,double now)
{
    if(instance.hasLocalVideo==hasLocalVideo || !instance.disc) return;
    instance.hasLocalVideo=hasLocalVideo;
    auto pose=instance.discHome;
    // The authored disc normal is X: twist the artwork in its own plane,
    // retaining the model's center, scale and original orientation.
    pose.rotation=QQuaternion::fromAxisAndAngle(1,0,0,hasLocalVideo?0:30)*pose.rotation;
    if(immediateMotion()) {
        m_animator.cancel(instance.disc);
        m_scene.setTransform(instance.disc,pose);
        return;
    }
    m_animator.animateTo(m_scene,instance.disc,pose,now,0.38);
}

void DvdInteractionController::hover(const QString &id,double now,bool playFeedback)
{
    if(immediateMotion()) {
        // Reduced/Off cancel hover pop-out and decorative sound; settle any
        // active hover offset so cases remain on their shelf slots.
        if(!m_hovered.isEmpty()) {
            if(auto previous=m_cases.find(m_hovered);
               previous!=m_cases.end() && previous->first!=m_selected) {
                previous->second.hoverAnimating=false;
                m_animator.cancel(previous->second.root);
                m_scene.setTransform(previous->second.root,previous->second.home);
            }
            m_hovered.clear();
        }
        return;
    }
    QString targetId=id;
    if(!targetId.isEmpty()) {
        if(const auto it=m_cases.find(targetId);
           it==m_cases.end() || motionFor(it->second))
            targetId.clear();
    }
    if(targetId==m_hovered) return;
    if(auto previous=m_cases.find(m_hovered);previous!=m_cases.end() && previous->first!=m_selected) {
        previous->second.hoverAnimating=true;
        if(m_animator.animateTo(m_scene,previous->second.root,previous->second.home,now,hoverInDuration)
            && playFeedback && m_playSound)
            m_playSound(Sound::HoverIn);
    }
    m_hovered=targetId;
    if(auto current=m_cases.find(targetId);current!=m_cases.end() && current->first!=m_selected) {
        current->second.hoverAnimating=true;
        if(m_animator.animateTo(m_scene,current->second.root,shelfPose(current->second),now,hoverOutDuration)
            && playFeedback && m_playSound)
            m_playSound(Sound::HoverOut);
    }
}

std::vector<NodeId> DvdInteractionController::advanceAnimations(double now)
{
    auto finished=m_animator.advance(m_scene,now);
    for(const auto id:finished) {
        if(const auto sound=m_hingeSounds.extract(id);!sound.empty())
            m_playSound(sound.mapped());
    }
    std::erase_if(m_hingeSounds,[this](const auto &cue) { return !m_scene.node(cue.first); });
    return finished;
}

void DvdInteractionController::advance(const Camera &camera,double now)
{
    purgeInvalidReturns();
    const auto it=m_cases.find(m_selected);
    if(m_state==State::Focusing && !m_pullingOut && it!=m_cases.end())
        m_animator.setTarget(it->second.root,focusTransform(camera));
    startDueReturnTracks(now);
    auto finished=advanceAnimations(now);
    flushInsertSounds();
    if(it!=m_cases.end() && std::find(finished.begin(),finished.end(),it->second.root)!=finished.end()) {
        if(m_state==State::Focusing && m_pullingOut) {
            m_pullingOut=false;
            m_animator.animateTo(m_scene,it->second.root,focusTransform(camera),now,focusDuration);
        } else if(m_state==State::Focusing) {
            m_state=State::Focused;
        }
    }
    finishDueReturns(now);
    for(auto &[_,instance]:m_cases) {
        pinFrontHinge(instance);
        if(!instance.expanded && !m_animator.active(instance.back) && !m_animator.active(instance.spine)
            && !m_animator.active(instance.front) && instance.disc) m_scene.setVisible(instance.disc,false);
    }
}

void DvdInteractionController::followCamera(const Camera &camera)
{
    if(m_state==State::Focused)
        if(const auto it=m_cases.find(m_selected);it!=m_cases.end())
            m_scene.setTransform(it->second.root,focusTransform(camera));
}

void DvdInteractionController::reset()
{
    m_animator.clear();
    m_hingeSounds.clear();
    m_returns.clear();
    m_selected.clear();
    m_hovered.clear();
    m_state=State::Idle;
    m_pullingOut=false;
    for(auto &[_,instance]:m_cases) {
        m_scene.setTransform(instance.root,instance.home);
        instance.expanded=false;
        instance.backFolded=false;
        instance.hoverAnimating=false;
        if(instance.disc) m_scene.setVisible(instance.disc,false);
        if(instance.disc) {
            auto pose=instance.discHome;
            pose.rotation=QQuaternion::fromAxisAndAngle(1,0,0,instance.hasLocalVideo?0:30)*pose.rotation;
            m_scene.setTransform(instance.disc,pose);
        }
        for(const auto id:{instance.back,instance.spine,instance.front}) {
            if(const auto *node=m_scene.node(id)) {
                auto transform=node->transform;
                transform.rotation={};
                if(id==instance.back) transform.translation=instance.backHomeTranslation;
                m_scene.setTransform(id,transform);
            }
        }
    }
}

bool DvdInteractionController::active(const DvdCaseInstance &instance) const
{
    return motionFor(instance) || m_animator.active(instance.root) || m_animator.active(instance.spine)
        || m_animator.active(instance.front) || m_animator.active(instance.back);
}
QString DvdInteractionController::stateName(State state)
{
    switch(state) {
    case State::Idle:return QStringLiteral("Idle");
    case State::Selected:return QStringLiteral("Selected");
    case State::Focusing:return QStringLiteral("Focusing");
    case State::Focused:return QStringLiteral("Focused");
    case State::Returning:return QStringLiteral("Returning");
    }
    return {};
}
} // namespace darkeye::dvd_scene
