#pragma once

#include "tic/ForgeModel.h"

#include <RE/Skyrim.h>

#include <string>
#include <string_view>

namespace tic
{
RE::NiPointer<RE::NiNode> LoadIndependentModel(std::string_view modelPath, std::string* error = nullptr);

class RuntimeMesh
{
  public:
    RuntimeMesh() = default;
    ~RuntimeMesh();
    RuntimeMesh(const RuntimeMesh&) = delete;
    RuntimeMesh& operator=(const RuntimeMesh&) = delete;

    bool Attach(RE::NiNode* parent, const MeshData& mesh, std::string_view modelPath = "TIC\\billet.nif");
    bool Update(const MeshData& mesh);
    void SetTransform(const RE::NiTransform& transform);
    void SetHeat(float heat, bool quenched = false);
    void Detach();
    bool Raycast(const RE::NiPoint3& worldOrigin, const RE::NiPoint3& worldDirection, Vec3& localHit,
                 float& distance) const;

    [[nodiscard]] const MeshData& Mesh() const noexcept { return mesh_; }
    [[nodiscard]] RE::NiNode* GetNode() const noexcept { return root_.get(); }
    [[nodiscard]] RE::BSDynamicTriShape* GetShape() const noexcept { return shape_.get(); }
    [[nodiscard]] const std::string& LastError() const noexcept { return error_; }

  private:
    bool UpdateVR(const MeshData& mesh);
    std::vector<char> vrTemplate_;
    RE::NiPointer<RE::NiNode> vrModel_;
    RE::NiPointer<RE::BSGeometry> vrSurface_;
    RE::NiPointer<RE::NiNode> parent_;
    RE::NiPointer<RE::NiNode> root_;
    RE::NiPointer<RE::BSDynamicTriShape> shape_;
    MeshData mesh_;
    std::string error_;
};
} // namespace tic
