#include "tic/Feedback.h"
#include <iostream>

int main()
{
    using namespace tic;
    for (bool russian : {false, true})
    {
        const Labels labels{russian};
        for (bool left : {false, true})
        {
            const Labels vr{russian, left};
            const auto hand = left ? (russian ? "Левый курок" : "Left trigger")
                                   : (russian ? "Правый курок" : "Right trigger");
            const auto action = left ? (russian ? "Правый — сбросить" : "Right to discard")
                                     : (russian ? "Левый — сбросить" : "Left to discard");
            const auto hint = vr.ResultHint(Product::Sword, true);
            const auto jug = vr.BrewHint({}, true);
            if (!hint.contains(hand) || !hint.contains(action) ||
                !jug.contains(left ? (russian ? "Левый курок" : "left trigger")
                                   : (russian ? "Правый курок" : "right trigger")) ||
                vr.ResultHint(Product::Dagger, false).contains(hand))
            {
                return 12;
            }
            for (bool take : {false, true})
            {
                const auto text = vr.ResultHint(Product::Dagger, true, {}, HoldProgress{take, 60});
                if (!text.contains(take ? (russian ? "Забрать 60%" : "Take 60%")
                                        : (russian ? "Сбросить 60%" : "Discard 60%")) ||
                    !text.contains(russian ? "Отпустите" : "Release to cancel") ||
                    !text.contains(vr.Name(Product::Dagger)) || text.contains(hand))
                {
                    return 13;
                }
            }
        }
        for (bool headset : {false, true})
        {
            const auto title = labels.ForgeHint({}, ForgeModel{}, {}, -46, headset);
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
                !labels.ForgeHint(forging, hot, {}, -46, headset)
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
