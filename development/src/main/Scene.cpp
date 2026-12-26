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
            water_ = Add("water");
            infusion_ = Add("infusion");
            streams_ = {Add("stream"), Add("leaves"), Add("grain"), Add("draught")};
            for (auto& bubble : bubbles_)
            {
                bubble = Add("bubble");
            }
            vial_ = Add("vial");
            petals_ = Add("petals", board);
            wheat_ = Add("wheat", mortar);
            flour_ = Add("flour", mortar);
            const char* names[]{"jug", "knife", "herb", "pestle", "mash", "ladle", "ladle", "full"};
            for (int i = 0; i < 8; ++i)
            {
                tools_[i] = Add(names[i]);
            }
            for (int i = 0; i < 4; ++i)
            {
                flowers_[i] = Add(("flower" + std::to_string(i)).c_str(), board);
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
    flowers_ = {};
    sparks_ = {};
    hammer_.reset();
    guide_.reset();
    second_.reset();
    water_.reset();
    infusion_.reset();
    streams_ = {};
    bubbles_ = {};
    ripples_ = {};
    wave_ = 1;
    elapsed_ = 0;
    vial_.reset();
    petals_.reset();
    wheat_.reset();
    flour_.reset();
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

void Scene::Brew(const Brewing& brewing, Utensil tool, const RE::NiMatrix3& rotation)
{
    const auto& b = brewing.State();
    const auto step = b.step;
    const int index = static_cast<int>(step);
    const bool collecting = step == Step::Filter || step == Step::Distil;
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
        Show(flowers_[i], i >= int(b.slices));
    }
    Show(petals_, b.slices > 0 && step <= Step::Slice);
    Place(petals_, board + Vec3{-6 + 1.5F * b.slices, 0, 0.3F}, std::max(0.1F, b.slices / 4.0F));
    Show(wheat_, b.pounds < 4);
    Place(wheat_, mortar, std::max(0.1F, 1 - b.pounds * 0.2F));
    Show(flour_, b.pounds > 0 && step <= Step::Crush);
    Place(flour_, mortar, std::max(0.1F, b.pounds / 4.0F));
    Show(water_, b.volume > 0 && step <= Step::AddPetals);
    Show(infusion_, step >= Step::Crush);
    Place(water_, {0, 0, brewing.LiquidZ()});
    Place(infusion_, {0, 0, brewing.LiquidZ()});
    // A fleck orbiting at the tip provides a visible stirring reference.
    if (step == Step::Stir)
    {
        Show(petals_, true);
        const float a = b.winding;
        Place(petals_, {6 * std::cos(a), 6 * std::sin(a), brewing.LiquidZ() + 0.1F}, 0.52F);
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
    const int streamIndex = step == Step::Base ? 0 : step == Step::AddPetals ? 1 : step == Step::AddMeal ? 2 : 3;
    for (int i = 0; i < 4; ++i)
    {
        Show(streams_[i], i == streamIndex && (brewing.flowing || collecting));
    }
    auto& stream = streams_[streamIndex];
    if (collecting)
    {
        Place(stream, b.distilled ? Vec3{24, 13, 5.2F} : Vec3{-24, 13, 10}, b.distilled ? 1.2F : 6);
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
    Place(vial_, {b.distilled ? 24.0F : -24.0F, 1, 0});
}
} // namespace tic
