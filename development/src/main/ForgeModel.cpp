#include "tic/ForgeModel.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace tic
{
    namespace
    {
        constexpr std::size_t kSurfaceVertices = kSectionCount * kWidthSamples;
        constexpr float kMinimumHeight = 0.20F;
        constexpr float kMaximumWidth = 36.0F;
        constexpr float kSectionStep = kBilletLength / static_cast<float>(kSectionCount - 1);

        float SectionY(std::size_t section) noexcept
        {
            return -kBilletLength * 0.5F + static_cast<float>(section) * kSectionStep;
        }

        Vec3 Subtract(Vec3 a, Vec3 b) noexcept
        {
            return {a.x - b.x, a.y - b.y, a.z - b.z};
        }

        Vec3 Cross(Vec3 a, Vec3 b) noexcept
        {
            return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
        }

        float MeanHeight(const std::array<float, kWidthSamples>& heights) noexcept
        {
            double total = 0.5 * (heights.front() + heights.back());
            for (std::size_t j = 1; j + 1 < kWidthSamples; ++j) {
                total += heights[j];
            }
            return static_cast<float>(total / static_cast<double>(kWidthSamples - 1));
        }

        MeshData MakeMesh(const ForgeState& state, bool calculateNormals)
        {
            MeshData mesh;
            mesh.vertices.resize(kSurfaceVertices * 2);
            mesh.indices.reserve(3552);

            for (std::size_t i = 0; i < kSectionCount; ++i) {
                for (std::size_t j = 0; j < kWidthSamples; ++j) {
                    const auto index = i * kWidthSamples + j;
                    const float across = static_cast<float>(j) / static_cast<float>(kWidthSamples - 1) - 0.5F;
                    const float x = state.centerX[i] + across * state.width[i];
                    mesh.vertices[index] = {x, SectionY(i), state.thickness[i] + state.heightOffsets[index]};
                    mesh.vertices[index + kSurfaceVertices] = {x, SectionY(i), 0.0F};
                }
            }

            const auto triangle = [&](std::size_t a, std::size_t b, std::size_t c) {
                mesh.indices.push_back(static_cast<std::uint16_t>(a));
                mesh.indices.push_back(static_cast<std::uint16_t>(b));
                mesh.indices.push_back(static_cast<std::uint16_t>(c));
            };

            for (std::size_t i = 0; i + 1 < kSectionCount; ++i) {
                for (std::size_t j = 0; j + 1 < kWidthSamples; ++j) {
                    const auto a = i * kWidthSamples + j;
                    const auto b = a + 1;
                    const auto c = a + kWidthSamples;
                    const auto d = c + 1;
                    triangle(a, b, c);
                    triangle(b, d, c);
                    triangle(a + kSurfaceVertices, c + kSurfaceVertices, b + kSurfaceVertices);
                    triangle(b + kSurfaceVertices, c + kSurfaceVertices, d + kSurfaceVertices);
                }
                const auto left = i * kWidthSamples;
                const auto nextLeft = left + kWidthSamples;
                triangle(left, nextLeft, left + kSurfaceVertices);
                triangle(nextLeft, nextLeft + kSurfaceVertices, left + kSurfaceVertices);

                const auto right = left + kWidthSamples - 1;
                const auto nextRight = right + kWidthSamples;
                triangle(right, right + kSurfaceVertices, nextRight);
                triangle(nextRight, right + kSurfaceVertices, nextRight + kSurfaceVertices);
            }

            for (std::size_t j = 0; j + 1 < kWidthSamples; ++j) {
                triangle(j, j + kSurfaceVertices, j + 1);
                triangle(j + 1, j + kSurfaceVertices, j + kSurfaceVertices + 1);
                const auto far = (kSectionCount - 1) * kWidthSamples + j;
                triangle(far, far + 1, far + kSurfaceVertices);
                triangle(far + 1, far + kSurfaceVertices + 1, far + kSurfaceVertices);
            }

            if (calculateNormals) {
                mesh.normals.resize(mesh.vertices.size());
                for (std::size_t triangleIndex = 0; triangleIndex < mesh.indices.size(); triangleIndex += 3) {
                    const auto a = mesh.indices[triangleIndex];
                    const auto b = mesh.indices[triangleIndex + 1];
                    const auto c = mesh.indices[triangleIndex + 2];
                    const auto faceNormal = Cross(Subtract(mesh.vertices[b], mesh.vertices[a]), Subtract(mesh.vertices[c], mesh.vertices[a]));
                    for (const auto vertex : {a, b, c}) {
                        mesh.normals[vertex].x += faceNormal.x;
                        mesh.normals[vertex].y += faceNormal.y;
                        mesh.normals[vertex].z += faceNormal.z;
                    }
                }
                for (auto& normal : mesh.normals) {
                    const float length = std::sqrt(normal.x * normal.x + normal.y * normal.y + normal.z * normal.z);
                    if (length > 0.000001F) {
                        normal.x /= length;
                        normal.y /= length;
                        normal.z /= length;
                    } else {
                        normal = {0.0F, 0.0F, 1.0F};
                    }
                }
            }
            return mesh;
        }

        double MeshVolume(const ForgeState& state)
        {
            return MakeMesh(state, false).SignedVolume();
        }

        bool ValidState(const ForgeState& state) noexcept
        {
            for (std::size_t i = 0; i < kSectionCount; ++i) {
                const auto inRange = [](float value, float minimum, float maximum) {
                    return std::isfinite(value) && value >= minimum && value <= maximum;
                };
                if (!inRange(state.centerX[i], -100.0F, 100.0F) ||
                    !inRange(state.width[i], 0.5F, kMaximumWidth) ||
                    !inRange(state.thickness[i], kMinimumHeight, 20.0F) ||
                    !inRange(state.temperature[i], 0.0F, 1.0F) ||
                    !inRange(state.damage[i], 0.0F, 1.0F) ||
                    !inRange(state.roughness[i], 0.0F, 1.0F)) {
                    return false;
                }
                std::array<float, kWidthSamples> offsets{};
                for (std::size_t j = 0; j < kWidthSamples; ++j) {
                    const float offset = state.heightOffsets[i * kWidthSamples + j];
                    if (!inRange(offset, -20.0F, 20.0F) ||
                        !inRange(state.thickness[i] + offset, kMinimumHeight - 0.00001F, 30.0F)) {
                        return false;
                    }
                    offsets[j] = offset;
                }
                if (std::abs(MeanHeight(offsets)) > 0.001F) {
                    return false;
                }
            }
            return true;
        }
    }

    double MeshData::SignedVolume() const
    {
        double volume = 0.0;
        for (std::size_t i = 0; i < indices.size(); i += 3) {
            const auto& a = vertices.at(indices.at(i));
            const auto& b = vertices.at(indices.at(i + 1));
            const auto& c = vertices.at(indices.at(i + 2));
            volume += static_cast<double>(a.x) * (static_cast<double>(b.y) * c.z - static_cast<double>(b.z) * c.y)
                    + static_cast<double>(a.y) * (static_cast<double>(b.z) * c.x - static_cast<double>(b.x) * c.z)
                    + static_cast<double>(a.z) * (static_cast<double>(b.x) * c.y - static_cast<double>(b.y) * c.x);
        }
        return volume / 6.0;
    }

    ForgeModel::ForgeModel() noexcept
    {
        Reset();
    }

    void ForgeModel::Reset() noexcept
    {
        state_ = {};
        state_.width.fill(6.0F);
        state_.thickness.fill(3.0F);
        state_.roughness.fill(0.05F);
    }

    void ForgeModel::Update(float seconds, float heatExposure) noexcept
    {
        std::array<float, kSectionCount> exposure{};
        exposure.fill(heatExposure);
        Update(seconds, exposure);
    }

    void ForgeModel::Update(float seconds, const std::array<float, kSectionCount>& heatExposure) noexcept
    {
        if (!std::isfinite(seconds) || seconds <= 0.0F ||
            !std::all_of(heatExposure.begin(), heatExposure.end(), [](float exposure) { return std::isfinite(exposure); })) {
            return;
        }
        seconds = std::min(seconds, 60.0F);
        while (seconds > 0.00001F) {
            const float step = std::min(seconds, 0.10F);
            auto next = state_.temperature;
            for (std::size_t i = 0; i < kSectionCount; ++i) {
                const float exposure = std::clamp(heatExposure[i], 0.0F, 1.0F);
                const float rate = 0.055F + exposure * 0.225F;
                const float blend = 1.0F - std::exp(-rate * step);
                const float current = state_.temperature[i];
                const float left = state_.temperature[i == 0 ? i : i - 1];
                const float right = state_.temperature[i + 1 == kSectionCount ? i : i + 1];
                const float diffusion = (left + right - 2.0F * current) * 0.18F * step;
                next[i] = std::clamp(current + (exposure - current) * blend + diffusion, 0.0F, 1.0F);
                const float overheat = std::max(0.0F, next[i] - 0.94F) / 0.06F;
                state_.damage[i] = std::clamp(state_.damage[i] + overheat * 0.004F * step, 0.0F, 1.0F);
            }
            state_.temperature = next;
            seconds -= step;
        }
    }

    bool ForgeModel::Strike(Vec3 localPoint, float strength)
    {
        if (!std::isfinite(localPoint.x) || !std::isfinite(localPoint.y) || !std::isfinite(localPoint.z) ||
            !std::isfinite(strength) || strength <= 0.0F || std::abs(localPoint.y) > kBilletLength * 0.5F) {
            return false;
        }
        strength = std::clamp(strength, 0.0F, 1.0F);
        const float sectionCoordinate = (localPoint.y + kBilletLength * 0.5F) / kSectionStep;
        const auto lower = static_cast<std::size_t>(std::floor(sectionCoordinate));
        const auto upper = std::min(lower + 1, kSectionCount - 1);
        const float fraction = sectionCoordinate - static_cast<float>(lower);
        const float center = std::lerp(state_.centerX[lower], state_.centerX[upper], fraction);
        const float width = std::lerp(state_.width[lower], state_.width[upper], fraction);
        if (std::abs(localPoint.x - center) > width * 0.5F) {
            return false;
        }

        const auto before = state_;
        const double originalVolume = MeshVolume(before);
        std::array<bool, kSectionCount> changed{};
        bool anyChanged = false;
        for (std::size_t i = 0; i < kSectionCount; ++i) {
            const float dy = SectionY(i) - localPoint.y;
            if (std::abs(dy) > 3.2F) {
                continue;
            }
            const float alongWeight = std::exp(-0.5F * dy * dy / (1.2F * 1.2F));
            const float warmth = std::clamp((state_.temperature[i] - 0.15F) / 0.50F, 0.0F, 1.0F);
            const float depth = strength * (0.012F + warmth * 0.20F) * alongWeight;
            std::array<float, kWidthSamples> heights{};
            bool sectionChanged = false;
            for (std::size_t j = 0; j < kWidthSamples; ++j) {
                const auto vertex = i * kWidthSamples + j;
                const float x = state_.centerX[i] + (static_cast<float>(j) / static_cast<float>(kWidthSamples - 1) - 0.5F) * state_.width[i];
                const float dx = x - localPoint.x;
                const float acrossWeight = std::abs(dx) > 2.4F ? 0.0F : std::exp(-0.5F * dx * dx / (0.85F * 0.85F));
                const float oldHeight = state_.thickness[i] + state_.heightOffsets[vertex];
                heights[j] = std::max(kMinimumHeight + 0.001F, oldHeight - depth * acrossWeight);
                sectionChanged = sectionChanged || heights[j] < oldHeight - 0.000001F;
            }
            if (!sectionChanged) {
                continue;
            }

            const float meanHeight = MeanHeight(heights);
            const float newWidth = state_.width[i] * state_.thickness[i] / meanHeight;
            if (newWidth > kMaximumWidth) {
                continue;
            }
            state_.width[i] = newWidth;
            state_.thickness[i] = meanHeight;
            for (std::size_t j = 0; j < kWidthSamples; ++j) {
                state_.heightOffsets[i * kWidthSamples + j] = heights[j] - meanHeight;
            }
            const float coldDamage = (1.0F - warmth) * strength * alongWeight * 0.012F;
            state_.damage[i] = std::clamp(state_.damage[i] + coldDamage, 0.0F, 1.0F);
            const float finishChange = strength < 0.35F && warmth > 0.5F ? -0.015F : strength * 0.025F;
            state_.roughness[i] = std::clamp(state_.roughness[i] + finishChange * alongWeight, 0.0F, 1.0F);
            changed[i] = true;
            anyChanged = true;
        }
        if (!anyChanged) {
            return false;
        }

        // A local correction preserves the volume of the actual triangulated mesh.
        auto collapsed = state_;
        for (std::size_t i = 0; i < kSectionCount; ++i) {
            if (changed[i]) {
                collapsed.width[i] = 0.0F;
            }
        }
        const double currentVolume = MeshVolume(state_);
        const double fixedVolume = MeshVolume(collapsed);
        const double denominator = currentVolume - fixedVolume;
        if (denominator <= 0.000001 || !std::isfinite(denominator)) {
            state_ = before;
            return false;
        }
        const float correction = static_cast<float>((originalVolume - fixedVolume) / denominator);
        for (std::size_t i = 0; i < kSectionCount; ++i) {
            if (changed[i]) {
                state_.width[i] *= correction;
            }
        }
        if (!ValidState(state_)) {
            state_ = before;
            return false;
        }
        if (state_.strikeCount != std::numeric_limits<std::uint32_t>::max()) {
            ++state_.strikeCount;
        }
        return true;
    }

    MeshData ForgeModel::BuildMesh() const
    {
        return MakeMesh(state_, true);
    }

    ForgeEvaluation ForgeModel::Evaluate() const
    {
        ForgeEvaluation result{};
        float averageDamage = 0.0F;
        float maximumDamage = 0.0F;
        float averageRoughness = 0.0F;
        double weightedY = 0.0;
        double areaSum = 0.0;
        result.minThickness = std::numeric_limits<float>::max();
        for (std::size_t i = 0; i < kSectionCount; ++i) {
            averageDamage += state_.damage[i];
            maximumDamage = std::max(maximumDamage, state_.damage[i]);
            averageRoughness += state_.roughness[i];
            result.averageTemperature += state_.temperature[i];
            result.maxWidth = std::max(result.maxWidth, state_.width[i]);
            const float weight = i == 0 || i + 1 == kSectionCount ? 0.5F : 1.0F;
            const double area = state_.width[i] * state_.thickness[i] * weight;
            weightedY += area * SectionY(i);
            areaSum += area;
            for (std::size_t j = 0; j < kWidthSamples; ++j) {
                result.minThickness = std::min(result.minThickness, state_.thickness[i] + state_.heightOffsets[i * kWidthSamples + j]);
            }
        }
        averageDamage /= static_cast<float>(kSectionCount);
        averageRoughness /= static_cast<float>(kSectionCount);
        result.averageTemperature /= static_cast<float>(kSectionCount);
        result.integrity = std::clamp(100.0F * (1.0F - 0.75F * maximumDamage - 0.25F * averageDamage), 0.0F, 100.0F);
        result.surfaceQuality = std::clamp(100.0F * (1.0F - averageRoughness), 0.0F, 100.0F);
        result.quality = std::min(result.integrity, result.integrity * 0.80F + result.surfaceQuality * 0.20F);
        result.volume = Volume();
        result.balanceY = areaSum > 0.0 ? static_cast<float>(weightedY / areaSum) : 0.0F;
        return result;
    }

    const ForgeState& ForgeModel::GetState() const noexcept
    {
        return state_;
    }

    bool ForgeModel::SetState(const ForgeState& state) noexcept
    {
        if (!ValidState(state)) {
            return false;
        }
        state_ = state;
        return true;
    }

    float ForgeModel::Volume() const
    {
        return static_cast<float>(MeshVolume(state_));
    }
}
