#include "tic/Workshop.h"
#include <algorithm>
#include <cmath>

namespace tic
{
namespace
{
// Skyrim.esm. Each pair shares both effects. Only ordinary Wine has two
// interchangeable base records. Water comes from the workshop itself.
constexpr std::array<FormulaData, static_cast<size_t>(Formula::Count)> formulas{{
    {0x77E1C, 0x4B0BA, 0, 0, "",
     {{{Product::Heal, 0x3EADD, "Restore health I"},
       {Product::StrongHeal, 0x3EADE, "Restore health II"},
       {Product::Fortify, 0x3EAF2, "Fortify health I"},
       {Product::StrongFortify, 0x3EAF4, "Fortify health II"}}}},
    {0x77E1D, 0x3AD61, 0x3133C, 0xC5348, "magicka_",
     {{{Product::RestoreMagicka, 0x3EAE0, "Restore magicka I"},
       {Product::StrongRestoreMagicka, 0x3EAE1, "Restore magicka II"},
       {Product::FortifyMagicka, 0x3EAF7, "Fortify magicka I"},
       {Product::StrongFortifyMagicka, 0x3EAFA, "Fortify magicka II"}}}},
    {0x4DA73, 0x6BC0A, 0x34C5D, 0, "stamina_",
     {{{Product::RestoreStamina, 0x3EAE5, "Restore stamina I"},
       {Product::StrongRestoreStamina, 0x39BE8, "Restore stamina II"},
       {Product::FortifyStamina, 0x3EAFD, "Fortify stamina I"},
       {Product::StrongFortifyStamina, 0x3EB00, "Fortify stamina II"}}}},
}};
} // namespace

const FormulaData& FormulaFor(Formula formula)
{
    return formulas.at(static_cast<size_t>(formula));
}

Recipe Ingredients(Product product)
{
    if (product == Product::Dagger)
    {
        return {0x5ACE4, 1, 0x800E4, 0x1397E, "Iron dagger"};
    }
    if (product == Product::Sword)
    {
        return {0x5ACE4, 2, 0x800E4, 0x12EB7, "Iron sword"};
    }
    for (size_t i = 0; i < formulas.size(); ++i)
    {
        const auto& f = formulas[i];
        for (const auto& bottle : f.bottles)
        {
            if (bottle.product == product)
            {
                return {f.first, 1, f.second, bottle.output, bottle.name, static_cast<Formula>(i)};
            }
        }
    }
    return {};
}

Payment Plan(const Recipe& recipe, Supplies available)
{
    Payment payment{};
    payment.firstMissing = std::max(0, static_cast<int>(recipe.count) - std::max(0, available.first));
    payment.secondMissing = available.second < 1;
    if (recipe.formula != Formula::Count)
    {
        const auto& f = FormulaFor(recipe.formula);
        if (f.liquid)
        {
            payment.liquid = available.liquid > 0 ? f.liquid : available.alternative > 0 ? f.alternative : 0;
            payment.liquidMissing = !payment.liquid;
        }
    }
    return payment;
}

FingerPose FingersFor(Station station, Step step, bool finishedBlade, bool toolHand)
{
    if (station == Station::Forge)
    {
        if (!toolHand)
        {
            return FingerPose::Tongs;
        }
        return finishedBlade ? FingerPose::Free : FingerPose::Handle;
    }
    if (station != Station::Alchemy || !toolHand || step >= Step::Filter)
    {
        return FingerPose::Free;
    }
    return step == Step::Base || step == Step::AddPetals || step == Step::AddMeal ? FingerPose::Vessel
                                                                                 : FingerPose::Handle;
}

Vec3 operator+(Vec3 a, Vec3 b)
{
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}
Vec3 operator-(Vec3 a, Vec3 b)
{
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}
Vec3 operator*(Vec3 a, float n)
{
    return {a.x * n, a.y * n, a.z * n};
}
float Dot(Vec3 a, Vec3 b)
{
    return a.x * b.x + a.y * b.y + a.z * b.z;
}
float Distance(Vec3 a, Vec3 b)
{
    return std::sqrt(Dot(a - b, a - b));
}
bool Finite(Vec3 v)
{
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

void EntryGesture::Interrupt()
{
    *this = {};
}
Station EntryGesture::Update(Grips grips, float height, float dt)
{
    if (!std::isfinite(height) || !std::isfinite(dt) || dt <= 0 || dt > 0.1F)
    {
        Interrupt();
    }
    else if (Pending())
    {
        // On Vive, a held grip may temporarily lower the camera for sneaking.
        // Place the bench only after both grips are up and tracking has settled.
        if ((held_ += dt) > 5 || (released_ > 0 && grips != Grips::None))
        {
            Interrupt();
        }
        else if (grips == Grips::None && (released_ += dt) >= 0.18F)
        {
            const auto selected = pending_;
            Interrupt();
            latched_ = false;
            return selected;
        }
    }
    else if (grips == Grips::None)
    {
        Interrupt();
        latched_ = false;
    }
    else if (grips == Grips::One)
    {
        // Grips need not go down simultaneously. After a completed or
        // interrupted gesture, only releasing both hands can re-arm entry.
        held_ = 0;
        choice_ = Station::None;
    }
    else if (!latched_)
    {
        const auto mode = height > 12 ? Station::Forge : height < -12 ? Station::Alchemy : Station::None;
        if (choice_ != mode)
        {
            held_ = 0;
        }
        choice_ = mode;
        if (mode != Station::None && (held_ += dt) >= 1.2F)
        {
            pending_ = mode;
        }
    }
    return Station::None;
}

std::optional<HoldProgress> FinishInput::Progress() const
{
    if (!armed_ || !ready_ || chord_ || held_ <= 0)
    {
        return std::nullopt;
    }
    // Refresh the HUD at most ten times per confirmation. Only Complete
    // can report success after the inventory exchange.
    return HoldProgress{lastPrimary_, std::min(9, int(held_ * 10 / choiceSeconds)) * 10};
}

Intent FinishInput::Update(bool primary, bool secondary, bool ready, float dt)
{
    if (!(dt > 0 && dt <= 0.1F))
    {
        Interrupt();
        return Intent::Block;
    }
    if (ready && !ready_)
    {
        armed_ = false;
    }
    ready_ = ready;
    if (!primary && !secondary)
    {
        const bool resume = warned_;
        armed_ = true;
        chord_ = warned_ = false;
        held_ = 0;
        return resume ? Intent::Resume : Intent::Play;
    }
    if (!armed_)
    {
        return Intent::Block;
    }
    if (primary && secondary)
    {
        if (!chord_)
        {
            held_ = 0;
        }
        chord_ = true;
        held_ += dt;
        if (held_ >= 2.0F)
        {
            armed_ = false;
            return Intent::Clear;
        }
        if (!warned_ && held_ >= 0.35F)
        {
            warned_ = true;
            return Intent::Warn;
        }
        return Intent::Block;
    }
    if (chord_)
    {
        // Breaking the chord cancels it until *both* controls are released.
        armed_ = false;
        return Intent::Block;
    }
    if (!ready)
    {
        return Intent::Play;
    }
    if (lastPrimary_ != primary)
    {
        held_ = 0;
    }
    lastPrimary_ = primary;
    if ((held_ += dt) < choiceSeconds)
    {
        return Intent::Block;
    }
    armed_ = false;
    return primary ? Intent::Craft : Intent::Practice;
}

Vec3 Placement::StationPoint(Vec3 p) const
{
    if (reversed)
    {
        p.x = -p.x;
        p.z = 3 - p.z;
    }
    const float c = std::cos(yaw), s = std::sin(yaw);
    return base + Vec3{p.x * c + p.y * s, p.y * c - p.x * s, p.z};
}
Vec3 Placement::StockPoint(Vec3 p) const
{
    p = p - base;
    const float c = std::cos(yaw), s = std::sin(yaw);
    Vec3 local{p.x * c - p.y * s, p.y * c + p.x * s, p.z};
    if (reversed)
    {
        local.x = -local.x;
        local.z = 3 - local.z;
    }
    return local;
}

MeshData StockMesh(const ForgeModel& model, Product finished)
{
    // Split the model's local reduction equally between faces, centred on the
    // tongs. This affine shear along each vertex column preserves volume.
    auto mesh = model.BuildMesh();
    const auto half = mesh.vertices.size() / 2;
    for (std::size_t i = 0; i < half; ++i)
    {
        const float shift = (3 - mesh.vertices[i].z) * 0.5F;
        mesh.vertices[i].z += shift;
        mesh.vertices[i + half].z += shift;
    }
    if (finished != Product::Dagger && finished != Product::Sword)
    {
        return mesh;
    }
    // Only the cooled result gets a tang and bevel. Keep the player's
    // hammer marks and the original indexing used by both runtime meshes.
    const double volume = mesh.SignedVolume();
    const bool sword = finished == Product::Sword;
    const float pointStart = sword ? .80F : .56F;
    for (std::size_t i = 0; i < half; ++i)
    {
        const float u = float(i / kWidthSamples) / (kSectionCount - 1);
        const float v = std::abs(2 * float(i % kWidthSamples) / (kWidthSamples - 1) - 1);
        const float shoulder = std::clamp((u - .12F) * 24, 0.0F, 1.0F);
        const float point = std::max(0.0F, (u - pointStart) / (1 - pointStart));
        const float width = (.40F + .60F * shoulder) * (1.0F - .94F * point * point);
        const float bevel = 1 - .81F * shoulder * v * v * v * v;
        for (auto j : {i, i + half})
        {
            auto& p = mesh.vertices[j];
            p.x *= width;
            p.y = -18 + u * (sword ? 46.0F : 37.0F);
            p.z = 1.5F + (p.z - 1.5F) * bevel;
        }
    }
    // A uniform correction across the width preserves the original volume.
    const double shaped = mesh.SignedVolume();
    if (std::abs(shaped) < 0.0001 || !std::isfinite(shaped))
    {
        return StockMesh(model);
    }
    const float correction = float(volume / shaped);
    for (auto& p : mesh.vertices)
    {
        p.x *= correction;
    }
    return mesh;
}

Placement HoldTongs(const Hand& hand, bool reversed)
{
    // The pivot is 17 behind the stock centre; grip a further 23 along the handles.
    const float yaw = std::atan2(hand.forward.x, hand.forward.y);
    Vec3 p = hand.grip + Vec3{40 * std::sin(yaw), 40 * std::cos(yaw), -1.5F};
    p.z = std::max(0.0F, p.z);
    if (OnAnvil(p) && p.z <= 3.0F)
    {
        p.z = 0;
    }
    return {p, yaw, reversed};
}
Vec3 HammerFace(const Hand& hand)
{
    return hand.grip + hand.forward * 20 - hand.up * 7;
}
bool OnAnvil(Vec3 p)
{
    return std::abs(p.x) <= 12 && std::abs(p.y) <= 28;
}

std::array<float, kSectionCount> Exposure(const ForgeState& state, const Placement& pose, float fireX)
{
    std::array<float, kSectionCount> result{};
    const float height = std::clamp((16 - pose.base.z) / 9, 0.0F, 1.0F);
    for (std::size_t i = 0; i < result.size(); ++i)
    {
        const auto p =
            pose.StationPoint({state.centerX[i], kBilletLength * (float(i) / (kSectionCount - 1) - 0.5F), 0});
        result[i] = height * std::clamp((22 - std::max(std::abs(p.x - fireX), std::abs(p.y))) / 4, 0.0F, 1.0F);
    }
    return result;
}

namespace
{
Vec3 Cross(Vec3 a, Vec3 b)
{
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
std::optional<Vec3> Contact(Vec3 a, Vec3 b, const MeshData& mesh, bool reversed)
{
    // Sweep the face centre over the actual triangulated surface, excluding side walls.
    const auto direction = b - a;
    float best = 2;
    for (std::size_t i = 0; i + 2 < mesh.indices.size(); i += 3)
    {
        const auto p = mesh.vertices[mesh.indices[i]];
        const auto u = mesh.vertices[mesh.indices[i + 1]] - p;
        const auto v = mesh.vertices[mesh.indices[i + 2]] - p;
        const float nz = u.x * v.y - u.y * v.x;
        if ((reversed ? -nz : nz) <= 0.00001F)
        {
            continue;
        }
        const auto h = Cross(direction, v);
        const float det = Dot(u, h);
        if (det < 0.00001F)
        {
            continue;
        }
        const auto r = a - p;
        const auto q = Cross(r, u);
        const float x = Dot(r, h) / det, y = Dot(direction, q) / det, t = Dot(v, q) / det;
        if (x >= 0 && y >= 0 && x + y <= 1 && t >= 0 && t <= 1)
        {
            best = std::min(best, t);
        }
    }
    if (best > 1)
    {
        return {};
    }
    return a + direction * best;
}
} // namespace

std::optional<Blow> Swing::Sample(const Hand& hammer, const Placement& pose, const MeshData& mesh, float dt)
{
    const Vec3 face = HammerFace(hammer);
    if (!Finite(face) || !std::isfinite(dt) || dt <= 0 || dt > 0.09F || !OnAnvil(pose.base) || pose.base.z > 0.25F ||
        hammer.up.z < 0.45F)
    {
        Interrupt();
        return {};
    }
    const Vec3 from = last_;
    last_ = face;
    cooldown_ = std::max(0.0F, cooldown_ - dt);
    const bool continuous = valid_ && Distance(from, face) < std::min(40.0F, dt * 850 + 2);
    valid_ = true;
    if (!continuous)
    {
        raised_ = false;
    }
    if (face.z > 10 && cooldown_ == 0)
    {
        raised_ = true;
    }
    if (!continuous || !raised_ || face.z > 5 || face.z >= from.z)
    {
        return {};
    }
    const auto hit = Contact(pose.StockPoint(from), pose.StockPoint(face), mesh, pose.reversed);
    if (!hit)
    {
        return {};
    }
    raised_ = false;
    cooldown_ = 0.16F;
    const float speed = (from.z - face.z) / dt;
    if (speed < 25 || !OnAnvil(pose.StationPoint(*hit)))
    {
        return {};
    }
    return Blow{*hit, std::clamp(speed / 220, 0.18F, 1.0F)};
}

bool Forging::Restore(const Work& data)
{
    if (data.reversed > 1 || data.sword > 1 || data.quenched > 1 || data.steady > data.hotHits ||
        !std::all_of(data.energy.begin(), data.energy.end(), [](float n) { return n >= 0 && n <= 10; }))
    {
        return false;
    }
    float credited = 0;
    std::uint32_t zones = 0;
    for (float n : data.energy)
    {
        if (data.quenched && n < (data.sword ? 1.25F : 0.5F))
        {
            return false;
        }
        credited += n;
        if (n > 0)
        {
            ++zones;
        }
    }
    if (zones > data.hotHits || credited > data.hotHits + 0.2F * data.steady + 0.001F)
    {
        return false;
    }
    work = data;
    Interrupt();
    return true;
}
void Forging::Interrupt()
{
    immersion = 0;
    interval = 10;
}
Impression Forging::Record(Vec3 p, float force, const ForgeState& state)
{
    const int i = std::clamp(int(std::lround((p.y / 36 + 0.5F) * 32)), 0, 32);
    const float heat = state.temperature[i];
    const int zone = std::clamp(int((p.y + 18) / 12), 0, 2) + 3 * work.reversed;
    const bool worked = heat >= 0.45F && heat <= 0.95F;
    const bool timed = worked && interval >= 0.42F && interval <= 1.12F;
    if (worked)
    {
        ++work.hotHits;
        if (timed)
        {
            ++work.steady;
        }
        auto& n = work.energy[zone];
        n = std::min(10.0F, n + force * (timed ? 1.2F : 1.0F));
    }
    interval = 0;
    return {worked, timed, zone, heat};
}
float Forging::Zone(int i) const
{
    return std::min(1.0F, work.energy[i] / (work.sword ? 1.25F : 0.50F));
}
float Forging::Progress() const
{
    float total = 0;
    for (int i = 0; i < 6; ++i)
    {
        total += Zone(i);
    }
    return total / 6;
}
namespace
{
struct Reduction
{
    float depth, target;
};
Reduction Measure(const ForgeState& state, int i, bool sword)
{
    const auto first = state.heightOffsets.begin() + i * kWidthSamples;
    const float depth = 3 - state.thickness[i] - *std::min_element(first, first + kWidthSamples);
    return {depth, (sword ? 0.13F : 0.08F) * (0.75F + float(i) / 64)};
}
} // namespace

float Forging::Fit(const ForgeState& state) const
{
    // The sword needs a longer worked area. Score each section by its actual
    // deepest reduction and reject a sharp trough from repeated blows in one spot.
    float sum = 0;
    const int begin = work.sword ? 1 : 6;
    for (int i = begin; i <= 31; ++i)
    {
        const auto [depth, target] = Measure(state, i, work.sword != 0);
        sum += std::clamp(depth / target, 0.0F, 1.0F) * std::clamp((1.8F - depth) / 0.8F, 0.0F, 1.0F);
    }
    return 100 * sum / (32 - begin);
}
std::optional<Vec3> Forging::Gap(const ForgeState& state) const
{
    if (work.quenched || Progress() < 1 || Fit(state) >= RequiredFit())
    {
        return {};
    }
    // Aim inside the largest continuous gap. A deep trough also loses Fit,
    // but hitting it again could only make that penalty worse.
    int length = 0, best = 0, centre = 0;
    for (int i = work.sword ? 1 : 6; i <= 31; ++i)
    {
        const auto [depth, target] = Measure(state, i, work.sword != 0);
        length = depth < target ? length + 1 : 0;
        if (length > best)
        {
            best = length;
            centre = i - length / 2;
        }
    }
    if (!best)
    {
        return {};
    }
    const float top = state.thickness[centre] + state.heightOffsets[centre * kWidthSamples + kWidthSamples / 2];
    const float y = kBilletLength * (float(centre) / (kSectionCount - 1) - .5F);
    const float shift = (3 - top) * .5F; // StockMesh distributes the reduction over both faces.
    return Vec3{state.centerX[centre], y, work.reversed ? shift : top + shift};
}

bool Forging::Ready(const ForgeState& state) const
{
    return Progress() >= 1 && Fit(state) >= RequiredFit();
}
bool Forging::Advance(ForgeModel& model, const Placement& pose, float fireX, float dt)
{
    if (work.quenched || !(dt > 0 && dt <= 0.1F))
    {
        return false;
    }
    interval = std::min(interval + dt, 10.0F);
    model.Update(dt, Exposure(model.GetState(), pose, fireX));
    const auto& state = model.GetState();
    if (std::abs(pose.base.x + fireX) > 12 || std::abs(pose.base.y) > 14 || pose.base.z > 0.4F || !Ready(state) ||
        (immersion == 0 && model.Evaluate().averageTemperature < 0.45F))
    {
        immersion = 0;
        return false;
    }
    immersion += dt;
    if (immersion < 0.8F)
    {
        return false;
    }
    auto cold = state;
    cold.temperature.fill(0.08F);
    if (!model.SetState(cold))
    {
        return false;
    }
    work.quenched = 1;
    return true;
}
Product Forging::Result() const
{
    return work.quenched ? (work.sword ? Product::Sword : Product::Dagger) : Product::None;
}
} // namespace tic
