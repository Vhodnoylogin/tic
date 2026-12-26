#pragma once
#include "tic/Workshop.h"
#include <RE/Skyrim.h>
#include <openvr.h>

namespace tic
{
struct VRInput
{
    RE::NiTransform head{}, left{}, right{};
    Grips grips{};
    bool leftTrigger{}, rightTrigger{};
    std::uint32_t leftID{}, rightID{};
    vr::IVRSystem* system{};

    bool Read(RE::PlayerCharacter& player);
    void Pulse(bool leftHand, unsigned short micros) const;
    Hand Local(const RE::NiTransform& station, bool leftHand, float pitch) const;
};

Vec3 Vector(RE::NiPoint3 point);
RE::NiPoint3 Point(Vec3 point);
RE::NiMatrix3 Axes(Vec3 x, Vec3 y, Vec3 z);
} // namespace tic
