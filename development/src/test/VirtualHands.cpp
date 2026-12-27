// Offline replay of the generated virtual-controller poses against the product model.
// A driver pose is a step, not a spline. Do not interpolate missing contacts.
#include "tic/Workshop.h"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <vector>

namespace
{
using namespace tic;

struct Pose
{
    float duration{};
    bool primary{}, secondary{};
    Hand tool{}, support{};
};

std::istream& operator>>(std::istream& stream, Hand& hand)
{
    for (auto* axis : {&hand.grip, &hand.forward, &hand.up})
    {
        stream >> axis->x >> axis->y >> axis->z;
    }
    return stream;
}

void Replay(const std::vector<Pose>& poses, bool smithing, bool left, int rate, float offset)
{
    const float dt = 1.0F / rate;
    const float dz = offset / (smithing ? .78F : .88F);
    ForgeModel model;
    Forging forge;
    auto mesh = StockMesh(model);
    Swing swing;
    Placement last{};
    Brewing pot;
    bool gap = false;
    int cuts = 0, pounds = 0;
    for (auto frame : poses)
    {
        frame.tool.grip.z += dz;
        frame.support.grip.z += dz;
        // Each trigger in the scenario has its own lease and neutral release.
        if (frame.primary)
        {
            if (smithing)
            {
                forge.work.sword ^= 1;
            }
            else if (WorkingTip(pot.State().step, frame.tool).tilt < .4F)
            {
                pot.CycleFormula();
            }
        }
        if (frame.secondary && smithing)
        {
            swing.Interrupt();
            forge.work.reversed ^= 1;
        }
        for (int i = 0; i < std::lround(frame.duration * rate); ++i)
        {
            if (!smithing)
            {
                const auto cue = pot.Update(WorkingTip(pot.State().step, frame.tool), dt);
                cuts += cue == Cue::Cut;
                pounds += cue == Cue::Pound;
                continue;
            }
            const auto stock = HoldTongs(frame.support, forge.work.reversed != 0);
            if (Distance(stock.base, last.base) > 9)
            {
                swing.Interrupt();
            }
            last = stock;
            if (forge.Advance(model, stock, left ? 46.0F : -46.0F, dt) || forge.work.quenched)
            {
                break;
            }
            if (auto hit = swing.Sample(frame.tool, stock, mesh, dt))
            {
                if (model.Strike(hit->local, hit->strength))
                {
                    forge.Record(hit->local, hit->strength, model.GetState());
                    mesh = StockMesh(model);
                    gap |= forge.Gap(model.GetState()).has_value();
                }
            }
        }
    }
    std::cout << rate << ' ' << offset << ' ' << Ingredients(smithing ? forge.Result() : pot.Result()).output
              << ' ' << model.GetState().strikeCount << ' ' << gap << ' ' << cuts << ' ' << pounds << ' '
              << int(pot.State().step) << ' ' << forge.Progress() << ' ' << forge.Fit(model.GetState()) << '\n';
}
} // namespace

int main()
{
    bool smithing{}, left{};
    unsigned count{};
    if (!(std::cin >> smithing >> left >> count) || !count || count > 512)
    {
        return 1;
    }
    std::vector<Pose> poses(count);
    for (auto& p : poses)
    {
        if (!(std::cin >> p.duration >> p.primary >> p.secondary >> p.tool >> p.support) ||
            !(p.duration > 0 && p.duration <= 6))
        {
            return 1;
        }
    }
    for (int rate : {30, 45, 60, 72, 90, 120, 144, 165, 180})
    {
        for (float offset : {-3.17F, -2.0F, 0.0F, 2.0F, 3.17F})
        {
            Replay(poses, smithing, left, rate, offset);
        }
    }
}
