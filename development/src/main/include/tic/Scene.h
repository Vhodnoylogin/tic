#pragma once
#include "tic/VRInput.h"
#include "tic/RuntimeMesh.h"

namespace tic
{
class Scene
{
  public:
    using Node = RE::NiPointer<RE::NiNode>;
    Node root;
    RuntimeMesh stock;
    bool Open(Station kind, RE::NiNode* parent, const RE::NiTransform& anchor, const ForgeModel& model, Product blade,
              const Brewing& brewing, float fireX);
    void DisplayBlade();
    void Close();
    void Inspect(RE::PlayerCharacter& player) const;
    void Present(float dt);
    void Splash() { wave_ = 0; }
    void StrikeAt(Vec3 point, float intensity);
    void PlaceStock(const Placement& pose);
    void Hammer(const Hand& hand);
    void Aim(std::optional<Vec3> target);
    void MarkGap(const Placement& pose, std::optional<Vec3> point);
    void Brew(const Brewing& brewing, Utensil tool, const RE::NiMatrix3& rotation);
    void Sound(std::uint32_t id, Vec3 local, float pitch = 1) const;

  private:
    Node Add(const char* name, Vec3 location = {});
    Node hammer_, guide_, second_, baseLiquid_, infusion_, vial_, pieces_, whole_, ground_;
    Node funnel_, receiver_;
    std::array<Node, 4> portions_{}, streams_{}, bubbles_{};
    std::array<Node, 3> ripples_{};
    float wave_{1}, bathX_{}, elapsed_{};
    std::array<Node, 8> tools_{}, sparks_{};
    float age_{1}, strength_{};
    Vec3 hit_{};
};
} // namespace tic
