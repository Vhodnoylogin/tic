#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace tic
{
    inline constexpr std::size_t kSectionCount = 33;
    inline constexpr std::size_t sections = kSectionCount;
    inline constexpr std::size_t kWidthSamples = 9;
    inline constexpr float kBilletLength = 36.0F;

    struct Vec3
    {
        float x{};
        float y{};
        float z{};
    };

    struct MeshData
    {
        std::vector<Vec3> vertices;
        std::vector<Vec3> normals;
        std::vector<std::uint16_t> indices;
        [[nodiscard]] double SignedVolume() const;
    };

    struct ForgeState
    {
        std::array<float, kSectionCount> centerX{};
        // Full width and mean full thickness, in Skyrim units. The underside is Z=0.
        std::array<float, kSectionCount> width{};
        std::array<float, kSectionCount> thickness{};
        // 0 is ambient; 1 is the forge equilibrium temperature, not degrees Celsius.
        std::array<float, kSectionCount> temperature{};
        std::array<float, kSectionCount> damage{};
        std::array<float, kSectionCount> roughness{};
        // Top-surface offsets have zero trapezoidal mean within each section.
        std::array<float, kSectionCount * kWidthSamples> heightOffsets{};
        std::uint32_t strikeCount{};
    };

    struct ForgeEvaluation
    {
        float quality{};
        float integrity{};
        float surfaceQuality{};
        float averageTemperature{};
        float volume{};
        float minThickness{};
        float maxWidth{};
        float balanceY{};
    };

    class ForgeModel
    {
    public:
        ForgeModel() noexcept;

        void Reset() noexcept;
        void Update(float seconds, float heatExposure) noexcept;
        void Update(float seconds, const std::array<float, kSectionCount>& heatExposure) noexcept;
        [[nodiscard]] bool Strike(Vec3 localPoint, float strength);
        [[nodiscard]] MeshData BuildMesh() const;
        [[nodiscard]] ForgeEvaluation Evaluate() const;
        [[nodiscard]] const ForgeState& GetState() const noexcept;
        [[nodiscard]] bool SetState(const ForgeState& state) noexcept;
        [[nodiscard]] float Volume() const;

    private:
        ForgeState state_{};
    };
}
