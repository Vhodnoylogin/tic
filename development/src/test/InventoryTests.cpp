// Compile the same Feedback.cpp as the DLL. The fixture supplies only its
// engine boundary, including controlled failures that are unsafe to induce in a save.
#include "tic/Feedback.h"
#include <SKSE/SKSE.h>
#include <iostream>
#include <stdexcept>

namespace
{
using namespace tic;
using Id = std::uint32_t;

void Check(bool ok, const char* message)
{
    if (!ok)
    {
        throw std::runtime_error(message);
    }
}

int Exercise(Product product, Id liquid)
{
    const auto recipe = Ingredients(product);
    const auto result = recipe.output;
    const int cost = static_cast<int>(recipe.count);
    auto& forms = RE::TESForm::forms;
    forms.clear();
    RE::PlayerCharacter stock;
    RE::PlayerCharacter::current = &stock;
    // Existing products and spare materials make it possible to catch
    // both a double debit and a delivery check based only on presence.
    for (Id id : {recipe.first, recipe.second, result, 0x3133CU, 0xC5348U, 0x34C5DU})
    {
        forms.emplace(id, RE::TESBoundObject{id});
        stock.stock[id] = 3;
    }
    const bool alternate = liquid == 0xC5348;
    if (alternate)
    {
        stock.stock[0x3133C] = 0;
    }
    const auto initial = stock;
    const auto quote = CheckSupplies(product);
    Check(quote && quote->Ready() && quote->liquid == liquid && !stock.writes, "wrong or mutating preview");
    auto expected = stock.stock;
    expected[recipe.first] -= cost;
    --expected[recipe.second];
    if (liquid)
    {
        --expected[liquid];
    }
    ++expected[result];
    Check(Exchange(product) && stock.stock == expected, "wrong debit or delivery");
    int cases = 1;

    for (Id id : {recipe.first, recipe.second, liquid})
    {
        if (!id)
        {
            continue;
        }
        stock = initial;
        Check(CheckSupplies(product)->Ready(), "missing quote");
        stock.stock[id] = id == recipe.first ? cost - 1 : 0;
        if (id == 0x3133C)
        {
            stock.stock[0xC5348] = 0;
        }
        Check(!Exchange(product) && !stock.writes, "trusted a stale price after inventory changed");
        ++cases;

        const int requested = id == recipe.first ? cost : 1;
        for (int removed = 0; removed < requested; ++removed)
        {
            stock = initial;
            stock.blockedRemoval = id;
            stock.removeLimit = removed;
            Check(!Exchange(product) && stock.writes && stock.stock == initial.stock,
                  "partial charge left an item or lost materials");
            ++cases;
        }
    }

    stock = initial;
    stock.blockedDelivery = result;
    Check(!Exchange(product) && stock.deliveries == 1 && stock.stock == initial.stock,
          "failed output did not refund charges");
    ++cases;
    if (liquid == 0x3133C)
    {
        stock = initial;
        Check(CheckSupplies(product)->liquid == liquid, "ordinary bottle not preferred");
        stock.stock[liquid] = 0;
        expected[liquid] = 0;
        --expected[0xC5348];
        Check(Exchange(product) && stock.stock == expected, "wine fallback changed after preview");
        ++cases;
    }
    stock = initial;
    forms.erase(result);
    Check(!CheckSupplies(product) && !Exchange(product) && !stock.writes, "missing output definition");
    RE::PlayerCharacter::current = nullptr;
    return cases + 1;
}
} // namespace

int main()
{
    try
    {
        int count = Exercise(Product::Dagger, 0);
        count += Exercise(Product::Sword, 0);
        for (auto formula : {Formula::Health, Formula::Magicka, Formula::Stamina})
        {
            const auto& recipe = FormulaFor(formula);
            for (const auto& bottle : recipe.bottles)
            {
                count += Exercise(bottle.product, recipe.liquid);
                if (recipe.alternative)
                {
                    count += Exercise(bottle.product, recipe.alternative);
                }
            }
        }
        std::cout << count << " inventory scenarios passed.\n";
    }
    catch (const std::exception& failure)
    {
        std::cerr << failure.what() << '\n';
        return 1;
    }
}
