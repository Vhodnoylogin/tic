#include "tic/Workshop.h"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <type_traits>

namespace
{
using namespace tic;
constexpr float dt = 1.0F / 90;
constexpr float nanValue = std::numeric_limits<float>::quiet_NaN();
static_assert(sizeof(Work) == 44 && std::is_trivially_copyable_v<Work>);
static_assert(sizeof(Batch) == 40 && std::is_trivially_copyable_v<Batch>);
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
    input.Update(false, false, true, dt);
    Check(!hold(true, false, true, 55, Intent::Craft), "short confirm");
    Check(!hold(false, true, true, 55, Intent::Practice), "timers crossed");
    input.Interrupt();
    Check(hold(false, true, true, 160, Intent::Block) == 160, "held after tracking loss");
    for (bool take : {true, false})
    {
        input.Update(false, false, true, dt);
        Check(hold(take, !take, true, 220, take ? Intent::Craft : Intent::Practice) == 1, "transaction latch");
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

void TestForge(bool sword)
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
    const auto blade = StockMesh(model, f.Result());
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

void TestBrew(bool distil, int fps)
{
    Brewing pot;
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
        Check(pot.Restore(b), "brew restore");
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
    hold((distil ? still : sieve) + Vec3{0, 0, 5}, 1, 1.2F);
    step(distil ? Step::Distil : Step::Filter);
    hold({}, 0, 6);
    step(Step::Done);
    Check(pot.Result() == (distil ? Product::StrongFortify : Product::StrongHeal), "result");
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
} // namespace
int main()
{
    try
    {
        TestEntry();
        TestFinish();
        TestSwing();
        TestSwordGaps();
        TestHandTools();
        for (int fps = 12; fps <= 180; ++fps)
        {
            TestDesktopStroke(fps);
        }
        for (bool variant : {false, true})
        {
            TestForge(variant);
            for (int fps : {24, 30, 45, 60, 72, 80, 90, 120, 144, 165})
            {
                TestBrew(variant, fps);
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
