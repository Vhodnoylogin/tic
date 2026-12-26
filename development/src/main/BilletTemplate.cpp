#include "tic/BilletTemplate.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <string_view>

namespace tic
{
bool FitVRTemplate(std::span<char> bytes, const MeshData& mesh)
{
    constexpr std::uint16_t vertices = kSectionCount * kWidthSamples * 2;
    constexpr std::uint16_t triangles = 1184;
    constexpr std::size_t stride = 28;
    constexpr std::uint32_t dataSize = stride * vertices + triangles * 6;
    static_assert(sizeof(Vec3) == 12);
    const std::string_view data(bytes.data(), bytes.size());
    if (mesh.vertices.size() != vertices || mesh.indices.size() != triangles * 3 ||
        !data.starts_with("Gamebryo File Format, Version 20.2.0.7\n") || !data.contains("TICBilletVR") ||
        !data.substr(0, 512).contains("BSFadeNode") || !data.contains("BSTriShape") ||
        data.contains("BSDynamicTriShape"))
    {
        return false;
    }
    // Stream 100, one BSTriShape, full precision XYZ/UV/N/T without skinning.
    constexpr std::uint64_t desc = 0x0041B00000650407ULL;
    const std::string_view descriptor(reinterpret_cast<const char*>(&desc), sizeof(desc));
    const auto at = data.find(descriptor);
    if (at == data.npos || at < 28 || at > 1024 || data.size() < at + 16 + dataSize + 4 ||
        data.find(descriptor, at + 1) != data.npos)
    {
        return false;
    }
    auto* header = bytes.data() + at;
    auto* positions = header + 16;
    if (std::memcmp(header + 8, &triangles, 2) || std::memcmp(header + 10, &vertices, 2) ||
        std::memcmp(header + 12, &dataSize, 4) ||
        std::memcmp(positions + vertices * stride, mesh.indices.data(), triangles * 6))
    {
        return false;
    }
    // Do not reuse the original model bound after repeated deformation.
    Vec3 low = mesh.vertices.front(), high = low;
    for (const auto& p : mesh.vertices)
    {
        if (!(std::abs(p.x) < 256 && std::abs(p.y) < 256 && std::abs(p.z) < 256))
        {
            return false;
        }
        low = {std::min(low.x, p.x), std::min(low.y, p.y), std::min(low.z, p.z)};
        high = {std::max(high.x, p.x), std::max(high.y, p.y), std::max(high.z, p.z)};
    }
    const Vec3 centre{(low.x + high.x) / 2, (low.y + high.y) / 2, (low.z + high.z) / 2};
    const float radius = std::hypot(high.x - centre.x, high.y - centre.y, high.z - centre.z) + 0.5F;
    std::memcpy(header - 28, &centre, sizeof(centre));
    std::memcpy(header - 16, &radius, sizeof(radius));
    for (const auto& v : mesh.vertices)
    {
        std::memcpy(positions, &v, sizeof(v));
        positions += stride;
    }
    return true;
}
} // namespace tic
