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
    const QVector3D pivot(-0.006707f,0,-0.000293f);
    const auto anchor=camera.position()+cameraRotation.rotatedVector(
        {m_focusHorizontalOffset,focusVerticalOffset,-m_focusDistance});
    result.translation=anchor-result.rotation.rotatedVector(pivot);
    return result;
}

bool DvdInteractionController::select(const QString &id,const Camera &,double now)
{
    const auto it=m_cases.find(id);
    if(it==m_cases.end()) return false;
    if(id==m_selected && m_state!=State::Returning) return true;
    if(const auto previous=m_cases.find(m_selected);previous!=m_cases.end()) {
        close(previous->second,now,closeDuration);
        m_animator.animateTo(m_scene,previous->second.root,previous->second.home,now,alignmentDuration+insertDuration);
    }
    if(m_hovered!=id) hover({},now);
    m_selected=id;
    m_waitingForClose=false;
    m_inserting=false;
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
    animateHinges(instance,now,duration,needsCloseSound?std::optional{Sound::Close}:std::nullopt);
}

void DvdInteractionController::animateHinges(DvdCaseInstance &instance,double now,double duration,
                                             std::optional<Sound> sound)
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
            if(m_animator.animateTo(m_scene,id,transform,now,duration)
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

void DvdInteractionController::beginReturn(DvdCaseInstance &instance,double now)
{
    auto aligned=instance.home;
    aligned.translation.setZ(aligned.translation.z()+0.14f);
    m_animator.animateTo(m_scene,instance.root,aligned,now,alignmentDuration);
    m_alignmentDeadline=now+alignmentDuration;
    m_waitingForClose=false;
    m_inserting=false;
}

void DvdInteractionController::returnToShelf(double now,float closeSpeed)
{
    if(m_state==State::Returning) return;
    const auto it=m_cases.find(m_selected);
    if(it==m_cases.end()) return;
    const bool closing=it->second.expanded || it->second.backFolded
        || m_animator.active(it->second.back) || m_animator.active(it->second.spine)
        || m_animator.active(it->second.front);
    advanceAnimations(now);
    m_animator.cancel(it->second.root);
    m_inserting=false;
    if(closing) {
        const float speed=std::isfinite(closeSpeed)?std::clamp(closeSpeed,0.1f,10.0f):1.0f;
        const double duration=closeDuration/speed;
        close(it->second,now,duration);
        m_closeDeadline=now+duration;
        m_waitingForClose=true;
    } else {
        beginReturn(it->second,now);
    }
    m_state=State::Returning;
    m_pullingOut=false;
}

void DvdInteractionController::toggleOpen(double now)
{
    const auto it=m_cases.find(m_selected);
    if(it==m_cases.end() || m_state!=State::Focused) return;
    auto &instance=it->second;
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
    animateHinges(instance,now,closeDuration,Sound::Close);
}

Transform DvdInteractionController::shelfPose(const DvdCaseInstance &instance) const
{
    auto pose=instance.home;
    if(instance.stableId==m_hovered && instance.stableId!=m_selected)
        pose.translation.setZ(pose.translation.z()+hoverDistance);
    return pose;
}

void DvdInteractionController::setHome(DvdCaseInstance &instance, const Transform &home)
{
    const float dx=home.translation.x()-instance.home.translation.x();
    instance.home=home;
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
    m_animator.animateTo(m_scene,instance.disc,pose,now,0.38);
}

void DvdInteractionController::hover(const QString &id,double now,bool playFeedback)
{
    if(id==m_hovered) return;
    if(auto previous=m_cases.find(m_hovered);previous!=m_cases.end() && previous->first!=m_selected) {
        previous->second.hoverAnimating=true;
        if(m_animator.animateTo(m_scene,previous->second.root,previous->second.home,now,hoverInDuration)
            && playFeedback && m_playSound)
            m_playSound(Sound::HoverIn);
    }
    m_hovered=id;
    if(auto current=m_cases.find(id);current!=m_cases.end() && current->first!=m_selected) {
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
    const auto it=m_cases.find(m_selected);
    if(m_state==State::Focusing && !m_pullingOut && it!=m_cases.end())
        m_animator.setTarget(it->second.root,focusTransform(camera));
    auto finished=advanceAnimations(now);
    if(m_waitingForClose && it!=m_cases.end() && now>=m_closeDeadline) {
        beginReturn(it->second,m_closeDeadline);
        const auto returned=advanceAnimations(now);
        finished.insert(finished.end(),returned.begin(),returned.end());
    }
    if(m_state==State::Returning && !m_waitingForClose && !m_inserting
        && it!=m_cases.end() && now>=m_alignmentDeadline) {
        // Finish rotation/alignment outside the shelf, then slide straight in.
        m_inserting=true;
        m_animator.animateTo(m_scene,it->second.root,it->second.home,m_alignmentDeadline,insertDuration);
        if(m_playSound) m_playSound(Sound::Insert);
        const auto inserted=advanceAnimations(now);
        finished.insert(finished.end(),inserted.begin(),inserted.end());
    }
    if(it!=m_cases.end() && std::find(finished.begin(),finished.end(),it->second.root)!=finished.end()) {
        if(m_state==State::Returning && m_inserting && !m_animator.active(it->second.root)) {
            m_selected.clear();
            m_state=State::Idle;
        } else if(m_state==State::Focusing && m_pullingOut) {
            m_pullingOut=false;
            m_animator.animateTo(m_scene,it->second.root,focusTransform(camera),now,focusDuration);
        } else if(m_state==State::Focusing) {
            m_state=State::Focused;
        }
    }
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
    m_selected.clear();
    m_hovered.clear();
    m_state=State::Idle;
    m_pullingOut=false;
    m_waitingForClose=false;
    m_inserting=false;
    m_closeDeadline=0;
    m_alignmentDeadline=0;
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
    return m_animator.active(instance.root) || m_animator.active(instance.spine)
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
