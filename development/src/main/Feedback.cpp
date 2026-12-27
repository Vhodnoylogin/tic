#include "tic/Feedback.h"
#include <SKSE/SKSE.h>
#include <algorithm>

namespace tic
{
namespace
{
using Object = RE::TESBoundObject;
Object* Lookup(std::uint32_t id)
{
    return id ? RE::TESForm::LookupByID<Object>(id) : nullptr;
}

struct Inventory
{
    explicit Inventory(Product product) : recipe(Ingredients(product))
    {
        first = Lookup(recipe.first);
        second = Lookup(recipe.second);
        result = Lookup(recipe.output);
        if (recipe.formula != Formula::Count)
        {
            const auto& f = FormulaFor(recipe.formula);
            liquid = Lookup(f.liquid);
            alternative = Lookup(f.alternative);
        }
    }

    RE::TESObjectREFR::InventoryCountMap Counts() const
    {
        return player->GetInventoryCounts([&](Object& item)
        {
            return &item == first || &item == second || &item == result || &item == liquid || &item == alternative;
        });
    }

    std::optional<Payment> Quote()
    {
        if (!player || !first || !second || !result)
        {
            return {};
        }
        before = Counts();
        return Plan(recipe, {before[first], before[second], liquid ? before[liquid] : 0,
                             alternative ? before[alternative] : 0});
    }

    RE::PlayerCharacter* player{RE::PlayerCharacter::GetSingleton()};
    Recipe recipe;
    Object *first{}, *second{}, *result{}, *liquid{}, *alternative{};
    RE::TESObjectREFR::InventoryCountMap before;
};
} // namespace

std::optional<Payment> CheckSupplies(Product product)
{
    return Inventory(product).Quote();
}

bool Exchange(Product product)
{
    // Preview information can be stale. Always take a new snapshot before charging.
    Inventory inventory(product);
    const auto payment = inventory.Quote();
    if (!payment || !payment->Ready())
    {
        return false;
    }
    auto* player = inventory.player;
    auto& before = inventory.before;
    const auto& r = inventory.recipe;
    const int cost = static_cast<int>(r.count);
    auto* a = inventory.first;
    auto* b = inventory.second;
    auto* out = inventory.result;
    auto* liquid = Lookup(payment->liquid);
    if (payment->liquid && !liquid)
    {
        return false;
    }
    for (auto* item : {a, b, liquid})
    {
        if (item)
        {
            player->RemoveItem(item, item == a ? cost : 1, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
        }
    }
    auto after = inventory.Counts();
    if (before[a] - after[a] == cost && before[b] - after[b] == 1 && (!liquid || before[liquid] - after[liquid] == 1))
    {
        player->AddObjectToContainer(out, nullptr, 1, nullptr);
        if (inventory.Counts()[out] > before[out])
        {
            SKSE::log::info("TIC crafted {} using {:08X} x{} and {:08X} liquid={:08X}", r.name, r.first, cost,
                            r.second, payment->liquid);
            return true;
        }
    }
    for (auto* item : {a, b, liquid})
    {
        if (item)
        {
            const int missing = std::clamp(before[item] - after[item], 0, item == a ? cost : 1);
            if (missing)
            {
                player->AddObjectToContainer(item, nullptr, missing, nullptr);
            }
        }
    }
    SKSE::log::warn("TIC inventory change failed. Requested ingredient rollback.");
    return false;
}
} // namespace tic
