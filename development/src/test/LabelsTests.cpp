#include "tic/Feedback.h"
#include <iostream>

int main()
{
    using namespace tic;
    for (bool russian : {false, true})
    {
        const Labels labels{russian};
        for (bool headset : {false, true})
        {
            const auto title = labels.ForgeHint({}, ForgeModel{}, {}, -46, headset, false);
            if (!title.contains(russian ? "Железный кинжал" : "Iron dagger"))
            {
                return 1;
            }
            const auto brew = labels.BrewHint({}, headset);
            if (!brew.contains(russian ? "Вода" : "Water"))
            {
                return 2;
            }
            Brewing selected;
            for (auto base : {russian ? "Вино" : "Wine", russian ? "Нордский мёд" : "Nord mead",
                              russian ? "Вода" : "Water"})
            {
                if (!selected.CycleFormula() || !labels.BrewHint(selected, headset).contains(base))
                {
                    return 4;
                }
                for (const auto& bottle : FormulaFor(selected.State().formula).bottles)
                {
                    const auto result = labels.ResultHint(bottle.product, headset);
                    if (!result.contains(labels.Name(bottle.product)) || !result.contains(" + ") ||
                        labels.Name(bottle.product)[0] == 0)
                    {
                        return 5;
                    }
                }
            }
            const auto sword = Ingredients(Product::Sword);
            const auto shortage = labels.Materials(Product::Sword, Plan(sword, {1, 1}));
            if (!shortage.contains(russian ? "1 x Железный слиток" : "1 x Iron ingot") ||
                shortage.contains(russian ? "Полоска" : "Leather"))
            {
                return 7;
            }
            const auto arcane = Ingredients(Product::RestoreMagicka);
            const auto missing = labels.ResultHint(Product::RestoreMagicka, headset, Plan(arcane, {1, 1}));
            if (!missing.contains(russian ? "Нужно | Вино" : "Need Wine") ||
                missing.contains(russian ? "Красный" : "Red mountain"))
            {
                return 8;
            }
            Batch hotBrew{};
            hotBrew.step = Step::Stir;
            hotBrew.slices = hotBrew.pounds = 4;
            hotBrew.volume = 1;
            hotBrew.winding = -1.99F * fullTurn;
            hotBrew.heat = .4999F;
            Brewing stirring;
            if (!stirring.Restore(hotBrew) || !labels.BrewHint(stirring, headset).contains("1.9/2") ||
                !labels.BrewHint(stirring, headset).contains("49%"))
            {
                return 9;
            }
            hotBrew.heat = .50F;
            if (!stirring.Restore(hotBrew) ||
                !labels.BrewHint(stirring, headset).contains(russian ? "Нагрев достаточный" : "Hot enough"))
            {
                return 10;
            }
            hotBrew.heat = 1;
            hotBrew.scorch = .201F;
            if (!stirring.Restore(hotBrew) ||
                !labels.BrewHint(stirring, headset).contains(russian ? "Кипение" : "Boiling") ||
                !labels.BrewHint(stirring, headset).contains(russian ? "Качество 79" : "Quality 79"))
            {
                return 11;
            }
            auto forging = Forging{};
            forging.work.energy.fill(2);
            ForgeModel hot;
            auto state = hot.GetState();
            state.temperature.fill(.71F);
            if (!hot.SetState(state) ||
                !labels.ForgeHint(forging, hot, {}, -46, headset, false)
                     .contains(russian ? "синими метками" : "blue marks"))
            {
                return 6;
            }
            for (auto product : {Product::Sword, Product::Dagger, Product::Heal, Product::StrongHeal, Product::Fortify,
                                 Product::StrongFortify})
            {
                const auto hint = labels.ResultHint(product, headset);
                if (!hint.contains(labels.Name(product)) || !hint.contains(russian ? "Держите" : "Hold"))
                {
                    return 3;
                }
            }
        }
    }
    std::cout << "English and Russian workshop hints passed.\n";
}
