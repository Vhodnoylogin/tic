#include "tic/Workshop.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <type_traits>

namespace tic
{
namespace
{
bool Inside(Vec3 tip, Vec3 centre, float radius)
{
    return std::hypot(tip.x - centre.x, tip.y - centre.y) <= radius;
}
bool Pouring(Utensil tool, Vec3 centre, float radius)
{
    return tool.tilt >= 0.62F && Inside(tool.tip, centre, radius) && tool.tip.z >= centre.z &&
           tool.tip.z <= centre.z + 22;
}
bool Fraction(float value)
{
    return value >= 0 && value <= 1;
}
} // namespace

Utensil WorkingTip(Step step, const Hand& hand)
{
    const float tilt = std::clamp(1 - hand.up.z, 0.0F, 1.0F);
    switch (step)
    {
    case Step::Slice:
        return {hand.grip + hand.forward * 10 - hand.up * 2.5F, tilt};
    case Step::Crush:
        return {hand.grip - hand.up * 12, tilt};
    case Step::Base:
        return {hand.grip + hand.up * 8, tilt};
    case Step::AddPetals:
    case Step::AddMeal:
        return {hand.grip + hand.up * 4, tilt};
    default:
        return {hand.grip + hand.forward * 5 - hand.up * 13, tilt};
    }
}

float StrokeOffset(float previousSeconds, float currentSeconds)
{
    // A frame spanning the bottom of a desktop stroke must still touch the board.
    constexpr float contact = 0.15F;
    if (previousSeconds < contact && currentSeconds >= contact)
    {
        return -1.5F;
    }
    return -1.5F + 9.5F * std::abs(1 - std::clamp(currentSeconds / contact, 0.0F, 2.0F));
}

bool Brewing::RestoreRecord(std::uint32_t version, std::span<const std::byte> bytes)
{
    static_assert(std::is_trivially_copyable_v<Batch> && offsetof(Batch, formula) == 40 && sizeof(Batch) == 44);
    if (!((version == 1 && bytes.size() == offsetof(Batch, formula)) ||
          (version == recordVersion && bytes.size() == sizeof(Batch))))
    {
        return false;
    }
    Batch saved{};
    std::memcpy(&saved, bytes.data(), bytes.size());
    return Restore(saved);
}

bool Brewing::CycleFormula()
{
    if (batch_.step != Step::Base || batch_.volume != 0)
    {
        return false;
    }
    const auto next = static_cast<std::uint32_t>(batch_.formula) + 1;
    batch_.formula = static_cast<Formula>(next % static_cast<std::uint32_t>(Formula::Count));
    Interrupt();
    return true;
}

bool Brewing::Restore(const Batch& b)
{
    if (b.formula >= Formula::Count || b.step > Step::Done || b.slices > 4 || b.pounds > 4 || b.distilled > 1 || !Fraction(b.volume) ||
        !Fraction(b.transfer) || !Fraction(b.heat) || !Fraction(b.scorch) || !(std::abs(b.winding) <= 2 * fullTurn) ||
        !(b.time >= 0 && b.time <= 6))
    {
        return false;
    }
    // Only states reachable via Update can resume. In particular a corrupt
    // record must not skip ingredients, simmering or the receiving vessel.
    if ((b.step == Step::Base ? b.volume >= 1 : b.volume != 1) ||
        (b.step < Step::Slice    ? b.slices != 0
         : b.step == Step::Slice ? b.slices >= 4
                                 : b.slices != 4) ||
        (b.step < Step::Crush    ? b.pounds != 0
         : b.step == Step::Crush ? b.pounds >= 4
                                 : b.pounds != 4) ||
        (b.step < Step::Stir && (b.winding != 0 || b.scorch != 0)) ||
        (b.step > Step::Stir && (std::abs(b.winding) < 2 * fullTurn || b.heat < 0.5F)) ||
        (b.step < Step::Decant && b.distilled) || (b.step == Step::Decant && !b.transfer && b.distilled) ||
        (b.step == Step::Filter && b.distilled) || (b.step == Step::Distil && !b.distilled))
    {
        return false;
    }
    const bool pouring = b.step == Step::AddPetals || b.step == Step::AddMeal || b.step == Step::Decant;
    if (pouring ? b.transfer >= 1 : b.transfer != 0)
    {
        return false;
    }
    const bool collecting = b.step == Step::Filter || b.step == Step::Distil;
    const float duration = collecting ? CollectionTime(b.distilled != 0) : b.step == Step::Scoop ? 0.35F : 0.0F;
    if (duration ? b.time >= duration : b.time != 0)
    {
        return false;
    }
    batch_ = b;
    Interrupt();
    return true;
}

void Brewing::Interrupt()
{
    valid_ = raised_ = flowing = false;
    debounce_ = arc_ = 0;
}
void Brewing::Next(Step step)
{
    batch_.step = step;
    batch_.time = batch_.transfer = 0;
    Interrupt();
}
float Brewing::LiquidZ() const
{
    const auto& b = batch_;
    return 3 + 7 * b.volume - (b.step >= Step::Decant ? 2.0F : 0.0F);
}
Collection Brewing::Levels() const
{
    const auto& b = batch_;
    if (b.step == Step::Decant)
    {
        return {b.transfer, 0};
    }
    if (b.step != Step::Filter && b.step != Step::Distil)
    {
        return {};
    }
    // Give the copper coil time to prime before the first drops reach the cup.
    const float delay = b.distilled ? 1.0F : 0.12F;
    const float fill = std::clamp((b.time - delay) / (CollectionTime(b.distilled != 0) - delay), 0.0F, 1.0F);
    return {1 - fill, fill};
}
float Brewing::Quality() const
{
    return 100 * (1 - batch_.scorch);
}
Product Brewing::Result() const
{
    if (batch_.step != Step::Done)
    {
        return Product::None;
    }
    const auto index = (batch_.distilled ? 2 : 0) + (Quality() >= 80 ? 1 : 0);
    return FormulaFor(batch_.formula).bottles[index].product;
}
Vec3 Brewing::Target() const
{
    switch (batch_.step)
    {
    case Step::Slice:
        return board + Vec3{float(batch_.slices) * 3 - 4.5F, 0, 0};
    case Step::Crush:
        return mortar;
    case Step::Stir:
        return {7, 0, LiquidZ()};
    case Step::Decant:
    case Step::Filter:
    case Step::Distil:
    case Step::Done:
        return batch_.distilled ? still : sieve;
    default:
        return {0, 0, LiquidZ()};
    }
}

Cue Brewing::Update(Utensil tool, float dt)
{
    if (!Finite(tool.tip) || !Fraction(tool.tilt) || !(dt > 0 && dt <= 0.1F))
    {
        Interrupt();
        return Cue::None;
    }
    auto& b = batch_;
    const Vec3 p = tool.tip, old = last_;
    const bool continuous = valid_ && Distance(p, old) < std::min(32.0F, dt * 650 + 2);
    if (!continuous)
    {
        raised_ = false;
    }
    last_ = p;
    valid_ = true;
    debounce_ = std::max(0.0F, debounce_ - dt);
    const bool wasFlowing = flowing;
    flowing = false;
    if (b.step >= Step::Slice && b.step <= Step::Scoop)
    {
        b.heat = std::min(1.0F, b.heat + dt / 16);
        if (b.heat >= 1 && b.step >= Step::Stir)
        {
            b.scorch = std::min(1.0F, b.scorch + dt * 0.008F);
        }
    }
    switch (b.step)
    {
    case Step::Base:
    case Step::AddPetals:
    case Step::AddMeal:
    {
        if (!Pouring(tool, {0, 0, 12}, 11))
        {
            break;
        }
        flowing = true;
        const auto step = b.step;
        auto& amount = step == Step::Base ? b.volume : b.transfer;
        amount = std::min(1.0F, amount + dt * (step == Step::Base ? 0.55F : 1.25F) * tool.tilt);
        if (amount == 1)
        {
            Next(step == Step::Base ? Step::Slice : step == Step::AddPetals ? Step::Crush : Step::Stir);
        }
        return !wasFlowing ? Cue::Pour : Cue::None;
    }
    case Step::Slice:
    case Step::Crush:
    {
        const bool cutting = b.step == Step::Slice;
        const auto target = Target();
        if (p.z > target.z + 5 && debounce_ == 0)
        {
            raised_ = true;
        }
        if (!continuous || !raised_ || old.z <= target.z || p.z > target.z)
        {
            break;
        }
        raised_ = false;
        const float drop = old.z - p.z;
        const auto touch = old + (p - old) * ((old.z - target.z) / drop);
        if (drop / dt < 8 || !Inside(touch, target, cutting ? 4.0F : 6.0F))
        {
            break;
        }
        debounce_ = 0.12F;
        if (cutting)
        {
            if (++b.slices == 4)
            {
                Next(Step::AddPetals);
            }
            return Cue::Cut;
        }
        if (++b.pounds == 4)
        {
            Next(Step::AddMeal);
        }
        return Cue::Pound;
    }
    case Step::Stir:
    {
        const auto immersed = [&](Vec3 v)
        {
            const auto r = std::hypot(v.x, v.y);
            return r >= 3 && r <= 11 && v.z >= 2 && v.z <= LiquidZ() + 1;
        };
        if (!continuous || !immersed(old) || !immersed(p))
        {
            break;
        }
        const float angle = std::atan2(old.x * p.y - old.y * p.x, old.x * p.x + old.y * p.y);
        if (std::abs(angle) > std::min(1.25F, dt * 16 + 0.04F))
        {
            break;
        }
        // Signed winding cancels back-and-forth motions. Either direction is valid.
        b.winding = std::clamp(b.winding + angle, -2 * fullTurn, 2 * fullTurn);
        arc_ += angle;
        if (std::abs(b.winding) >= 2 * fullTurn && b.heat >= 0.50F)
        {
            Next(Step::Scoop);
            return Cue::Stir;
        }
        if (std::abs(arc_) >= fullTurn)
        {
            arc_ = 0;
            return Cue::Stir;
        }
        break;
    }
    case Step::Scoop:
        if (tool.tilt < 0.4F && Inside(p, {}, 10) && p.z >= 2 && p.z <= LiquidZ())
        {
            b.time += dt;
            if (b.time >= 0.35F)
            {
                Next(Step::Decant);
                return Cue::Scoop;
            }
        }
        else
        {
            b.time = 0;
        }
        break;
    case Step::Decant:
    {
        const bool distil = Pouring(tool, still, 8);
        if (!distil && !Pouring(tool, sieve, 8))
        {
            break;
        }
        if (b.transfer > 0 && distil != bool(b.distilled))
        {
            break;
        }
        b.distilled = distil;
        flowing = true;
        b.transfer = std::min(1.0F, b.transfer + dt * tool.tilt);
        if (b.transfer == 1)
        {
            Next(distil ? Step::Distil : Step::Filter);
            return distil ? Cue::Distil : Cue::Filter;
        }
        return !wasFlowing ? Cue::Pour : Cue::None;
    }
    case Step::Filter:
    case Step::Distil:
        b.time += dt;
        if (b.time >= CollectionTime(b.distilled != 0))
        {
            Next(Step::Done);
            return Cue::Ready;
        }
        break;
    case Step::Done:
        break;
    }
    return Cue::None;
}
} // namespace tic
