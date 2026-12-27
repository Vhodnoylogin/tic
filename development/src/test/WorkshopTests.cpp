#include "tic/Workshop.h"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string_view>
#include <type_traits>
#include <vector>

namespace
{
using namespace tic;
constexpr float dt = 1.0F / 90;
constexpr float nanValue = std::numeric_limits<float>::quiet_NaN();
static_assert(sizeof(Work) == 44 && std::is_trivially_copyable_v<Work>);
static_assert(sizeof(Batch) == 44 && std::is_trivially_copyable_v<Batch>);
void Check(bool pass, const char* message)
{
    if (!pass)
    {
        throw std::runtime_error(message);
    }
}
void TestEntry()
{
    EntryGesture input;
    for (int sign : {-1, 1})
    {
        input.Interrupt();
        for (int i = 0; i < 160; ++i)
        {
            Check(input.Update(Grips::Both, sign * 20.0F, dt) == Station::None, "held on startup");
        }
        Check(!input.Pending(), "armed on startup");
        input.Update(Grips::None, 0, dt);
        input.Update(Grips::One, 0, dt);
        for (int i = 0; i < 160; ++i)
        {
            Check(input.Update(Grips::Both, sign * 20.0F, dt) == Station::None, "station placed while holding");
        }
        Check(input.Pending(), "missing feedback after hold");
        for (int i = 0; i < 15; ++i)
        {
            Check(input.Update(Grips::One, 0, dt) == Station::None, "placed on partial release");
        }
        int toggled = 0;
        for (int i = 0; i < 300; ++i)
        {
            const auto event = input.Update(Grips::None, 0, dt);
            if (event != Station::None)
            {
                Check(i >= 15, "did not wait for head to settle");
                Check(event == (sign > 0 ? Station::Forge : Station::Alchemy), "gesture direction");
                ++toggled;
            }
        }
        Check(toggled == 1 && !input.Pending(), "gesture latch");
    }
    for (int cancel = 0; cancel < 4; ++cancel)
    {
        input.Update(Grips::None, 0, dt);
        for (int i = 0; i < 160; ++i)
        {
            input.Update(Grips::Both, 25, dt);
        }
        Check(input.Pending(), "not ready to cancel");
        if (cancel == 0)
        {
            input.Interrupt();
        }
        if (cancel == 1)
        {
            input.Update(Grips::None, 0, dt);
            input.Update(Grips::One, 0, dt);
        }
        if (cancel == 2)
        {
            input.Update(Grips::None, 0, nanValue);
        }
        if (cancel == 3)
        {
            for (int i = 0; i < 400; ++i)
            {
                input.Update(Grips::Both, 25, dt);
            }
        }
        Check(!input.Pending(), "did not cancel");
        for (int i = 0; i < 40; ++i)
        {
            Check(input.Update(Grips::None, 0, dt) == Station::None, "stale selection");
        }
    }
}
void TestFinish()
{
    FinishInput input;
    const auto hold = [&](bool primary, bool secondary, bool ready, int frames, Intent action)
    {
        int count = 0;
        for (int i = 0; i < frames; ++i)
        {
            const auto event = input.Update(primary, secondary, ready, dt);
            if (event == action)
            {
                ++count;
            }
            if (event == Intent::Clear || event == Intent::Practice || event == Intent::Craft)
            {
                Check(event == action, "unexpected transaction");
            }
        }
        return count;
    };
    Check(hold(true, true, false, 240, Intent::Block) == 240, "held on entry");
    input.Update(false, false, false, dt);
    Check(input.Update(true, false, false, dt) == Intent::Play, "tool input blocked");
    Check(hold(true, false, true, 200, Intent::Block) == 200, "held on completion");
    // Input carrying over from the last tool action has no transaction
    // progress. Switching buttons, menus and release must drop old time.
    Check(!input.Progress(), "held on completion displayed confirmation");
    for (bool take : {true, false})
    {
        input.Update(false, false, true, dt);
        Check(!input.Progress(), "progress persisted on release");
        int previous = -1;
        for (int i = 0; i < 88; ++i)
        {
            Check(input.Update(take, !take, true, dt) == Intent::Block, "early confirmation");
            const auto progress = input.Progress();
            Check(progress && progress->taking == take && progress->percent % 10 == 0 &&
                      progress->percent >= previous && progress->percent <= 90,
                  "invalid confirmation progress");
            previous = progress->percent;
        }
        Check(previous == 90, "missing final confirmation warning");
        input.Update(!take, take, true, dt);
        Check(input.Progress() == HoldProgress{!take, 0}, "switched choice shared a timer");
        input.Update(true, true, true, dt);
        Check(!input.Progress(), "discard chord showed a single-hand choice");
        input.Update(take, !take, true, dt);
        Check(!input.Progress(), "cancelled chord resumed confirmation");
        input.Interrupt();
        Check(!input.Progress(), "interrupted confirmation");
    }
    input.Update(false, false, true, dt);
    Check(!hold(true, false, true, 55, Intent::Craft), "short confirm");
    Check(!hold(false, true, true, 55, Intent::Practice), "timers crossed");
    input.Interrupt();
    Check(hold(false, true, true, 160, Intent::Block) == 160, "held after tracking loss");
    for (bool take : {true, false})
    {
        input.Update(false, false, true, dt);
        Check(hold(take, !take, true, 220, take ? Intent::Craft : Intent::Practice) == 1, "transaction latch");
        Check(!input.Progress(), "progress persisted after transaction");
    }
    input.Update(false, false, true, dt);
    Check(hold(true, true, true, 160, Intent::Warn) == 1, "discard warning");
    input.Update(true, false, true, dt);
    Check(hold(true, true, true, 240, Intent::Block) == 240, "partial release did not cancel");
    Check(input.Update(false, false, true, dt) == Intent::Resume, "prompt not cleared");
    Check(hold(true, true, true, 300, Intent::Clear) == 1, "discard latch");
}

Hand Hammer(Vec3 tip)
{
    return {tip + Vec3{0, -20, 7}};
}
void TestSwing()
{
    ForgeModel model;
    const auto mesh = StockMesh(model);
    const auto held = HoldTongs({{0, -40, 3}}, false);
    Check(held.base.z == 0 && held.base.x == 0 && held.base.y == 0, "tongs alignment");
    for (bool reversed : {false, true})
    {
        const Placement rotated{{3, 4, 0}, 0.65F, reversed};
        const Vec3 local{1, 5, 2};
        Check(Distance(rotated.StockPoint(rotated.StationPoint(local)), local) < 0.0001F, "placement inverse");
        for (int fps : {30, 60, 72, 90, 120, 144})
        {
            Swing s;
            const float tick = 1.0F / fps;
            auto p = rotated.StationPoint({1, 5, 0});
            int hits = 0;
            for (int i = 0; i < fps; ++i)
            {
                p.z = i < fps / 2 ? std::max(-1.0F, 15 - i * tick * 130) : 2.9F + 0.2F * std::sin(float(i));
                if (auto hit = s.Sample(Hammer(p), rotated, mesh, tick))
                {
                    Check(std::abs(hit->local.y - 5) < 0.001F && std::abs(hit->strength - 130.0F / 220) < 0.001F,
                          "contact position/velocity");
                    ++hits;
                }
            }
            Check(hits == 1, "double strike or tunnelling");
        }
    }
    Swing s;
    const auto sample = [&](float x, float z, float t = 0.02F)
    { return s.Sample(Hammer({x, 0, z}), held, mesh, t).has_value(); };
    Check(!sample(0, 13) && !sample(0, 1, 0.25F), "pause impulse");
    Check(!sample(0, 15) && !sample(0, -8), "tracking jump");
    Check(!sample(7, 13) && !sample(7, 1), "off-target");
    Check(!sample(0, 13) && !sample(nanValue, 5) && !sample(0, 0), "bad pose");
    for (int i = 0; i < 100; ++i)
    {
        Check(!sample(0, 14 - i * 0.15F), "slow touch");
    }
    Check(!sample(0, 13) && !s.Sample(Hammer({0, 0, 1}), {{0, 0, 8}}, mesh, 0.02F), "unsupported");
}

void TestDisplacedBlows()
{
    // Vary lateral aim independently on each face, shift the rows along the blank,
    // and sample the same timed motion at three presentation rates. Keep a single
    // swing detector so this also exercises the cooldown between adjacent rows.
    int cases = 0;
    for (int fps : {30, 72, 120})
    {
        const float tick = 1.0F / fps;
        for (float first : {-1.4F, 0.0F, 1.4F})
        {
            for (float second : {-1.4F, 0.0F, 1.4F})
            {
                for (float shift : {-1.2F, 0.0F, 1.2F})
                {
                    ForgeModel model;
                    Forging forge;
                    Swing swing;
                    forge.work.sword = 1;
                    for (int face = 0; face < 2; ++face)
                    {
                        auto hot = model.GetState();
                        hot.temperature.fill(.79F);
                        Check(model.SetState(hot), "could not reheat shifted stock");
                        forge.work.reversed = face;
                        forge.Interrupt();
                        const Placement stock{{.8F, 2, 0}, .16F, face != 0};
                        for (float y : {-14.0F, -14.0F, 0.0F, 0.0F, 14.0F, 14.0F})
                        {
                            const Vec3 point{face ? second : first, y + shift, 0};
                            auto facePosition = stock.StationPoint(point);
                            int hits = 0;
                            auto mesh = StockMesh(model);
                            for (int sample = 0; sample < int(.64F * fps); ++sample)
                            {
                                const float time = sample * tick;
                                facePosition.z = std::min(16.0F, -1 + 152 * std::abs(time - .3F));
                                forge.Advance(model, stock, -46, tick);
                                if (const auto hit = swing.Sample(Hammer(facePosition), stock, mesh, tick))
                                {
                                    Check(std::abs(hit->local.x - point.x) < .001F &&
                                              std::abs(hit->local.y - point.y) < .001F,
                                          "unexpected contact on tilted stock");
                                    Check(model.Strike(hit->local, hit->strength), "displaced strike missed");
                                    Check(forge.Record(hit->local, hit->strength, model.GetState()).worked,
                                          "displaced strike out of heat");
                                    mesh = StockMesh(model);
                                    ++hits;
                                }
                            }
                            Check(hits == 1, "missed or repeated displaced blow");
                        }
                    }
                    Check(forge.Progress() == 1 && !forge.Ready(model.GetState()), "expected incomplete shape");
                    for (int repair = 0; repair < 10 && !forge.Ready(model.GetState()); ++repair)
                    {
                        const auto at = forge.Gap(model.GetState());
                        const auto before = forge.Fit(model.GetState());
                        Check(at && model.Strike(*at, .65F) && forge.Fit(model.GetState()) > before,
                              "repair failed on displaced blows");
                    }
                    Check(forge.Ready(model.GetState()), "shifted blank did not recover");
                    ++cases;
                }
            }
        }
    }
    Check(cases == 81, "missing displacement samples");
}

void TestSwordGaps()
{
    // Six local energy targets can be satisfied by repeatedly hitting the
    // same three spots on both faces. Leave actual gaps along the blank.
    ForgeModel model;
    Forging forge;
    forge.work.sword = 1;
    const Placement fire{{-46, 0, 6}};
    const Placement bath{{46, 0, 0}};
    const auto strike = [&](float y)
    {
        if (model.Evaluate().averageTemperature < 0.65F)
        {
            for (int i = 0; i < 90; ++i)
            {
                forge.Advance(model, fire, -46, 0.05F);
            }
        }
        const Vec3 contact{0, y, 3};
        Check(model.Strike(contact, 0.55F), "sword contact");
        Check(forge.Record(contact, 0.55F, model.GetState()).worked, "sword heat");
        for (int i = 0; i < 12; ++i)
        {
            forge.Advance(model, {}, -46, 0.05F);
        }
    };
    for (int face = 0; face < 2; ++face)
    {
        forge.work.reversed = face;
        for (float y : {-14.0F, 0.0F, 14.0F})
        {
            for (int i = 0; i < 3; ++i)
            {
                strike(y);
            }
        }
    }
    Check(forge.Progress() == 1 && model.Evaluate().averageTemperature > 0.45F, "unworked or cold sword");
    Check(forge.Fit(model.GetState()) < 55 && !forge.Ready(model.GetState()), "gaps ignored");
    {
        auto guide = forge;
        auto guided = model;
        const Placement flipped{{4, -3, 0}, 1.57F, true};
        for (int n = 0; n < 10 && !guide.Ready(guided.GetState()); ++n)
        {
            const auto gap = guide.Gap(guided.GetState());
            Check(gap && std::abs(gap->z) < .1F && std::abs(gap->y) < 17, "missing gap on the back face");
            const auto point = flipped.StationPoint(*gap);
            Check(std::abs(point.z - 3) < .1F && Distance(*gap, flipped.StockPoint(point)) < .001F, "misplaced guide");
            const auto before = guide.Fit(guided.GetState());
            Check(guided.Strike(*gap, .65F) && guide.Fit(guided.GetState()) > before, "advice damaged fit");
        }
        Check(guide.Ready(guided.GetState()) && !guide.Gap(guided.GetState()), "guide did not finish");
        auto damaged = guided.GetState();
        damaged.thickness.fill(1);
        Check(guide.Fit(damaged) < guide.RequiredFit() && !guide.Gap(damaged), "do not deepen a trough");
        damaged.thickness[18] = 3;
        damaged.heightOffsets.fill(0);
        damaged.centerX[18] = .5F;
        guide.work.reversed = false;
        const auto only = guide.Gap(damaged);
        Check(only && only->z == 3 && only->x == .5F && only->y == 2.25F, "wrong isolated section");
        guide.work.energy[2] = 0;
        Check(!guide.Gap(damaged), "showed a gap before all zones were worked");
    }
    for (int i = 0; i < 24; ++i)
    {
        Check(!forge.Advance(model, bath, -46, 0.05F), "gapped sword quenched");
    }
    for (float y : {-10.0F, -5.0F, 5.0F, 10.0F})
    {
        strike(y);
        strike(y);
    }
    Check(forge.Ready(model.GetState()), "working the gaps did not improve fit");
    for (int i = 0; i < 24; ++i)
    {
        forge.Advance(model, bath, -46, 0.05F);
    }
    Check(forge.Result() == Product::Sword, "filled gaps did not allow quenching");
}

MeshData TestForge(bool sword)
{
    ForgeModel model;
    Forging f;
    const Placement fire{{-46, 0, 6}};
    const Placement water{{46, 0, 0}};
    Check(Exposure(model.GetState(), {{-46, 0, 30}}, -46)[16] == 0, "heating from above");
    for (int i = 0; i < 100; ++i)
    {
        f.Advance(model, fire, -46, 0.06F);
    }
    const auto heat = model.Evaluate().averageTemperature;
    Check(heat > 0.75F && heat < 0.95F, "fire");
    for (int i = 0; i < 20; ++i)
    {
        Check(!f.Advance(model, water, -46, 0.05F), "quenched blank");
    }
    for (int face = 0; face < 2; ++face)
    {
        f.work.reversed = face;
        for (int y = -15; y <= 15; y += 5)
        {
            if (model.Evaluate().averageTemperature < 0.58F)
            {
                for (int j = 0; j < 60; ++j)
                {
                    f.Advance(model, fire, -46, 0.05F);
                }
            }
            for (int i = 0; i < 12; ++i)
            {
                f.Advance(model, {}, -46, 0.05F);
            }
            Swing swing;
            const auto mesh = StockMesh(model);
            Placement stock{{}, 0, face != 0};
            swing.Sample(Hammer({0, float(y), 14}), stock, mesh, 0.04F);
            const auto blow = swing.Sample(Hammer({0, float(y), 1}), stock, mesh, 0.06F);
            Check(blow && model.Strike(blow->local, blow->strength), "strike rejected");
            auto report = f.Record(blow->local, blow->strength, model.GetState());
            Check(report.worked, "hot strike not counted");
        }
        if (!face)
        {
            Check(!f.Ready(model.GetState()), "one face only");
        }
    }
    f.work.sword = sword;
    Check(f.work.steady > 0 && f.Ready(model.GetState()), "late selection or shape fit");
    const auto save = f.work;
    f = {};
    Check(f.Restore(save) && f.Progress() == 1, "work restore");
    for (int i = 0; i < 600; ++i)
    {
        f.Advance(model, {}, -46, 0.05F);
    }
    for (int i = 0; i < 30; ++i)
    {
        Check(!f.Advance(model, water, -46, 0.05F), "cold quench");
    }
    for (int i = 0; i < 100; ++i)
    {
        f.Advance(model, fire, -46, 0.05F);
    }
    for (int i = 0; i < 24; ++i)
    {
        Check(!f.Advance(model, {{46, 0, 2}}, -46, 0.05F), "partial dip must not quench");
    }
    int events = 0;
    for (int i = 0; i < 40; ++i)
    {
        events += f.Advance(model, water, -46, 0.05F);
    }
    Check(events == 1 && f.Result() == (sword ? Product::Sword : Product::Dagger), "finish");
    Check(model.Evaluate().averageTemperature < 0.1F, "cooling");
    const auto stock = StockMesh(model);
    auto blade = StockMesh(model, f.Result());
    Check(blade.indices == stock.indices, "quenched topology mismatch");
    Check(std::abs(blade.SignedVolume() - stock.SignedVolume()) < 0.001, "finished volume");
    const auto width = [&](int i)
    { return blade.vertices[(i + 1) * kWidthSamples - 1].x - blade.vertices[i * kWidthSamples].x; };
    Check(width(0) < width(8) && width(32) < width(31) && width(32) > .01F, "blade profile");
    Check(blade.vertices.back().y == (sword ? 28 : 19), "wrong blade length");
    Check(std::all_of(blade.vertices.begin(), blade.vertices.end(), Finite), "invalid finished position");
    for (std::size_t i = 0; i < blade.vertices.size() / 2; ++i)
    {
        const auto top = blade.vertices[i];
        const auto bottom = blade.vertices[i + blade.vertices.size() / 2];
        Check(top.z > bottom.z && std::abs(top.z + bottom.z - 3) < 1e-5F, "invalid finished section");
        if (i % kWidthSamples == kWidthSamples / 2)
        {
            Check(std::abs(top.z - stock.vertices[i].z) < 1e-5F, "central hammer marks changed");
        }
    }
    Check(f.Restore(f.work) && f.Result() == (sword ? Product::Sword : Product::Dagger), "finished restore");
    auto invalid = save;
    invalid.energy[0] = nanValue;
    Check(!f.Restore(invalid), "work validation");
    return blade;
}

// CheckBench compares the physical contact points and the stock from
// these completed simulations with the reloaded, quantized NIFs.
void WriteForgeSections()
{
    const Hand hand{{0, 0, 10}};
    const auto face = HammerFace(hand) - hand.grip;
    const auto grip = HoldTongs(hand, false).StockPoint(hand.grip);
    std::cout << "hammer " << face.x << ' ' << face.y << ' ' << face.z << '\n';
    std::cout << "grip " << grip.x << ' ' << grip.y << ' ' << grip.z << '\n';
    const auto write = [](const char* label, const MeshData& mesh)
    {
        for (std::size_t i = 0; i < kSectionCount; ++i)
        {
            const auto& left = mesh.vertices[i * kWidthSamples];
            const auto& right = mesh.vertices[(i + 1) * kWidthSamples - 1];
            std::cout << label << ' ' << left.y << ' ' << left.x << ' ' << right.x << '\n';
        }
    };
    write("stock", StockMesh(ForgeModel{}));
    write("dagger", TestForge(false));
    write("sword", TestForge(true));
}

void TestHandTools()
{
    Brewing pot;
    Hand hand{{0, 0, 14}};
    for (int i = 0; i < 180; ++i)
    {
        pot.Update(WorkingTip(Step::Base, hand), dt);
    }
    Check(pot.State().volume == 0, "upright jug");
    hand = {{0, -8, 18}, {0, 0, -1}, {0, 1, 0}};
    for (int i = 0; i < 180; ++i)
    {
        pot.Update(WorkingTip(Step::Base, hand), dt);
    }
    Check(pot.State().step == Step::Slice, "tilted jug");
    hand = {{-28.5F, -19, 13}};
    for (int i = 0; i < 15; ++i)
    {
        hand.grip.z = 13 - float(i) * 0.8F;
        pot.Update(WorkingTip(Step::Slice, hand), dt);
    }
    Check(pot.State().slices == 1, "knife grip contact");
    pot.Interrupt();
    hand.grip.z = 3;
    pot.Update(WorkingTip(Step::Slice, hand), dt);
    Check(pot.State().slices == 1, "low restart");
    Check(WorkingTip(Step::Crush, {{24, -9, 15}}).tip.z == 3, "pestle length");
    Check(Distance(WorkingTip(Step::Stir, {{0, 2, 20}}).tip, {0, 7, 7}) < 0.0001F, "ladle tip");
    Batch stir{Step::Stir, 1, 0, 0, 0.9F, 0, 0, 4, 4, 0};
    Check(pot.Restore(stir), "valid stir fixture");
    for (int i = 0; i < 500; ++i)
    {
        pot.Update({{float(i % 2) * 16 - 8, 0, 5}, 0}, dt);
    }
    Check(pot.State().winding == 0, "cross-centre shortcut");
    for (int i = 0; i < 3500; ++i)
    {
        pot.Update({{6, 0, 5}, 0}, dt);
    }
    Check(pot.Quality() < 80, "left on heat");
    Batch collect{Step::Decant, 1, 0, 2 * fullTurn, 1, 0.4F, 0, 4, 4, 0};
    Check(pot.Restore(collect), "valid decant fixture");
    for (int i = 0; i < 45; ++i)
    {
        pot.Update({sieve, 1}, dt);
    }
    for (int i = 0; i < 180; ++i)
    {
        pot.Update({still, 1}, dt);
    }
    Check(pot.State().step == Step::Decant && !pot.State().distilled, "cannot mix routes");
    for (int i = 0; i < 300; ++i)
    {
        pot.Update({sieve, 1}, dt);
    }
    Check(pot.Result() == Product::Heal, "quality selects lower tier");
}

void TestDesktopStroke(int fps)
{
    const float tick = 1.0F / fps;
    for (const bool cutting : {true, false})
    {
        Brewing pot;
        Batch initial{};
        initial.step = cutting ? Step::Slice : Step::Crush;
        initial.volume = 1;
        initial.slices = cutting ? 0 : 4;
        Check(pot.Restore(initial), "invalid desktop stroke fixture");
        for (int i = 0; i < 4; ++i)
        {
            const Vec3 target = pot.Target();
            pot.Update({target + Vec3{0, 0, 8}, 0}, tick);
            int hits = 0;
            for (float t = 0; t < 0.5F; t += tick)
            {
                const auto offset = StrokeOffset(t, t + tick);
                const auto cue = pot.Update({target + Vec3{0, 0, offset}, 0}, tick);
                hits += cue == (cutting ? Cue::Cut : Cue::Pound);
            }
            Check(hits == 1, "desktop action missed or double counted");
        }
        Check(pot.State().step == (cutting ? Step::AddPetals : Step::AddMeal), "unfinished desktop strokes");
    }
}

void TestFingerPoses()
{
    using P = FingerPose;
    for (bool leftHanded : {false, true})
    {
        for (bool leftHand : {false, true})
        {
            const bool tool = leftHanded == leftHand;
            Check(FingersFor(Station::None, Step::Base, false, tool) == P::Free, "unowned hand");
            Check(FingersFor(Station::Forge, Step::Base, false, tool) == (tool ? P::Handle : P::Tongs), "grip");
            Check(FingersFor(Station::Forge, Step::Done, true, tool) == (tool ? P::Free : P::Tongs), "quench");
            for (const auto step : {Step::Base, Step::AddPetals, Step::AddMeal})
            {
                Check(FingersFor(Station::Alchemy, step, false, tool) == (tool ? P::Vessel : P::Free), "pour");
            }
            for (const auto step : {Step::Slice, Step::Crush, Step::Stir, Step::Scoop, Step::Decant})
            {
                Check(FingersFor(Station::Alchemy, step, true, tool) == (tool ? P::Handle : P::Free), "handle");
            }
            for (const auto step : {Step::Filter, Step::Distil, Step::Done})
            {
                Check(FingersFor(Station::Alchemy, step, false, tool) == P::Free, "held invisible ladle");
            }
        }
    }
}

void TestPayment()
{
    const Recipe sword = Ingredients(Product::Sword);
    Check(Plan(sword, {1, 1}).firstMissing == 1 && !Plan(sword, {1, 1}).Ready(), "missing one ingot");
    Check(Plan(sword, {-1, 0}).firstMissing == 2 && Plan(sword, {2, 0}).secondMissing, "shortage");
    Check(Plan(sword, {2, 1}).Ready() && !Plan(sword, {2, 1, 1, 1}).liquid, "wrong smith charges");

    for (const auto formula : {Formula::Health, Formula::Magicka, Formula::Stamina})
    {
        for (const auto& bottle : FormulaFor(formula).bottles)
        {
            const auto recipe = Ingredients(bottle.product);
            for (int mask = 0; mask < 16; ++mask)
            {
                const Supplies stock{mask & 1, (mask >> 1) & 1, (mask >> 2) & 1, (mask >> 3) & 1};
                const auto payment = Plan(recipe, stock);
                const bool water = formula == Formula::Health;
                const bool wine = formula == Formula::Magicka;
                const bool enoughBase = water || stock.liquid || (wine && stock.alternative);
                Check(payment.Ready() == (stock.first && stock.second && enoughBase), "wrong inventory decision");
                Check(payment.liquidMissing == !enoughBase && payment.firstMissing == 1 - stock.first &&
                          payment.secondMissing == !stock.second,
                      "misleading material preview");
                const unsigned expected = water || !enoughBase ? 0 : !wine ? 0x34C5D : stock.liquid ? 0x3133C : 0xC5348;
                Check(payment.liquid == expected, "wrong liquid or paid twice");
            }
        }
    }
}

void TestLegacyBatches()
{
    // Actual 40-byte records from the 24 Hz brew simulation at 250e939.
    // Independent of the current Batch layout. The second started a pour into the still.
    constexpr std::uint32_t filtering[]{8, 0x3F800000, 0, 0x41490FDB, 0x3F535572, 0, 0x3F800001, 4, 4, 0};
    constexpr std::uint32_t pouring[]{7, 0x3F800000, 0x3EEAAAA9, 0xC1490FDB, 0x3F535572, 0, 0, 4, 4, 1};
    Brewing pot;
    Check(pot.CycleFormula() && pot.RestoreRecord(1, std::as_bytes(std::span(filtering))),
          "0.2 filter record rejected");
    Check(pot.State().formula == Formula::Health && pot.State().step == Step::Filter &&
              pot.State().time > 1 && pot.State().time < 1.001F && pot.Levels().receiver > .45F,
          "wrong 0.2 filter progress");
    for (int i = 0; i < 25; ++i)
    {
        pot.Update({}, 1.0F / 24);
    }
    Check(pot.Result() == Product::StrongHeal, "wrong 0.2 filter result");
    Check(pot.RestoreRecord(1, std::as_bytes(std::span(pouring))) && pot.State().step == Step::Decant &&
              pot.State().distilled && pot.State().winding == -2 * fullTurn,
          "0.2 still record rejected");
    const float volume = pot.State().transfer;
    pot.Update({sieve, 1}, dt);
    Check(volume > .45F && volume < .46F && pot.State().transfer == volume, "lost 0.2 receiver lock");
    for (int i = 0; i < 150; ++i)
    {
        pot.Update({still, 1}, 1.0F / 24);
    }
    Check(pot.Result() == Product::StrongFortify && Ingredients(pot.Result()).formula == Formula::Health,
          "wrong 0.2 still result");
}

void TestFormulas()
{
    Brewing pot;
    for (auto expected : {Formula::Magicka, Formula::Stamina, Formula::Health, Formula::Magicka})
    {
        Check(pot.CycleFormula() && pot.State().formula == expected, "wrong formula cycle");
    }
    pot.Update({{0, 0, 16}, 1}, 0.01F);
    Check(pot.State().volume > 0 && !pot.CycleFormula(), "changed a partial pour");
    const Batch partial = pot.State();
    const auto bytes = std::as_bytes(std::span(&partial, 1));
    Brewing loaded;
    Check(loaded.RestoreRecord(1, bytes.first(40)) && loaded.State().formula == Formula::Health &&
              loaded.State().volume == partial.volume && !loaded.CycleFormula(),
          "v1 must resume with water");
    Check(loaded.RestoreRecord(2, bytes) && loaded.State().formula == Formula::Magicka && !loaded.CycleFormula(),
          "v2 partial pour");
    for (auto version : {0, 1, 2, 3})
    {
        for (size_t n = 0; n <= bytes.size(); ++n)
        {
            if ((version == 1 && n == 40) || (version == 2 && n == bytes.size()))
            {
                continue;
            }
            Check(!loaded.RestoreRecord(version, bytes.first(n)), "unrecognised brew record");
        }
    }
    auto invalid = partial;
    invalid.formula = Formula::Count;
    Check(!loaded.RestoreRecord(2, std::as_bytes(std::span(&invalid, 1))) &&
              loaded.State().formula == Formula::Magicka,
          "invalid formula changed batch");
    Check(FormulaFor(Formula::Health).liquid == 0 && FormulaFor(Formula::Magicka).liquid == 0x3133C &&
              FormulaFor(Formula::Magicka).alternative == 0xC5348 && FormulaFor(Formula::Stamina).liquid == 0x34C5D,
          "unexpected liquid cost");
}

void TestBrew(bool distil, int fps, Formula formula)
{
    Brewing pot;
    for (unsigned i = 0; i < static_cast<unsigned>(formula); ++i)
    {
        Check(pot.CycleFormula(), "could not select");
    }
    const float tick = 1.0F / fps;
    auto hold = [&](Vec3 position, float tilt, float seconds)
    {
        for (int i = 0; i < int(seconds * fps); ++i)
        {
            pot.Update({position, tilt}, tick);
            Brewing loaded;
            Check(loaded.Restore(pot.State()), "valid partial save rejected");
        }
    };
    const auto step = [&](Step expected)
    {
        Check(pot.State().step == expected, "wrong step");
        const auto b = pot.State();
        pot = {};
        Check(pot.RestoreRecord(Brewing::recordVersion, std::as_bytes(std::span(&b, 1))) &&
                  pot.State().formula == formula && !pot.CycleFormula(),
              "brew restore and recipe lock");
    };
    hold({18, 0, 16}, 1, 3);
    hold({0, 0, 16}, 0, 3);
    hold({0, 0, 7}, 1, 3);
    Check(pot.State().volume == 0, "false pour");
    hold({0, 0, 16}, 1, 2);
    for (const bool cutting : {true, false})
    {
        step(cutting ? Step::Slice : Step::Crush);
        for (int i = 0; i < 4; ++i)
        {
            const auto at = pot.Target();
            hold(at + Vec3{0, 0, 7}, 0, 0.25F);
            for (int j = 0; j <= fps / 5; ++j)
            {
                pot.Update({at + Vec3{0, 0, 7 - 50 * j * tick}, 0}, tick);
            }
            hold(at, 0, 0.25F);
            Check((cutting ? pot.State().slices : pot.State().pounds) == i + 1, "cut or pound debounce");
        }
        step(cutting ? Step::AddPetals : Step::AddMeal);
        hold({0, 0, 16}, 1, 1);
    }
    step(Step::Stir);
    for (int i = 0; i < 2 * fps; ++i)
    {
        pot.Update({{6, float(i % 2) * 0.4F, 7}, 0}, tick);
    }
    Check(std::abs(pot.State().winding) < 0.15F, "jitter counted");
    pot.Interrupt();
    for (int i = 0; i < 3 * fps; ++i)
    {
        const float angle = (distil ? -1 : 1) * i * tick * 5;
        pot.Update({{6 * std::cos(angle), 6 * std::sin(angle), 7}, 0.5F}, tick);
    }
    step(Step::Scoop);
    hold({0, 0, 6}, 0, 0.6F);
    step(Step::Decant);
    Check(pot.Levels().funnel == 0 && pot.Levels().receiver == 0, "pre-filled receiver");
    const Vec3 receiver = distil ? still : sieve;
    hold(receiver + Vec3{0, 0, 5}, 1, 0.25F);
    Check(Distance(pot.Target(), receiver) == 0, "pour target on wrong side");
    const auto partial = pot.Levels();
    Check(partial.funnel > .2F && partial.funnel <= .26F && partial.receiver == 0, "missing partial pour");
    hold((distil ? sieve : still) + Vec3{0, 0, 5}, 1, .5F);
    Check(pot.Levels().funnel == partial.funnel && pot.Levels().receiver == 0 && !pot.flowing,
          "switched funnels mid-pour");
    hold(receiver + Vec3{0, 0, 5}, 1, 1.2F);
    step(distil ? Step::Distil : Step::Filter);
    float previous = 0;
    bool sawHalf = false;
    for (int i = 0; i < 6 * fps && pot.State().step != Step::Done; ++i)
    {
        const auto levels = pot.Levels();
        Check(levels.funnel + levels.receiver == 1 && levels.receiver >= previous, "uneven collection");
        if (distil && pot.State().time < 1)
        {
            Check(!levels.receiver, "condenser filled before priming");
        }
        sawHalf |= levels.receiver >= .49F && levels.receiver <= .52F;
        previous = levels.receiver;
        Brewing reloaded;
        Check(reloaded.Restore(pot.State()) && reloaded.Levels().receiver == levels.receiver,
              "lost collection progress");
        pot.Update({}, tick);
    }
    Check(sawHalf && previous > .97F && !pot.Levels().receiver && !pot.Levels().funnel, "unbottled residue");
    step(Step::Done);
    const auto& f = FormulaFor(formula);
    const auto index = distil ? 2 : 0;
    Check(pot.Result() == f.bottles[index + 1].product, "strong result");
    for (const float scorch : {0.0F, 0.2F, 0.201F, 1.0F})
    {
        auto state = pot.State();
        state.scorch = scorch;
        Brewing grade;
        Check(grade.Restore(state), "quality restore");
        const auto recipe = Ingredients(grade.Result());
        Check(recipe.output == f.bottles[index + (scorch <= 0.2F)].output && recipe.first == f.first &&
                  recipe.second == f.second && recipe.formula == formula && recipe.count == 1,
              "wrong formula, grade or ingredient");
    }
    Brewing legacy;
    const auto finished = pot.State();
    Check(legacy.RestoreRecord(1, std::as_bytes(std::span(&finished, 1)).first(40)) &&
              legacy.Result() == (distil ? Product::StrongFortify : Product::StrongHeal),
          "v1 complete bottle");
    Batch bad = pot.State();
    bad.winding = nanValue;
    Check(!pot.Restore(bad), "brew save validation");
    bad = pot.State();
    bad.slices = 0;
    Check(!pot.Restore(bad), "skipped ingredient");
    bad = pot.State();
    bad.heat = 0;
    Check(!pot.Restore(bad), "unsimmered result");
    bad = pot.State();
    bad.time = 1;
    Check(!pot.Restore(bad), "impossible completion timer");
}
// Write only numeric form IDs and quantities to the independent ESM check.
// Derive the rows through the actual completion and payment paths.
// The input points are the script's actual player.setangle commands projected
// onto the liquid plane. A change of view can span a single simulation tick.
void CheckDesktopStir()
{
    unsigned count{};
    Check(bool(std::cin >> count) && count > 0 && count <= 256, "missing desktop stir samples");
    std::vector<Vec3> points(count);
    for (auto& point : points)
    {
        point.z = 7.5F;
        Check(bool(std::cin >> point.x >> point.y) && Finite(point), "invalid ladle sample");
    }
    for (int hz : {30, 45, 60, 72, 90, 120, 144, 165, 180})
    {
        Brewing pot;
        Batch hot{};
        hot.volume = hot.heat = 1;
        hot.step = Step::Stir;
        hot.slices = hot.pounds = 4;
        Check(pot.Restore(hot), "invalid stirring fixture");
        for (const auto& point : points)
        {
            // Other frames can show the same view between angle commands.
            for (int i = 0; i < std::lround(.1F * hz) && pot.State().step == Step::Stir; ++i)
            {
                pot.Update({point, 0}, 1.0F / hz);
            }
        }
        std::cout << hz << ' ' << (pot.State().step == Step::Scoop) << ' ' << pot.State().winding / fullTurn << '\n';
    }
}

void WriteRecipes()
{
    const auto write = [](Product product)
    {
        const Recipe recipe = Ingredients(product);
        const auto standard = Plan(recipe, {2, 1, 1, 0});
        const auto alternate = Plan(recipe, {2, 1, 0, 1});
        std::cout << recipe.output << ' ' << recipe.first << ' ' << recipe.count << ' ' << recipe.second << ' '
                  << standard.liquid << ' ' << alternate.liquid << '\n';
    };
    Forging forge;
    forge.work.quenched = 1;
    write(forge.Result());
    forge.work.sword = 1;
    write(forge.Result());
    Brewing pot;
    Batch finished{};
    finished.step = Step::Done;
    finished.slices = finished.pounds = 4;
    finished.volume = finished.heat = 1;
    finished.winding = 2 * fullTurn;
    for (auto formula : {Formula::Health, Formula::Magicka, Formula::Stamina})
    {
        finished.formula = formula;
        for (unsigned distilled : {0u, 1u})
        {
            finished.distilled = distilled;
            for (float scorch : {.21F, .2F})
            {
                finished.scorch = scorch;
                Check(pot.Restore(finished), "unusable recipe fixture");
                write(pot.Result());
            }
        }
    }
}
} // namespace
int main(int argc, char** argv)
{
    try
    {
        if (argc == 2 && std::string_view(argv[1]) == "--recipes")
        {
            WriteRecipes();
            return 0;
        }
        if (argc == 2 && std::string_view(argv[1]) == "--desktop-stir")
        {
            CheckDesktopStir();
            return 0;
        }
        if (argc == 2 && std::string_view(argv[1]) == "--forge-sections")
        {
            WriteForgeSections();
            return 0;
        }
        Check(argc == 1, "expected no arguments, --desktop-stir, --forge-sections or --recipes");
        TestEntry();
        TestFinish();
        TestSwing();
        TestDisplacedBlows();
        TestSwordGaps();
        TestHandTools();
        TestPayment();
        TestFormulas();
        TestLegacyBatches();
        TestFingerPoses();
        for (int fps = 12; fps <= 180; ++fps)
        {
            TestDesktopStroke(fps);
        }
        for (bool variant : {false, true})
        {
            TestForge(variant);
            for (int fps : {24, 30, 45, 60, 72, 80, 90, 120, 144, 165})
            {
                for (auto formula : {Formula::Health, Formula::Magicka, Formula::Stamina})
                {
                    TestBrew(variant, fps, formula);
                }
            }
        }
        std::cout << "Workshop simulations passed.\n";
    }
    catch (const std::exception& e)
    {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
