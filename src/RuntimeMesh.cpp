#include "tic/RuntimeMesh.h"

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

        template <class Visitor>
        void Visit(RE::NiAVObject* object, Visitor&& visitor)
        {
            if (!object) {
                return;
            }
            visitor(object);
            if (auto* node = object->AsNode()) {
                for (const auto& child : node->GetChildren()) {
                    Visit(child.get(), visitor);
                }
            }
        }

        RE::NiAVObject* FindNamed(RE::NiNode* root, const char* name)
        {
            RE::NiAVObject* result = nullptr;
            Visit(root, [&](RE::NiAVObject* object) {
                if (!result && object->name == name) {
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
            return { point.x, point.y, point.z };
        }

        void UpdateScene(RE::NiAVObject* object)
        {
            RE::NiUpdateData update{};
            update.flags = RE::NiUpdateData::Flag::kDirty;
            object->Update(update);
        }
    }

    RE::NiPointer<RE::NiNode> LoadIndependentModel(std::string_view modelPath, std::string* error)
    {
        if (error) {
            error->clear();
        }
        const std::string path(modelPath);
        RE::NiPointer<RE::NiNode> cached;
        const RE::BSModelDB::DBTraits::ArgsType args{};
        const auto status = RE::BSModelDB::Demand(path.c_str(), cached, args);
        if (status != RE::BSResource::ErrorCode::kNone || !cached) {
            if (error) {
                *error = "Cannot load meshes\\" + path;
            }
            return {};
        }

        RE::NiPointer<RE::NiObject> clone;
        cached->CreateDeepCopy(clone);
        auto* clonedRoot = clone ? clone->AsNode() : nullptr;
        if (!clonedRoot || clonedRoot == cached.get()) {
            if (error) {
                *error = "Engine did not create an independent model: " + path;
            }
            return {};
        }
        RE::NiPointer<RE::NiNode> result(clonedRoot);
        bool valid = true;
        Visit(result.get(), [&](RE::NiAVObject* object) {
            if (!valid) {
                return;
            }
            auto* source = FindNamed(cached.get(), object->name.c_str());
            if (source == object) {
                valid = false;
                return;
            }
            if (auto* dynamic = object->AsDynamicTriShape()) {
                auto* sourceDynamic = source ? source->AsDynamicTriShape() : nullptr;
                auto& targetData = dynamic->GetDynamicTrishapeRuntimeData();
                if (sourceDynamic) {
                    auto& sourceData = sourceDynamic->GetDynamicTrishapeRuntimeData();
                    if (targetData.dynamicData && targetData.dynamicData == sourceData.dynamicData) {
                        const auto bytes = sourceData.dataSize;
                        targetData.dynamicData = nullptr;
                        targetData.dataSize = 0;
                        void* independent = RE::NiMalloc(bytes);
                        if (!independent) {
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

            auto* geometry = object->AsGeometry();
            auto* sourceGeometry = source ? source->AsGeometry() : nullptr;
            if (!geometry) {
                return;
            }
            auto& data = geometry->GetGeometryRuntimeData();
            auto* sourceProperty = sourceGeometry ? sourceGeometry->GetGeometryRuntimeData().shaderProperty.get() : nullptr;
            if (data.shaderProperty && data.shaderProperty.get() == sourceProperty) {
                RE::NiPointer<RE::NiObject> shaderClone;
                data.shaderProperty->CreateDeepCopy(shaderClone);
                if (!shaderClone || shaderClone.get() == sourceProperty) {
                    valid = false;
                    return;
                }
                data.shaderProperty.reset(static_cast<RE::BSShaderProperty*>(shaderClone.get()));
            }
            auto* lighting = geometry->lightingShaderProp_cast();
            auto* sourceLighting = sourceGeometry ? sourceGeometry->lightingShaderProp_cast() : nullptr;
            if (lighting && lighting->emissiveColor && sourceLighting && lighting->emissiveColor == sourceLighting->emissiveColor) {
                const auto color = *lighting->emissiveColor;
                lighting->emissiveColor = nullptr;
                auto* independent = RE::NiAlloc<RE::NiColor>(1);
                if (!independent) {
                    valid = false;
                    return;
                }
                *independent = color;
                lighting->emissiveColor = independent;
            }
        });
        if (!valid) {
            if (error) {
                *error = "Cannot isolate model instance data: " + path;
            }
            return {};
        }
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
        if (!parent) {
            error_ = "No parent scene node";
            return false;
        }
        root_ = LoadIndependentModel(modelPath, &error_);
        if (!root_) {
            return false;
        }
        auto* object = FindNamed(root_.get(), "TICBillet");
        auto* dynamic = object ? object->AsDynamicTriShape() : nullptr;
        if (!dynamic) {
            error_ = "billet.nif has no BSDynamicTriShape named TICBillet";
            root_.reset();
            return false;
        }
        shape_.reset(dynamic);
        if (!Update(mesh)) {
            shape_.reset();
            root_.reset();
            return false;
        }
        parent_.reset(parent);
        parent_->AttachChild(root_.get(), true);
        UpdateScene(root_.get());
        return true;
    }

    bool RuntimeMesh::Update(const MeshData& mesh)
    {
        if (!shape_) {
            error_ = "No billet mesh attached";
            return false;
        }
        const auto& triangleData = shape_->GetTrishapeRuntimeData();
        auto& dynamic = shape_->GetDynamicTrishapeRuntimeData();
        const auto requiredBytes = mesh.vertices.size() * sizeof(DynamicPosition);
        if (mesh.vertices.empty() || mesh.vertices.size() != triangleData.vertexCount ||
            mesh.indices.size() != static_cast<std::size_t>(triangleData.triangleCount) * 3 ||
            !dynamic.dynamicData || requiredBytes > dynamic.dataSize) {
            error_ = "Billet NIF topology or dynamic position buffer does not match ForgeModel";
            return false;
        }
        RE::NiPoint3 minimum = Point(mesh.vertices.front());
        RE::NiPoint3 maximum = minimum;
        for (const auto& vertex : mesh.vertices) {
            if (!IsFinite(vertex)) {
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
        for (const auto index : mesh.indices) {
            if (index >= mesh.vertices.size()) {
                error_ = "ForgeModel contains an invalid triangle index";
                return false;
            }
        }
        dynamic.lock.Lock();
        auto* positions = static_cast<DynamicPosition*>(dynamic.dynamicData);
        for (std::size_t index = 0; index < mesh.vertices.size(); ++index) {
            positions[index].x = mesh.vertices[index].x;
            positions[index].y = mesh.vertices[index].y;
            positions[index].z = mesh.vertices[index].z;
        }
        dynamic.lock.Unlock();

        auto& bound = shape_->GetModelData().modelBound;
        bound.center = (minimum + maximum) * 0.5F;
        float radiusSquared = 0.0F;
        for (const auto& vertex : mesh.vertices) {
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
        if (root_) {
            root_->local = transform;
            UpdateScene(root_.get());
        }
    }

    void RuntimeMesh::SetHeat(float heat)
    {
        if (!shape_ || !std::isfinite(heat)) {
            return;
        }
        auto* lighting = shape_->lightingShaderProp_cast();
        if (lighting && lighting->emissiveColor) {
            const auto glow = std::clamp((heat - 0.20F) / 0.80F, 0.0F, 1.0F);
            lighting->emissiveColor->red = glow;
            lighting->emissiveColor->green = glow * glow * 0.40F;
            lighting->emissiveColor->blue = glow * glow * glow * 0.04F;
            lighting->emissiveMult = 3.0F;
        }
    }

    void RuntimeMesh::Detach()
    {
        if (root_ && root_->parent) {
            root_->parent->DetachChild(root_.get());
        }
        shape_.reset();
        root_.reset();
        parent_.reset();
        mesh_ = {};
    }

    bool RuntimeMesh::Raycast(const RE::NiPoint3& worldOrigin, const RE::NiPoint3& worldDirection, Vec3& localHit, float& distance) const
    {
        if (!shape_ || mesh_.indices.empty() || worldDirection.SqrLength() < 0.000001F) {
            return false;
        }
        const auto inverse = shape_->world.Invert();
        const auto origin = inverse * worldOrigin;
        const auto direction = (inverse.rotate * worldDirection) * inverse.scale;
        float nearest = std::numeric_limits<float>::max();
        bool found = false;
        for (std::size_t i = 0; i + 2 < mesh_.indices.size(); i += 3) {
            const auto a = Point(mesh_.vertices[mesh_.indices[i]]);
            const auto edge1 = Point(mesh_.vertices[mesh_.indices[i + 1]]) - a;
            const auto edge2 = Point(mesh_.vertices[mesh_.indices[i + 2]]) - a;
            const auto cross = direction.Cross(edge2);
            const auto determinant = edge1.Dot(cross);
            if (std::abs(determinant) < 0.000001F) {
                continue;
            }
            const auto inverseDeterminant = 1.0F / determinant;
            const auto offset = origin - a;
            const auto u = offset.Dot(cross) * inverseDeterminant;
            if (u < 0.0F || u > 1.0F) {
                continue;
            }
            const auto other = offset.Cross(edge1);
            const auto v = direction.Dot(other) * inverseDeterminant;
            if (v < 0.0F || u + v > 1.0F) {
                continue;
            }
            const auto t = edge2.Dot(other) * inverseDeterminant;
            if (t >= 0.0F && t < nearest) {
                nearest = t;
                found = true;
            }
        }
        if (found) {
            const auto hit = origin + direction * nearest;
            localHit = { hit.x, hit.y, hit.z };
            distance = nearest;
        }
        return found;
    }
}
