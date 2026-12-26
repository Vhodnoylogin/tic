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
