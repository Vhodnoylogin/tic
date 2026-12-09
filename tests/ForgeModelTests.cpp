#include "tic/ForgeModel.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <limits>
#include <map>
#include <stdexcept>
#include <string>
#include <type_traits>

namespace
{
    void Require(bool condition, const char* message)
    {
        if (!condition) {
            throw std::runtime_error(message);
        }
    }

    bool Near(float a, float b, float tolerance = 0.0001F)
    {
        return std::abs(a - b) <= tolerance;
    }

    void Export(const tic::MeshData& mesh, const char* path)
    {
        std::ofstream out(path);
        Require(out.good(), "Cannot create mesh export");
        out.precision(9);
        out << "{\"vertices\":[";
        for (std::size_t i = 0; i < mesh.vertices.size(); ++i) {
            const auto& p = mesh.vertices[i];
            if (i != 0) out << ',';
            out << '[' << p.x << ',' << p.y << ',' << p.z << ']';
        }
        out << "],\"normals\":[";
        for (std::size_t i = 0; i < mesh.normals.size(); ++i) {
            const auto& n = mesh.normals[i];
            if (i != 0) out << ',';
            out << '[' << n.x << ',' << n.y << ',' << n.z << ']';
        }
        out << "],\"indices\":[";
        for (std::size_t i = 0; i < mesh.indices.size(); ++i) {
            if (i != 0) out << ',';
            out << mesh.indices[i];
        }
        out << "]}\n";
        Require(out.good(), "Cannot finish mesh export");
    }

    void CheckMesh(const tic::MeshData& mesh)
    {
        Require(mesh.vertices.size() == 594, "Fixed vertex count changed");
        Require(mesh.normals.size() == mesh.vertices.size(), "Normal count mismatch");
        Require(mesh.indices.size() == 3552, "Fixed triangle count changed");
        for (const auto index : mesh.indices) {
            Require(index < mesh.vertices.size(), "Mesh index out of bounds");
        }
        for (const auto& vertex : mesh.vertices) {
            Require(std::isfinite(vertex.x) && std::isfinite(vertex.y) && std::isfinite(vertex.z), "Non-finite vertex");
            Require(vertex.z >= 0.0F && std::abs(vertex.y) <= 18.001F && std::abs(vertex.x) <= 118.0F, "Mesh outside allowed bounds");
        }
        for (const auto& normal : mesh.normals) {
            const float length = std::sqrt(normal.x * normal.x + normal.y * normal.y + normal.z * normal.z);
            Require(std::isfinite(length) && Near(length, 1.0F, 0.001F), "Invalid normal");
        }
        std::map<std::pair<std::uint16_t, std::uint16_t>, std::pair<int, int>> edges;
        for (std::size_t i = 0; i < mesh.indices.size(); i += 3) {
            for (std::size_t j = 0; j < 3; ++j) {
                const auto a = mesh.indices[i + j];
                const auto b = mesh.indices[i + (j + 1) % 3];
                Require(a != b, "Degenerate triangle edge");
                const auto ordered = std::minmax(a, b);
                auto& edge = edges[{ordered.first, ordered.second}];
                ++edge.first;
                edge.second += a < b ? 1 : -1;
            }
        }
        for (const auto& [edge, usage] : edges) {
            (void)edge;
            Require(usage.first == 2 && usage.second == 0, "Mesh is not a consistently oriented closed manifold");
        }
    }

    void RunTests()
    {
        static_assert(std::is_trivially_copyable_v<tic::ForgeState>);
        tic::ForgeModel cold;
        tic::ForgeModel hot;
        Require(Near(cold.Volume(), 648.0F, 0.001F), "Initial volume should be 6*36*3");
        CheckMesh(cold.BuildMesh());

        hot.Update(8.0F, 1.0F);
        const float heated = hot.Evaluate().averageTemperature;
        Require(heated > 0.85F && heated < 0.94F, "Heating did not reach the working range");
        Require(Near(cold.Evaluate().averageTemperature, 0.0F), "Heating changed an independent instance");
        const auto before = hot.GetState();
        Require(hot.Strike({1.5F, 0.0F, 3.0F}, 0.8F), "Hot strike rejected");
        Require(cold.Strike({1.5F, 0.0F, 3.0F}, 0.8F), "Cold strike rejected");
        const auto& after = hot.GetState();
        Require(after.strikeCount == 1, "Strike count incorrect");
        Require(Near(after.width.front(), before.width.front()), "Strike changed distant section");
        Require(after.heightOffsets[16 * 9 + 6] < after.heightOffsets[16 * 9 + 2], "Strike was not localized across the width");
        Require(hot.Evaluate().minThickness < cold.Evaluate().minThickness - 0.08F, "Hot and cold deformation do not differ");
        Require(cold.Evaluate().integrity < hot.Evaluate().integrity, "Cold forging did not accumulate damage");
        Require(Near(hot.Volume(), 648.0F, 0.01F), "Single strike did not conserve volume");

        for (int i = 0; i < 150; ++i) {
            const float x = static_cast<float>(i % 7 - 3) * 0.55F;
            const float y = static_cast<float>(i % 21 - 10) * 1.1F;
            (void)hot.Strike({x, y, 3.0F}, 0.7F);
        }
        Require(Near(hot.Volume(), 648.0F, 0.04F), "Repeated strikes lost volume");
        CheckMesh(hot.BuildMesh());

        tic::ForgeModel restored;
        const auto saved = hot.GetState();
        Require(restored.SetState(saved), "Valid saved state rejected");
        Require(restored.GetState().heightOffsets == saved.heightOffsets, "State roundtrip changed the surface");
        Require(restored.GetState().temperature == saved.temperature && restored.GetState().strikeCount == saved.strikeCount, "State roundtrip lost process state");
        Require(restored.BuildMesh().indices == hot.BuildMesh().indices, "Roundtrip changed topology");
        Require(Near(restored.Volume(), hot.Volume()), "State roundtrip changed volume");

        auto invalid = saved;
        invalid.width[0] = std::numeric_limits<float>::quiet_NaN();
        Require(!restored.SetState(invalid), "NaN save data accepted");
        invalid = saved;
        invalid.heightOffsets[0] = -100.0F;
        Require(!restored.SetState(invalid), "Impossible surface accepted");
        Require(restored.GetState().heightOffsets == saved.heightOffsets, "Invalid restore changed the current state");
        Require(!restored.Strike({100.0F, 0.0F, 0.0F}, 1.0F), "Strike outside billet accepted");
        Require(!restored.Strike({0.0F, 100.0F, 0.0F}, 1.0F), "Longitudinal miss accepted");

        const float priorCooling = hot.Evaluate().averageTemperature;
        hot.Update(5.0F, 0.0F);
        Require(hot.Evaluate().averageTemperature < priorCooling - 0.1F, "Cooling had no effect");
        tic::ForgeModel overheated;
        overheated.Update(60.0F, 1.0F);
        Require(overheated.Evaluate().integrity < 95.0F, "Excessive heating did not damage material");
        const auto safe = overheated.GetState();
        overheated.Update(std::numeric_limits<float>::quiet_NaN(), 1.0F);
        Require(overheated.GetState().temperature == safe.temperature, "NaN timestep damaged simulation");

        tic::ForgeModel partiallyHeated;
        std::array<float, tic::kSectionCount> exposure{};
        for (std::size_t i = 12; i <= 20; ++i) {
            exposure[i] = 1.0F;
        }
        partiallyHeated.Update(8.0F, exposure);
        const auto localHeat = partiallyHeated.GetState().temperature;
        Require(localHeat[16] > 0.85F && localHeat.front() < 0.01F, "Partial heating was not spatially local");
        Require(localHeat[11] > 0.05F && localHeat[10] < localHeat[11], "Heat did not conduct beyond the fire boundary");
        exposure.fill(0.0F);
        partiallyHeated.Update(2.0F, exposure);
        const auto localCooling = partiallyHeated.GetState().temperature;
        Require(localCooling[16] < localHeat[16], "Exposed section did not cool after leaving the fire");
        Require(localCooling[10] > localHeat[10], "Heat did not continue spreading through cooler sections");
        exposure[0] = std::numeric_limits<float>::quiet_NaN();
        partiallyHeated.Update(1.0F, exposure);
        Require(partiallyHeated.GetState().temperature == localCooling, "Invalid exposure partially changed simulation");
        std::cout << "All ForgeModel tests passed (locality, heat, volume, mesh, independent state, restore validation).\n";
    }
}

int main(int argc, char** argv)
{
    try {
        if (argc == 3 && std::string(argv[1]) == "--export") {
            Export(tic::ForgeModel{}.BuildMesh(), argv[2]);
            return EXIT_SUCCESS;
        }
        RunTests();
        return EXIT_SUCCESS;
    } catch (const std::exception& error) {
        std::cerr << "ForgeModel test failure: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
