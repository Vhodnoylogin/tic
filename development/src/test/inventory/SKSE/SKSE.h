#pragma once
// This private header is only visible when compiling the inventory test.
// Use real CommonLib headers and the real game singleton in the plugin.
#ifndef TIC_INVENTORY_FIXTURE
#error The inventory fixture cannot be used in the game
#endif

#include <algorithm>
#include <cstdint>
#include <map>

namespace RE
{
struct TESBoundObject
{
    std::uint32_t id;
};

struct TESForm
{
    inline static std::map<std::uint32_t, TESBoundObject> forms;
    template <typename T> static T* LookupByID(std::uint32_t id)
    {
        auto found = forms.find(id);
        return found == forms.end() ? nullptr : &found->second;
    }
};

enum class ITEM_REMOVE_REASON
{
    kRemove
};

struct TESObjectREFR
{
    using InventoryCountMap = std::map<TESBoundObject*, int>;
};

struct PlayerCharacter : TESObjectREFR
{
    inline static PlayerCharacter* current{};
    static PlayerCharacter* GetSingleton() { return current; }

    std::map<std::uint32_t, int> stock;
    std::uint32_t blockedRemoval{}, blockedDelivery{};
    int removeLimit{}, writes{}, deliveries{};

    InventoryCountMap GetInventoryCounts(auto accept)
    {
        InventoryCountMap result;
        for (auto& [id, item] : TESForm::forms)
        {
            if (auto it = stock.find(id); it != stock.end() && it->second && accept(item))
            {
                result[&item] = it->second;
            }
        }
        return result;
    }

    void RemoveItem(TESBoundObject* item, int count, ITEM_REMOVE_REASON, void*, void*)
    {
        ++writes;
        auto& available = stock[item->id];
        const int limit = item->id == blockedRemoval ? removeLimit : count;
        available -= std::min({available, count, limit});
    }

    void AddObjectToContainer(TESBoundObject* item, void*, int count, void*)
    {
        ++writes;
        if (item->id == blockedDelivery)
        {
            ++deliveries;
            return;
        }
        stock[item->id] += count;
    }
};
} // namespace RE

namespace SKSE::log
{
inline void info(const char*, auto...) {}
inline void warn(const char*) {}
} // namespace SKSE::log
