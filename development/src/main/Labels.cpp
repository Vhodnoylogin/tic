#include "tic/Feedback.h"
#include <algorithm>
#include <cmath>
#include <format>

namespace tic
{
const char* Labels::Name(Product product) const
{
    if (!russian)
    {
        return Ingredients(product).name;
    }
    switch (product)
    {
    case Product::Dagger:
        return "Железный кинжал";
    case Product::Sword:
        return "Железный меч";
    case Product::Heal:
        return "Восстановление здоровья I";
    case Product::StrongHeal:
        return "Восстановление здоровья II";
    case Product::Fortify:
        return "Повышение здоровья I";
    case Product::StrongFortify:
        return "Повышение здоровья II";
    default:
        return "";
    }
}

std::string Labels::BrewHint(const Brewing& pot, bool vr) const
{
    const auto& b = pot.State();
    std::string text;
    const auto pour = vr ? Pick("Tilt over pot", "Наклоните над котлом")
                         : Pick("Aim over pot + hold Attack", "Цельтесь в котёл и держите атаку");
    const auto pouring = [&](const char* what, float fraction)
    { return std::format("{} | {} | {:.0f}%", what, pour, fraction * 100); };
    switch (b.step)
    {
    case Step::Base:
        text = pouring(Pick("Water", "Вода"), b.volume);
        break;
    case Step::Slice:
        text = std::format("{} | {} | {}/4", Pick("Blue flowers", "Синий горноцвет"),
                           vr ? Pick("Lift knife and chop at ring", "Поднимите нож и режьте у метки")
                              : Pick("Aim at ring and tap Attack", "Цельтесь в метку и нажмите атаку"),
                           b.slices);
        break;
    case Step::AddPetals:
        text = pouring(Pick("Cut petals", "Лепестки"), b.transfer);
        break;
    case Step::Crush:
        text = std::format("{} | {} | {}/4", Pick("Wheat", "Пшеница"),
                           vr ? Pick("Raise pestle and pound", "Поднимите пестик и толките зерно")
                              : Pick("Aim at mortar and tap Attack", "Цельтесь в ступку и нажмите атаку"),
                           b.pounds);
        break;
    case Step::AddMeal:
        text = pouring(Pick("Ground wheat", "Толчёная пшеница"), b.transfer);
        break;
    case Step::Stir:
        text = std::format("{} | {:.1f}/2 {} | {} {:.0f}%<br>{}",
                           vr ? Pick("Circle inside liquid", "Ведите ложку по кругу")
                              : Pick("Hold Attack and circle in pot", "Держите атаку и ведите по кругу"),
                           std::abs(b.winding) / fullTurn, Pick("turns", "круга"), Pick("Heat", "Нагрев"), b.heat * 100,
                           Pick("Keep one direction. Simmer to 50%.", "Не меняйте направление. Прогрейте до 50%."));
        break;
    case Step::Scoop:
        text = vr ? Pick("Dip ladle upright into potion", "Опустите черпак в зелье вертикально")
                  : Pick("Aim into pot and hold Attack to fill ladle", "Зачерпните зелье, удерживая атаку");
        break;
    case Step::Decant:
    {
        const auto where = b.transfer > 0 ? (b.distilled ? Pick("Finish on the right", "Закончите справа")
                                                         : Pick("Finish on the left", "Закончите слева"))
                                          : Pick("Left filter for healing | Right still for fortification",
                                                 "Слева фильтр для лечения | Справа перегонка для повышения здоровья");
        text = std::format("{} | {:.0f}%<br>{}",
                           vr ? Pick("Tip ladle into a funnel", "Наклоните черпак над воронкой")
                              : Pick("Aim at funnel and hold Attack", "Цельтесь в воронку и держите атаку"),
                           b.transfer * 100, where);
        break;
    }
    case Step::Filter:
        text = std::format("{} | {:.0f}%", Pick("Straining", "Процеживание"), b.time * 50);
        break;
    case Step::Distil:
        text = std::format("{} | {:.0f}%", Pick("Distilling", "Перегонка"), 100 * b.time / 5.5F);
        break;
    case Step::Done:
        text = Pick("Bottled", "Зелье готово");
        break;
    }
    return std::format("<b>{}</b> | {} {:.0f}<br>{}", Pick("Apothecary", "Алхимия"), Pick("Quality", "Качество"),
                       pot.Quality(), text);
}

std::string Labels::ForgeHint(const Forging& forge, const ForgeModel& model, const Placement& pose, float fireX,
                              bool vr, bool leftHanded) const
{
    const auto result = model.Evaluate();
    const auto& w = forge.work;
    const auto heat = result.averageTemperature;
    const bool atFire = std::abs(pose.base.x - fireX) < 18;
    const bool ready = forge.Ready(model.GetState());
    const int zone = 3 * w.reversed;
    const char* hint;
    if (w.quenched)
    {
        hint = Pick("Quenched", "Закалено");
    }
    else if (forge.immersion > 0)
    {
        hint = Pick("Hold in water...", "Держите в воде...");
    }
    else if (ready && heat >= 0.45F && std::abs(pose.base.x + fireX) < 12 && std::abs(pose.base.y) < 14)
    {
        hint = Pick("Dip the whole billet under water", "Полностью погрузите заготовку в воду");
    }
    else if (heat > 0.92F)
    {
        hint = Pick("Lift away from coals!", "Снимите с огня!");
    }
    else if (atFire && pose.base.z >= 16)
    {
        hint = Pick("Lower the billet onto the coals", "Опустите заготовку на угли");
    }
    else if (heat < 0.45F)
    {
        hint = atFire      ? Pick("Heat to gold, about 75%", "Нагрейте до 75%")
               : fireX < 0 ? Pick("Heat on left coals", "Нагрейте заготовку слева")
                           : Pick("Heat on right coals", "Нагрейте заготовку справа");
    }
    else if (ready)
    {
        hint = fireX < 0 ? Pick("Quench on right or keep shaping", "Закалите справа или продолжайте ковку")
                         : Pick("Quench on left or keep shaping", "Закалите слева или продолжайте ковку");
    }
    else if (!OnAnvil(pose.base) || pose.base.z > 0.25F)
    {
        hint = Pick("Rest flat on the anvil", "Положите на наковальню");
    }
    else if (forge.Progress() == 1)
    {
        hint = Pick("Work the untouched sections", "Прокуйте пропущенные участки");
    }
    else if (forge.Zone(zone) + forge.Zone(zone + 1) + forge.Zone(zone + 2) >= 3)
    {
        hint = Pick("Turn the billet over", "Переверните заготовку");
    }
    else
    {
        hint = Pick("Strike in rhythm from heel to tip", "Бейте в такт от пяты к острию");
    }
    const auto controls = vr ? (leftHanded ? Pick("Left trigger to select | Right to flip",
                                                  "Левый курок выбирает изделие | Правый переворачивает")
                                           : Pick("Right trigger to select | Left to flip",
                                                  "Правый курок выбирает изделие | Левый переворачивает"))
                             : Pick("Move stock | Attack to hit | Block to inspect<br>Jump to rotate | Block + Jump to "
                                    "flip | Use to select",
                                    "Двигайте металл клавишами ходьбы | Атака для удара<br>Прыжок для поворота | С "
                                    "блоком для переворота | Использовать для выбора");
    auto title = std::format("<b>{}</b> | {} {:.0f}% | {} {:.0f} | {} {:.0f}/{}<br>",
                             Name(w.sword ? Product::Sword : Product::Dagger), Pick("Heat", "Нагрев"), heat * 100,
                             Pick("Quality", "Качество"), result.quality, Pick("Fit", "Форма"),
                             forge.Fit(model.GetState()), w.sword ? 55 : 35);
    if (w.quenched)
    {
        return title + hint;
    }
    return title + std::format("{} {} | {} {:.0f}% / {} {:.0f}% / {} {:.0f}% | {} {}/{}<br>{}<br>{}",
                               Pick("Face", "Сторона"), w.reversed ? 'B' : 'A', Pick("Near", "Пята"),
                               forge.Zone(zone) * 100, Pick("Mid", "Центр"), forge.Zone(zone + 1) * 100,
                               Pick("Tip", "Острие"), forge.Zone(zone + 2) * 100, Pick("Rhythm", "В такт"), w.steady,
                               w.hotHits, hint, controls);
}

std::string Labels::ResultHint(Product product, bool vr) const
{
    const auto recipe = Ingredients(product);
    const auto cost = recipe.first == 0x5ACE4
                          ? std::format("{} x {} + {}", recipe.count, Pick("iron ingot", "железный слиток"),
                                        Pick("leather strips", "полоска кожи"))
                          : Pick("blue mountain flower + wheat", "синий горноцвет + пшеница");
    const auto actions =
        vr ? Pick("Hold tool trigger 1s to take | Other trigger to discard",
                  "Держите курок инструмента 1 с, чтобы забрать | Другой курок для отмены")
           : Pick("Hold Attack 1s to take | Block to discard", "Держите атаку 1 с, чтобы забрать | Блок для отмены");
    return std::format("<br><b>{}</b> | {}<br>{}", Name(product), cost, actions);
}
} // namespace tic
