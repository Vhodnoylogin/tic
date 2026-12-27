#include "tic/VRInput.h"
#include <SKSE/SKSE.h>
#include <Windows.h>
#include <algorithm>
#include <cmath>

namespace tic
{
// Public VRIK plugin API revision 1, through restoreFingers. Only these
// declarations describe the ABI. The implementation and lifetime belong to VRIK.
class VrikInterface
{
  public:
    using Callback = void (*)(int);
    virtual unsigned getBuildNumber() = 0;
    virtual double getSettingDouble(const char*) = 0;
    virtual void setSettingDouble(const char*, double) = 0;
    virtual void getSettingString(const char*, char*, std::size_t) = 0;
    virtual void setSettingString(const char*, const char*) = 0;
    virtual void saveSettings() = 0;
    virtual void restoreSettings() = 0;
    virtual void addGestureAction(Callback, const char*) = 0;
    virtual void beginGestureProfile() = 0;
    virtual void setProfileAction(int, Callback) = 0;
    virtual void endGestureProfile() = 0;
    virtual float getFingerPos(bool, int) = 0;
    virtual void setFingerRange(bool left, float, float, float, float, float, float, float, float, float, float) = 0;
    virtual void restoreFingers(bool left) = 0;

  protected:
    ~VrikInterface() = default;
};

void ToolHands::Connect()
{
    // The interface cannot arbitrate competing finger overrides.
    if (!GetModuleHandleW(L"VRIK.dll") || GetModuleHandleW(L"higgs_vr.dll") || GetModuleHandleW(L"BodySlots.dll"))
    {
        return;
    }
    struct Request
    {
        void* (*query)(unsigned){};
    } request;
    const auto* messages = SKSE::GetMessagingInterface();
    if (!messages || !messages->Dispatch(0xF2AFAEE6, &request, sizeof(request), "VRIK") || !request.query)
    {
        return;
    }
    auto* api = static_cast<VrikInterface*>(request.query(1));
    if (api && api->getBuildNumber() >= 80700)
    {
        api_ = api;
        SKSE::log::info("TIC VRIK tool grip available build={}", api_->getBuildNumber());
    }
}

void ToolHands::Present(Station station, Step step, bool finishedBlade, bool leftHanded)
{
    if (!api_)
    {
        return;
    }
    for (bool left : {false, true})
    {
        auto& previous = applied_[left];
        const auto pose = FingersFor(station, step, finishedBlade, left == leftHanded);
        if (pose == previous)
        {
            continue;
        }
        // Ranges allow some natural movement. Order is thumb through little finger.
        switch (pose)
        {
        case FingerPose::Free:
            api_->restoreFingers(left);
            break;
        case FingerPose::Handle:
            api_->setFingerRange(left, .22F, .34F, .23F, .32F, .16F, .24F, .15F, .23F, .14F, .22F);
            break;
        case FingerPose::Tongs:
            api_->setFingerRange(left, .28F, .39F, .33F, .45F, .26F, .37F, .24F, .36F, .23F, .34F);
            break;
        case FingerPose::Vessel:
            api_->setFingerRange(left, .42F, .54F, .54F, .66F, .51F, .62F, .48F, .60F, .43F, .56F);
            break;
        }
        previous = pose;
        SKSE::log::debug("TIC fingers hand={} pose={}", left ? 'L' : 'R', int(pose));
    }
}

Vec3 Vector(RE::NiPoint3 p)
{
    return {p.x, p.y, p.z};
}
RE::NiPoint3 Point(Vec3 p)
{
    return {p.x, p.y, p.z};
}
RE::NiMatrix3 Axes(Vec3 x, Vec3 y, Vec3 z)
{
    return RE::NiMatrix3(Point(x), Point(y), Point(z)).Transpose();
}

namespace
{
vr::IVRSystem* System()
{
    // Request the ABI matching the compiled header. The game owns OpenVR.
    using Acquire = void* (*)(const char*, vr::EVRInitError*);
    const auto api = GetModuleHandleW(L"openvr_api.dll");
    const auto get = api ? reinterpret_cast<Acquire>(GetProcAddress(api, "VR_GetGenericInterface")) : nullptr;
    if (!get)
    {
        return nullptr;
    }
    vr::EVRInitError error = vr::VRInitError_None;
    auto* system = static_cast<vr::IVRSystem*>(get(vr::IVRSystem_Version, &error));
    return error == vr::VRInitError_None ? system : nullptr;
}
bool PoseValid(const RE::NiTransform& t)
{
    const auto y = t.rotate.GetVectorY(), z = t.rotate.GetVectorZ();
    return Finite(Vector(t.translate)) && std::abs(y.SqrLength() - 1) < 0.04F && std::abs(z.SqrLength() - 1) < 0.04F &&
           std::abs(y.Dot(z)) < 0.04F;
}
} // namespace

bool VRInput::Read(RE::PlayerCharacter& player)
{
    const auto* nodes = player.GetVRNodeData();
    if (!nodes || !nodes->HmdNode || !nodes->LeftWandNode || !nodes->RightWandNode)
    {
        return false;
    }
    head = nodes->HmdNode->world;
    left = nodes->LeftWandNode->world;
    right = nodes->RightWandNode->world;
    if (!PoseValid(head) || !PoseValid(left) || !PoseValid(right) || (head.translate - left.translate).Length() > 190 ||
        (head.translate - right.translate).Length() > 190)
    {
        return false;
    }
    system = System();
    if (!system)
    {
        return false;
    }
    leftID = system->GetTrackedDeviceIndexForControllerRole(vr::TrackedControllerRole_LeftHand);
    rightID = system->GetTrackedDeviceIndexForControllerRole(vr::TrackedControllerRole_RightHand);
    if (leftID == rightID)
    {
        return false;
    }
    const auto read = [&](std::uint32_t id, bool& grip, bool& trigger)
    {
        if (id >= vr::k_unMaxTrackedDeviceCount || id == vr::k_unTrackedDeviceIndex_Hmd)
        {
            return false;
        }
        vr::VRControllerState_t buttons{};
        vr::TrackedDevicePose_t pose{};
        if (!system->GetControllerStateWithPose(vr::TrackingUniverseStanding, id, &buttons, sizeof(buttons), &pose) ||
            !pose.bDeviceIsConnected || !pose.bPoseIsValid || pose.eTrackingResult != vr::TrackingResult_Running_OK)
        {
            return false;
        }
        grip = (buttons.ulButtonPressed & vr::ButtonMaskFromId(vr::k_EButton_Grip)) != 0;
        trigger = (buttons.ulButtonPressed & vr::ButtonMaskFromId(vr::k_EButton_SteamVR_Trigger)) != 0;
        return true;
    };
    bool a{}, b{};
    if (!read(leftID, a, leftTrigger) || !read(rightID, b, rightTrigger))
    {
        return false;
    }
    grips = a && b ? Grips::Both : a || b ? Grips::One : Grips::None;
    return true;
}

void VRInput::Pulse(bool leftHand, unsigned short micros) const
{
    if (system)
    {
        system->TriggerHapticPulse(leftHand ? leftID : rightID, 0, std::min<unsigned short>(micros, 3999));
    }
}

Hand VRInput::Local(const RE::NiTransform& station, bool leftHand, float pitch) const
{
    const auto t = station.Invert() * (leftHand ? left : right);
    const auto f = Vector(t.rotate.GetVectorY()), u = Vector(t.rotate.GetVectorZ());
    return {Vector(t.translate), f * std::cos(pitch) + u * std::sin(pitch), u * std::cos(pitch) - f * std::sin(pitch)};
}
} // namespace tic
