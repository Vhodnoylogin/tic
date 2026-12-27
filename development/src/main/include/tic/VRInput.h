#pragma once
#include "tic/Workshop.h"
#include <RE/Skyrim.h>
#include <openvr.h>

namespace tic
{
class VrikInterface;
class ToolHands
{
  public:
    void Connect();
    void Present(Station station, Step step, bool finishedBlade, bool leftHanded);
    void Release() { Present(Station::None, Step::Base, false, false); }

  private:
    VrikInterface* api_{};
    std::array<FingerPose, 2> applied_{};
};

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
