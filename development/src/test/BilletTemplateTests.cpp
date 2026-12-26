#include "tic/BilletTemplate.h"
#include "tic/Workshop.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string_view>

namespace
{
using namespace tic;

void Check(bool ok, const char* reason)
{
    if (!ok)
    {
        throw std::runtime_error(reason);
    }
}

void TestTemplate(const char* path)
{
    std::ifstream file(path, std::ios::binary);
    Check(bool(file), "Missing generated VR NIF");
    const std::vector<char> initial((std::istreambuf_iterator<char>(file)), {});
    auto bytes = initial;
    ForgeModel model;
    auto mesh = StockMesh(model);
    Check(FitVRTemplate(bytes, mesh), "Original template rejected");

    // Locate the vertex stream by its original leading XYZ instead of
    // reusing the adapter's own descriptor lookup or constants.
    const auto* start = reinterpret_cast<const char*>(&mesh.vertices.front());
    auto pos = std::search(initial.begin(), initial.end(), start, start + sizeof(Vec3));
    Check(pos != initial.end(), "Cannot locate vertex positions");
    const auto vertexStart = std::size_t(pos - initial.begin());
    Check(vertexStart >= 44 && vertexStart + mesh.vertices.size() * 28 + mesh.indices.size() * 2 < bytes.size(),
          "Invalid stride");
    for (int i = 0; i < 150; ++i)
    {
        model.Update(0.04F, 1);
    }
    for (int i = 0; i < 30; ++i)
    {
        Check(model.Strike({0, float(i - 15), 3}, 0.55F), "Strike failed");
        mesh = StockMesh(model);
        Check(FitVRTemplate(bytes, mesh), "Deformed mesh rejected");
        Vec3 centre{};
        float radius{};
        std::memcpy(&centre, bytes.data() + vertexStart - 44, sizeof(centre));
        std::memcpy(&radius, bytes.data() + vertexStart - 32, sizeof(radius));
        auto masked = bytes;
        std::copy_n(initial.begin() + vertexStart - 44, 16, masked.begin() + vertexStart - 44);
        for (const auto& point : mesh.vertices)
        {
            const auto offset = vertexStart + std::size_t(&point - mesh.vertices.data()) * 28;
            Check(std::memcmp(bytes.data() + offset, &point, sizeof(point)) == 0, "Position mismatch");
            Check(Distance(centre, point) < radius, "Wrong local bound");
            std::copy_n(initial.begin() + offset, sizeof(point), masked.begin() + offset);
        }
        Check(masked == initial, "Non-position vertex data, triangles or material changed");
    }
    Check(bytes != initial, "No visible deformation");
    for (const auto product : {Product::Dagger, Product::Sword})
    {
        Check(FitVRTemplate(bytes, StockMesh(model, product)), "Finished blade rejected");
    }
    auto broken = initial;
    constexpr std::string_view root = "BSFadeNode";
    const auto where = std::search(broken.begin(), broken.end(), root.begin(), root.end());
    Check(where != broken.end(), "VR fade root missing");
    *where = '?';
    Check(!FitVRTemplate(broken, mesh), "Missing fade root accepted");
    broken = initial;
    broken[vertexStart + 28 * mesh.vertices.size()] ^= 1;
    Check(!FitVRTemplate(broken, mesh), "Reordered indices accepted");
    Check(!FitVRTemplate(std::span<char>(bytes).first(500), mesh), "Truncation accepted");
    mesh.vertices[3].x = std::numeric_limits<float>::quiet_NaN();
    Check(!FitVRTemplate(bytes, mesh), "Non-finite position accepted");
}
} // namespace

int main(int argc, char** argv)
{
    try
    {
        Check(argc == 2, "Specify the generated VR template path");
        TestTemplate(argv[1]);
        std::cout << "TIC billet VR readback passed.\n";
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
