#include "tic/Feedback.h"
#include <SKSE/SKSE.h>
#include <algorithm>

namespace tic
{
bool Exchange(Product product)
{
    const auto r = Ingredients(product);
    auto* player = RE::PlayerCharacter::GetSingleton();
    if (!player || !r.output)
    {
        return false;
    }
    auto* a = RE::TESForm::LookupByID<RE::TESBoundObject>(r.first);
    auto* b = RE::TESForm::LookupByID<RE::TESBoundObject>(r.second);
    auto* out = RE::TESForm::LookupByID<RE::TESBoundObject>(r.output);
    if (!a || !b || !out)
    {
        return false;
    }
    const auto counts = [&]
    {
        return player->GetInventoryCounts([&](RE::TESBoundObject& item)
                                          { return &item == a || &item == b || &item == out; });
    };
    auto before = counts();
    const int cost = static_cast<int>(r.count);
    if (before[a] < cost || before[b] < 1)
    {
        return false;
    }
    const auto remove = [&](RE::TESBoundObject* item, int count)
    { player->RemoveItem(item, count, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr); };
    remove(a, cost);
    remove(b, 1);
    auto after = counts();
    if (before[a] - after[a] == cost && before[b] - after[b] == 1)
    {
        player->AddObjectToContainer(out, nullptr, 1, nullptr);
        if (counts()[out] > before[out])
        {
            SKSE::log::info("TIC crafted {} using {:08X} x{} and {:08X}", r.name, r.first, cost, r.second);
            return true;
        }
    }
    for (auto* item : {a, b})
    {
        const int missing = std::clamp(before[item] - after[item], 0, item == a ? cost : 1);
        if (missing)
        {
            player->AddObjectToContainer(item, nullptr, missing, nullptr);
        }
    }
    SKSE::log::warn("TIC inventory change failed; requested ingredient rollback");
    return false;
}
} // namespace tic
