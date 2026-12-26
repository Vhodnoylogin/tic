#include "tic/VRInput.h"
#include <Windows.h>
#include <algorithm>
#include <cmath>

namespace tic
{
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
