#include "tic/RuntimeMesh.h"

#include "tic/BilletTemplate.h"
#include <RE/N/NiCloningProcess.h>
#include <RE/N/NiStream.h>
#include <fstream>
#include <SKSE/SKSE.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

namespace tic
{
namespace
{
struct DynamicPosition
{
    float x, y, z, tangent;
};
static_assert(sizeof(DynamicPosition) == 16);

template <class Visitor> void Visit(RE::NiAVObject* object, Visitor&& visitor)
{
    if (!object)
    {
        return;
    }
    visitor(object);
    if (auto* node = object->AsNode())
    {
        for (const auto& child : node->GetChildren())
        {
            Visit(child.get(), visitor);
        }
    }
}

RE::NiAVObject* FindNamed(RE::NiNode* root, const char* name)
{
    RE::NiAVObject* result = nullptr;
    Visit(root,
          [&](RE::NiAVObject* object)
          {
              if (!result && object->name == name)
              {
                  result = object;
              }
          });
    return result;
}

bool IsFinite(const Vec3& point)
{
    return std::isfinite(point.x) && std::isfinite(point.y) && std::isfinite(point.z) &&
           std::abs(point.x) < 100000.0F && std::abs(point.y) < 100000.0F && std::abs(point.z) < 100000.0F;
}

RE::NiPoint3 Point(const Vec3& point)
{
    return {point.x, point.y, point.z};
}

void UpdateScene(RE::NiAVObject* object)
{
    RE::NiUpdateData update{};
    update.flags = RE::NiUpdateData::Flag::kDirty;
    object->Update(update);
}
} // namespace

RE::NiPointer<RE::NiNode> LoadIndependentModel(std::string_view modelPath, std::string* error)
{
    if (error)
    {
        error->clear();
    }
    const std::string path(modelPath);
    RE::NiPointer<RE::NiNode> cached;
    const RE::BSModelDB::DBTraits::ArgsType args{};
    SKSE::log::debug("Demand {}", path);
    const auto status = RE::BSModelDB::Demand(path.c_str(), cached, args);
    if (status != RE::BSResource::ErrorCode::kNone || !cached)
    {
        if (error)
        {
            *error = "Cannot load meshes\\" + path;
        }
        return {};
    }

    // Clone with the native two-pass scene protocol, preserving names.
    // A stream roundtrip is unsafe for runtime shader and geometry data.
    SKSE::log::debug("Clone {}", path);
    RE::NiCloningProcess process{};
    process.copyType = 1;
    process.appendChar = '$';
    process.scale = {1, 1, 1};
    RE::NiPointer<RE::NiObject> clone{cached->CreateClone(process)};
    if (clone && clone.get() != cached.get())
    {
        cached->ProcessClone(process);
    }
    auto* clonedRoot = clone ? clone->AsNode() : nullptr;
    if (!clonedRoot || clonedRoot == cached.get())
    {
        if (error)
        {
            *error = "Engine did not create an independent model: " + path;
        }
        return {};
    }
    RE::NiPointer<RE::NiNode> result(clonedRoot);
    SKSE::log::debug("Isolate {}", path);
    bool valid = true;
    Visit(result.get(),
          [&](RE::NiAVObject* object)
          {
              if (!valid)
              {
                  return;
              }
              auto* source = FindNamed(cached.get(), object->name.c_str());
              if (source == object)
              {
                  valid = false;
                  return;
              }
              if (auto* dynamic = object->AsDynamicTriShape())
              {
                  auto* sourceDynamic = source ? source->AsDynamicTriShape() : nullptr;
                  auto& targetData = dynamic->GetDynamicTrishapeRuntimeData();
                  if (sourceDynamic)
                  {
                      auto& sourceData = sourceDynamic->GetDynamicTrishapeRuntimeData();
                      if (targetData.dynamicData && targetData.dynamicData == sourceData.dynamicData)
                      {
                          const auto bytes = sourceData.dataSize;
                          targetData.dynamicData = nullptr;
                          targetData.dataSize = 0;
                          void* independent = RE::NiMalloc(bytes);
                          if (!independent)
                          {
                              valid = false;
                              return;
                          }
                          sourceData.lock.Lock();
                          std::memcpy(independent, sourceData.dynamicData, bytes);
                          sourceData.lock.Unlock();
                          // The cached model owns the shared pointer; only the clone receives this allocation.
                          targetData.dynamicData = independent;
                          targetData.dataSize = bytes;
                      }
                  }
              }

              // Static props are never recoloured. Their immutable materials can
              // safely be shared by the engine. Only the hot billet changes.
              if (!object->AsDynamicTriShape())
              {
                  return;
              }
              auto* geometry = object->AsGeometry();
              auto* sourceGeometry = source ? source->AsGeometry() : nullptr;
              if (!geometry)
              {
                  return;
              }
              auto& data = geometry->GetGeometryRuntimeData();
              auto* sourceProperty =
                  sourceGeometry ? sourceGeometry->GetGeometryRuntimeData().shaderProperty.get() : nullptr;
              if (data.shaderProperty && data.shaderProperty.get() == sourceProperty)
              {
                  RE::NiCloningProcess material{};
                  material.copyType = 1;
                  material.scale = {1, 1, 1};
                  RE::NiPointer<RE::NiObject> shaderClone{data.shaderProperty->CreateClone(material)};
                  if (shaderClone && shaderClone.get() != sourceProperty)
                  {
                      data.shaderProperty->ProcessClone(material);
                  }
                  if (!shaderClone || shaderClone.get() == sourceProperty)
                  {
                      valid = false;
                      return;
                  }
                  data.shaderProperty.reset(static_cast<RE::BSShaderProperty*>(shaderClone.get()));
              }
              auto* lighting = geometry->lightingShaderProp_cast();
              auto* sourceLighting = sourceGeometry ? sourceGeometry->lightingShaderProp_cast() : nullptr;
              if (lighting && lighting->emissiveColor && sourceLighting &&
                  lighting->emissiveColor == sourceLighting->emissiveColor)
              {
                  const auto color = *lighting->emissiveColor;
                  lighting->emissiveColor = nullptr;
                  auto* independent = RE::NiAlloc<RE::NiColor>(1);
                  if (!independent)
                  {
                      valid = false;
                      return;
                  }
                  *independent = color;
                  lighting->emissiveColor = independent;
              }
          });
    if (!valid)
    {
        if (error)
        {
            *error = "Cannot isolate model instance data: " + path;
        }
        return {};
    }
    SKSE::log::debug("Update {}", path);
    UpdateScene(result.get());
    return result;
}

RuntimeMesh::~RuntimeMesh()
{
    Detach();
}

bool RuntimeMesh::Attach(RE::NiNode* parent, const MeshData& mesh, std::string_view modelPath)
{
    Detach();
    error_.clear();
    if (!parent)
    {
        error_ = "No parent scene node";
        return false;
    }
    if (REL::Module::IsVR())
    {
        // VR's mesh loader cannot read our SE unskinned dynamic stream.
        // Keep a permanent pivot for the tongs and replace only its surface.
        std::ifstream file("Data\\meshes\\TIC\\billetvr.nif", std::ios::binary | std::ios::ate);
        const auto length = file.tellg();
        if (!file || length <= 0 || length > 65536)
        {
            error_ = "Missing or invalid VR billet template";
            return false;
        }
        vrTemplate_.resize(static_cast<std::size_t>(length));
        file.seekg(0);
        if (!file.read(vrTemplate_.data(), length))
        {
            error_ = "Cannot read VR billet template";
            return false;
        }
        root_.reset(RE::NiNode::Create(2));
        if (!root_ || !UpdateVR(mesh))
        {
            Detach();
            return false;
        }
        parent_.reset(parent);
        parent_->AttachChild(root_.get(), true);
        UpdateScene(root_.get());
        return true;
    }
    root_ = LoadIndependentModel(modelPath, &error_);
    if (!root_)
    {
        return false;
    }
    auto* object = FindNamed(root_.get(), "TICBillet");
    auto* dynamic = object ? object->AsDynamicTriShape() : nullptr;
    if (!dynamic)
    {
        error_ = "billet.nif has no BSDynamicTriShape named TICBillet";
        root_.reset();
        return false;
    }
    shape_.reset(dynamic);
    if (!Update(mesh))
    {
        shape_.reset();
        root_.reset();
        return false;
    }
    parent_.reset(parent);
    parent_->AttachChild(root_.get(), true);
    UpdateScene(root_.get());
    return true;
}

bool RuntimeMesh::UpdateVR(const MeshData& mesh)
{
    auto buffer = vrTemplate_;
    if (!FitVRTemplate(buffer, mesh))
    {
        error_ = "VR billet template layout or topology mismatch";
        return false;
    }
    // VR 1.4.15 NiStream::ctor/dtor from SKSEVR NiSerialization.h, using
    // the VR Address Library. Game stream owns its roots until destruction.
    struct Stream
    {
        alignas(16) std::byte storage[sizeof(RE::NiStream)]{};
        RE::NiStream* value{};
        Stream()
        {
            static REL::Relocation<RE::NiStream* (*)(RE::NiStream*)> make{REL::ID(68971)};
            value = make(reinterpret_cast<RE::NiStream*>(storage));
        }
        ~Stream()
        {
            static REL::Relocation<void (*)(RE::NiStream*)> destroy{REL::ID(68972)};
            if (value)
            {
                destroy(value);
            }
        }
    };
    Stream stream;
    if (!stream.value || !stream.value->Load2(buffer.data(), buffer.size()))
    {
        error_ = "VR failed to read deformed billet";
        return false;
    }
    const auto& roots = stream.value->topObjects;
    auto* node = roots.size() == 1 && roots.begin() && roots[0] ? roots[0]->AsNode() : nullptr;
    auto* part = node ? FindNamed(node, "TICBilletVR") : nullptr;
    auto* surface = part ? part->AsGeometry() : nullptr;
    if (!surface || !surface->lightingShaderProp_cast() || node->parent)
    {
        error_ = "Invalid VR billet scene";
        return false;
    }
    if (vrModel_)
    {
        root_->DetachChild(vrModel_.get());
    }
    vrModel_.reset(node);
    vrSurface_.reset(surface);
    root_->AttachChild(node, true);
    mesh_ = mesh;
    UpdateScene(root_.get());
    error_.clear();
    SKSE::log::debug("TIC VR billet surface refreshed, {} vertices", mesh.vertices.size());
    return true;
}

bool RuntimeMesh::Update(const MeshData& mesh)
{
    if (vrModel_)
    {
        return UpdateVR(mesh);
    }
    if (!shape_)
    {
        error_ = "No billet mesh attached";
        return false;
    }
    const auto& triangleData = shape_->GetTrishapeRuntimeData();
    auto& dynamic = shape_->GetDynamicTrishapeRuntimeData();
    const auto requiredBytes = mesh.vertices.size() * sizeof(DynamicPosition);
    if (mesh.vertices.empty() || mesh.vertices.size() != triangleData.vertexCount ||
        mesh.indices.size() != static_cast<std::size_t>(triangleData.triangleCount) * 3 || !dynamic.dynamicData ||
        requiredBytes > dynamic.dataSize)
    {
        error_ = "Billet NIF topology or dynamic position buffer does not match ForgeModel";
        return false;
    }
    RE::NiPoint3 minimum = Point(mesh.vertices.front());
    RE::NiPoint3 maximum = minimum;
    for (const auto& vertex : mesh.vertices)
    {
        if (!IsFinite(vertex))
        {
            error_ = "ForgeModel contains invalid positions";
            return false;
        }
        minimum.x = std::min(minimum.x, vertex.x);
        minimum.y = std::min(minimum.y, vertex.y);
        minimum.z = std::min(minimum.z, vertex.z);
        maximum.x = std::max(maximum.x, vertex.x);
        maximum.y = std::max(maximum.y, vertex.y);
        maximum.z = std::max(maximum.z, vertex.z);
    }
    for (const auto index : mesh.indices)
    {
        if (index >= mesh.vertices.size())
        {
            error_ = "ForgeModel contains an invalid triangle index";
            return false;
        }
    }
    dynamic.lock.Lock();
    auto* positions = static_cast<DynamicPosition*>(dynamic.dynamicData);
    for (std::size_t index = 0; index < mesh.vertices.size(); ++index)
    {
        positions[index].x = mesh.vertices[index].x;
        positions[index].y = mesh.vertices[index].y;
        positions[index].z = mesh.vertices[index].z;
    }
    dynamic.lock.Unlock();

    auto& bound = shape_->GetModelData().modelBound;
    bound.center = (minimum + maximum) * 0.5F;
    float radiusSquared = 0.0F;
    for (const auto& vertex : mesh.vertices)
    {
        radiusSquared = std::max(radiusSquared, (Point(vertex) - bound.center).SqrLength());
    }
    bound.radius = std::sqrt(radiusSquared) + 0.5F;
    mesh_ = mesh;
    UpdateScene(root_.get());
    error_.clear();
    return true;
}

void RuntimeMesh::SetTransform(const RE::NiTransform& transform)
{
    if (root_)
    {
        root_->local = transform;
        UpdateScene(root_.get());
    }
}

void RuntimeMesh::SetHeat(float heat, bool quenched)
{
    if ((!shape_ && !vrSurface_) || !std::isfinite(heat))
    {
        return;
    }
    auto* lighting = vrSurface_ ? vrSurface_->lightingShaderProp_cast() : shape_->lightingShaderProp_cast();
    if (lighting && lighting->emissiveColor)
    {
        const auto glow = std::clamp((heat - 0.20F) / 0.80F, 0.0F, 1.0F);
        // Separate the cooled steel visually from the dark iron face of the anvil.
        lighting->emissiveColor->red = quenched ? 0.16F : 0.05F + 0.95F * glow;
        lighting->emissiveColor->green = quenched ? 0.19F : 0.04F + glow * glow * 0.36F;
        lighting->emissiveColor->blue = quenched ? 0.21F : 0.03F + glow * glow * glow * 0.01F;
        lighting->emissiveMult = 3.0F;
    }
}

void RuntimeMesh::Detach()
{
    if (root_ && root_->parent)
    {
        root_->parent->DetachChild(root_.get());
    }
    shape_.reset();
    vrSurface_.reset();
    vrModel_.reset();
    vrTemplate_.clear();
    root_.reset();
    parent_.reset();
    mesh_ = {};
}

bool RuntimeMesh::Raycast(const RE::NiPoint3& worldOrigin, const RE::NiPoint3& worldDirection, Vec3& localHit,
                          float& distance) const
{
    if (!root_ || mesh_.indices.empty() || worldDirection.SqrLength() < 0.000001F)
    {
        return false;
    }
    const auto inverse = root_->world.Invert();
    const auto origin = inverse * worldOrigin;
    const auto direction = (inverse.rotate * worldDirection) * inverse.scale;
    float nearest = std::numeric_limits<float>::max();
    bool found = false;
    for (std::size_t i = 0; i + 2 < mesh_.indices.size(); i += 3)
    {
        const auto a = Point(mesh_.vertices[mesh_.indices[i]]);
        const auto edge1 = Point(mesh_.vertices[mesh_.indices[i + 1]]) - a;
        const auto edge2 = Point(mesh_.vertices[mesh_.indices[i + 2]]) - a;
        const auto cross = direction.Cross(edge2);
        const auto determinant = edge1.Dot(cross);
        if (std::abs(determinant) < 0.000001F)
        {
            continue;
        }
        const auto inverseDeterminant = 1.0F / determinant;
        const auto offset = origin - a;
        const auto u = offset.Dot(cross) * inverseDeterminant;
        if (u < 0.0F || u > 1.0F)
        {
            continue;
        }
        const auto other = offset.Cross(edge1);
        const auto v = direction.Dot(other) * inverseDeterminant;
        if (v < 0.0F || u + v > 1.0F)
        {
            continue;
        }
        const auto t = edge2.Dot(other) * inverseDeterminant;
        if (t >= 0.0F && t < nearest)
        {
            nearest = t;
            found = true;
        }
    }
    if (found)
    {
        const auto hit = origin + direction * nearest;
        localHit = {hit.x, hit.y, hit.z};
        distance = nearest;
    }
    return found;
}
} // namespace tic
