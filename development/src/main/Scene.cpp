#include "tic/Scene.h"
#include <SKSE/SKSE.h>
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace tic
{
namespace
{
using Node = Scene::Node;
void Show(const Node& node, bool visible)
{
    node->SetAppCulled(!visible);
}
void Place(const Node& node, Vec3 v, float scale = 1)
{
    node->local.translate = Point(v);
    node->local.scale = scale;
}
} // namespace

Scene::Node Scene::Add(const char* name, Vec3 location)
{
    std::string error;
    auto node = LoadIndependentModel(std::string("TIC\\") + name + ".nif", &error);
    if (!node)
    {
        throw std::runtime_error(error);
    }
    Place(node, location);
    root->AttachChild(node.get(), true);
    return node;
}

bool Scene::Open(Station kind, RE::NiNode* parent, const RE::NiTransform& anchor, const ForgeModel& model,
                 Product blade, const Brewing& brewing, float fireX)
{
    Close();
    SKSE::log::debug("TIC create station root");
    root.reset(RE::NiNode::Create(32));
    if (!root)
    {
        return false;
    }
    root->name = "TICWorkshop";
    root->local = parent->world.Invert() * anchor;
    try
    {
        guide_ = Add("guide");
        Show(guide_, false);
        if (kind == Station::Forge)
        {
            Add("anvil");
            second_ = Add("gap");
            Show(second_, false);
            Add("forge", {fireX, 0, 0});
            bathX_ = -fireX;
            Add("trough", {bathX_, 0, 0});
            for (auto& wave : ripples_)
            {
                wave = Add("ripple");
                Show(wave, false);
            }
            hammer_ = Add("hammer", {18, 0, 24});
            auto tongs = Add("tongs");
            if (!stock.Attach(root.get(), StockMesh(model, blade)))
            {
                throw std::runtime_error(stock.LastError());
            }
            root->DetachChild(tongs.get());
            stock.GetNode()->AttachChild(tongs.get(), true);
            Place(tongs, {0, -17, 1.5F});
            if (blade != Product::None)
            {
                DisplayBlade();
            }
            for (auto& spark : sparks_)
            {
                spark = Add("spark");
                Show(spark, false);
            }
        }
        else
        {
            Add("apothecary");
            second_ = Add("guide");
            const auto* prefix = FormulaFor(brewing.State().formula).prefix;
            const auto ingredient = [&](const char* slot, const char* original, Vec3 point = {})
            {
                return Add(*prefix ? (std::string(prefix) + slot).c_str() : original, point);
            };
            baseLiquid_ = ingredient("base", "water");
            infusion_ = ingredient("infusion", "infusion");
            funnel_ = ingredient("infusion", "infusion");
            receiver_ = ingredient("infusion", "infusion");
            streams_ = {ingredient("stream", "stream"), ingredient("flakes", "leaves"),
                        ingredient("grain", "grain"), ingredient("draught", "draught")};
            for (auto& bubble : bubbles_)
            {
                bubble = ingredient("bubble", "bubble");
            }
            vial_ = ingredient("vial", "vial");
            pieces_ = ingredient("pieces", "petals", board);
            whole_ = ingredient("whole", "wheat", mortar);
            ground_ = ingredient("ground", "flour", mortar);
            tools_ = {ingredient("jug", "jug"), Add("knife"), ingredient("dish", "herb"), Add("pestle"),
                      ingredient("meal", "mash"), Add("ladle"), Add("ladle"), ingredient("full", "full")};
            for (int i = 0; i < 4; ++i)
            {
                const auto stem = *prefix ? std::string(prefix) + "cut" : "flower";
                portions_[i] = Add((stem + std::to_string(i)).c_str(), board);
            }
            Brew(brewing, {{0, 0, 22}, 0}, {});
        }
        SKSE::log::debug("TIC attach station root");
        parent->AttachChild(root.get(), true);
        if (root->parent != parent)
        {
            throw std::runtime_error("Missing workshop parent");
        }
        Present(0);
        return true;
    }
    catch (const std::exception& e)
    {
        SKSE::log::error("TIC station load failed: {}", e.what());
        Close();
        return false;
    }
}

void Scene::Close()
{
    stock.Detach();
    if (root && root->parent)
    {
        root->parent->DetachChild(root.get());
    }
    tools_ = {};
    portions_ = {};
    sparks_ = {};
    hammer_.reset();
    guide_.reset();
    second_.reset();
    baseLiquid_.reset();
    infusion_.reset();
    funnel_.reset();
    receiver_.reset();
    streams_ = {};
    bubbles_ = {};
    ripples_ = {};
    wave_ = 1;
    elapsed_ = 0;
    vial_.reset();
    pieces_.reset();
    whole_.reset();
    ground_.reset();
    root.reset();
    age_ = 1;
}

void Scene::Inspect(RE::PlayerCharacter& player) const
{
    const auto describe = [](const char* tag, RE::NiAVObject* item)
    {
        const auto& at = item->worldBound.center;
        const auto* name = item->name.c_str();
        SKSE::log::info("TIC node {} {} flags={:08X} centre={:.1f} {:.1f} {:.1f} radius={:.1f} scale={:.2f}", tag,
                        name ? name : "", item->GetFlags().underlying(), at.x, at.y, at.z, item->worldBound.radius,
                        item->world.scale);
    };
    for (auto* branch : {static_cast<RE::NiAVObject*>(root->parent), player.Get3D(false), player.Get3D(true)})
    {
        int n = 0;
        for (auto* node = branch; node && n++ < 10; node = node->parent)
        {
            describe("ancestor", node);
            if (node->parent == root->parent)
            {
                break;
            }
        }
    }
    describe("workshop", root.get());
    if (const auto& fixture = root->GetChildren()[1])
    {
        describe("fixture", fixture.get());
        if (auto* fade = fixture->AsFadeNode())
        {
            SKSE::log::info("TIC fixture fade={:.3f}", fade->GetRuntimeData().currentFade);
        }
        auto* item = fixture.get();
        for (int i = 0; item && i < 8; ++i)
        {
            if (auto* geom = item->AsGeometry())
            {
                const auto& data = geom->GetGeometryRuntimeData();
                const auto shader = geom->lightingShaderProp_cast();
                describe("surface", item);
                SKSE::log::info("TIC surface GPU={} shader={} material={} opacity={:.2f}", data.rendererData != nullptr,
                                shader != nullptr, shader && shader->material,
                                shader && shader->material ? shader->QMaterialAlpha() : 0.0F);
                if (shader && data.rendererData)
                {
                    SKSE::log::info("TIC render vertex={} index={} light={} fade={} passes={} frame={} flags={:016X}",
                                    data.rendererData->vertexBuffer != nullptr,
                                    data.rendererData->indexBuffer != nullptr, shader->lightData != nullptr,
                                    shader->fadeNode != nullptr, shader->renderPassList.head != nullptr,
                                    shader->lastAccumulatedFrameCount, shader->flags.underlying());
                }
                break;
            }
            auto* node = item->AsNode();
            item = node && node->GetChildren().size() ? node->GetChildren()[0].get() : nullptr;
        }
    }
}

void Scene::Sound(std::uint32_t id, Vec3 local, float pitch) const
{
    auto* manager = RE::BSAudioManager::GetSingleton();
    auto* descriptor = RE::TESForm::LookupByID<RE::BGSSoundDescriptorForm>(id);
    if (!descriptor || !manager || !root)
    {
        return;
    }
    RE::BSSoundHandle handle;
    if (!manager->GetSoundHandle(handle, descriptor))
    {
        return;
    }
    handle.SetPosition(root->world * Point(local));
    handle.SetFrequency(pitch);
    handle.Play();
}

void Scene::StrikeAt(Vec3 point, float intensity)
{
    strength_ = intensity;
    hit_ = point;
    age_ = 0;
}

void Scene::Present(float dt)
{
    elapsed_ = std::fmod(elapsed_ + dt, fullTurn * 60);
    if (hammer_ && wave_ < 1)
    {
        wave_ += dt;
        for (int i = 0; i < 3; ++i)
        {
            const float t = wave_ - i * .13F;
            Show(ripples_[i], t > 0 && t < .72F);
            Place(ripples_[i], {bathX_, 0, 3.48F}, std::max(.1F, t * 24));
        }
    }
    if (hammer_ && age_ < 0.34F)
    {
        age_ += dt;
        for (int i = 0; i < 8; ++i)
        {
            const float angle = i * 2.4F;
            const float distance = (20 + 4 * i) * age_ * strength_;
            const float rise = (28 + i * 3) * age_ - 135 * age_ * age_;
            Show(sparks_[i], rise > 0 && age_ < 0.34F);
            Place(sparks_[i], hit_ + Vec3{std::cos(angle) * distance, std::sin(angle) * distance, rise}, strength_);
            sparks_[i]->local.rotate.SetEulerAnglesXYZ(angle + age_ * 17, angle, 0);
        }
    }
    RE::NiUpdateData update{};
    update.flags = RE::NiUpdateData::Flag::kDirty;
    root->Update(update);
}

void Scene::DisplayBlade()
{
    Show(hammer_, false);
    Aim(std::nullopt);
    Show(second_, false);
    stock.SetHeat(0.08F, true);
}

void Scene::PlaceStock(const Placement& pose)
{
    RE::NiTransform t;
    t.rotate.SetEulerAnglesXYZ(0, 0, pose.yaw);
    if (pose.reversed)
    {
        t.rotate = t.rotate * Axes({-1, 0, 0}, {0, 1, 0}, {0, 0, -1});
    }
    t.translate = Point(pose.StationPoint({}));
    stock.SetTransform(t);
}
void Scene::Hammer(const Hand& hand)
{
    const auto side = Vector(Point(hand.forward).Cross(Point(hand.up)));
    hammer_->local.rotate = Axes(hand.up * (-1), side * (-1), hand.forward);
    Place(hammer_, hand.grip + hand.forward * 20);
}
void Scene::Aim(std::optional<Vec3> target)
{
    Show(guide_, target.has_value());
    if (target)
    {
        Place(guide_, *target + Vec3{0, 0, 0.23F}, 1.3F);
    }
}

void Scene::MarkGap(const Placement& pose, std::optional<Vec3> point)
{
    Show(second_, point.has_value());
    if (point)
    {
        second_->local.rotate.SetEulerAnglesXYZ(0, 0, pose.yaw);
        Place(second_, pose.StationPoint(*point) + Vec3{0, 0, .38F});
    }
}

void Scene::Brew(const Brewing& brewing, Utensil tool, const RE::NiMatrix3& rotation)
{
    const auto& b = brewing.State();
    const auto step = b.step;
    const int index = static_cast<int>(step);
    const bool decant = step == Step::Decant;
    for (int i = 0; i < 8; ++i)
    {
        Show(tools_[i], i == index);
    }
    if (index < 8)
    {
        tools_[index]->local.rotate = rotation;
        Place(tools_[index], tool.tip);
    }
    for (int i = 0; i < 4; ++i)
    {
        Show(portions_[i], i >= int(b.slices));
    }
    Show(pieces_, b.slices > 0 && step <= Step::Slice);
    Place(pieces_, board + Vec3{-6 + 1.5F * b.slices, 0, 0.3F}, std::max(0.1F, b.slices / 4.0F));
    Show(whole_, b.pounds < 4);
    Place(whole_, mortar, std::max(0.1F, 1 - b.pounds * 0.2F));
    Show(ground_, b.pounds > 0 && step <= Step::Crush);
    Place(ground_, mortar, std::max(0.1F, b.pounds / 4.0F));
    const float level = brewing.LiquidZ();
    // The first ingredient floats on the base. The coloured infusion spreads
    // with the area covered by the second pour, then follows the actual spoon.
    const float mix = step < Step::AddMeal ? 0.0F : step == Step::AddMeal ? b.transfer : 1.0F;
    Show(baseLiquid_, b.volume > 0 && mix < 1);
    Show(infusion_, mix > 0);
    Place(baseLiquid_, {0, 0, level - .08F * mix});
    Place(infusion_, {0, 0, level + .08F * (1 - mix)}, std::sqrt(std::max(.001F, mix)));
    const float current = .15F * elapsed_ + .75F * b.winding;
    infusion_->local.rotate.SetEulerAnglesXYZ(0, 0, current);
    if ((step == Step::AddPetals && b.transfer > 0) || (step >= Step::Crush && step <= Step::Stir))
    {
        Show(pieces_, true);
        const float amount = step == Step::AddPetals ? b.transfer : 1;
        const float arc = std::abs(b.winding) / (2 * fullTurn);
        const float radius = 2 + arc * 4;
        pieces_->local.rotate.SetEulerAnglesXYZ(0, 0, current * 2);
        Place(pieces_, {radius * std::cos(current), radius * std::sin(current), level + .18F},
              std::max(.08F, amount * (1.25F - arc)));
    }
    Show(guide_, index < 8 && (!decant || !b.distilled));
    Show(second_, decant && (b.transfer == 0 || b.distilled));
    auto target = brewing.Target();
    if (step == Step::Stir)
    {
        const float angle = elapsed_ * 2 * (b.winding < 0 ? -1 : 1);
        target.x = 7 * std::cos(angle);
        target.y = 7 * std::sin(angle);
    }
    for (int i = 0; i < 4; ++i)
    {
        const float a = elapsed_ + i * 2.4F;
        const float life = std::fmod(elapsed_ * 1.5F + i * .31F, 1.0F);
        Show(bubbles_[i], step >= Step::Stir && step <= Step::Scoop && b.heat > .3F);
        Place(bubbles_[i], {(4 + i) * std::cos(a), (4 + i) * std::sin(a), brewing.LiquidZ() + life * .9F},
              .1F + b.heat * std::sin(life * 3.14159F));
    }
    const bool precise = step == Step::Slice || step == Step::Crush;
    Place(guide_, target + Vec3{0, 0, precise ? 1.4F : 0.3F}, precise ? 2.6F : step == Step::Stir ? 1.6F : 5);
    Place(second_, still + Vec3{0, 0, 0.3F}, 5);
    // Reuse the potion surface at each end. A conical funnel drains at a
    // different depth per unit volume than the straight-sided measuring cup.
    const auto levels = brewing.Levels();
    Show(funnel_, levels.funnel > 0);
    Show(receiver_, levels.receiver > 0);
    const auto outlet = b.distilled ? still : sieve;
    if (levels.funnel > 0)
    {
        const float fraction = std::cbrt(levels.funnel);
        const float z = b.distilled ? 12.1F + fraction * 3 : 10.1F + fraction * 5;
        const float radius = b.distilled ? 2 + fraction * 2.8F : 0.6F + fraction * 4.95F;
        Place(funnel_, {outlet.x, outlet.y, z}, radius / 10.9F);
    }
    const float fillZ = .55F + levels.receiver * 2.8F;
    if (levels.receiver > 0)
    {
        Place(receiver_, {outlet.x, outlet.y, fillZ}, 2.81F / 10.9F);
        if (b.distilled)
        {
            // The coil drips. Use the idle simmering bubbles for falling drops.
            for (int i = 0; i < 2; ++i)
            {
                const float phase = levels.receiver * 13.5F - i * .5F;
                const float fall = phase - std::floor(phase);
                Show(bubbles_[i], phase >= 0);
                Place(bubbles_[i], {outlet.x, outlet.y, 4.5F - (4.5F - fillZ) * fall * fall}, .66F);
            }
        }
    }
    const bool filtering = step == Step::Filter && levels.receiver > 0;
    const int streamIndex = step == Step::Base ? 0 : step == Step::AddPetals ? 1 : step == Step::AddMeal ? 2 : 3;
    for (int i = 0; i < 4; ++i)
    {
        Show(streams_[i], i == streamIndex && (brewing.flowing || filtering));
    }
    auto& stream = streams_[streamIndex];
    if (filtering)
    {
        Place(stream, {outlet.x, outlet.y, 10}, 10 - fillZ);
    }
    else if (brewing.flowing)
    {
        Place(stream, tool.tip, std::max(0.1F, tool.tip.z - (decant ? 15 : brewing.LiquidZ())));
        if (streamIndex == 1 || streamIndex == 2)
        {
            stream->local.rotate.SetEulerAnglesXYZ(0, 0, elapsed_ * 8);
        }
    }
    Show(vial_, step == Step::Done);
    // The mortar hides a bottle directly below the still from the SE eye point.
    // Bring the sealed result to the clear front strip, on the chosen side.
    Place(vial_, {b.distilled ? 9.0F : -9.0F, -17, 0}, 1.18F);
}
} // namespace tic
