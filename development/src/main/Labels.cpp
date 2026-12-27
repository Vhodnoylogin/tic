#include "tic/Feedback.h"
#include <algorithm>
#include <cmath>
#include <format>

namespace tic
{
namespace
{
struct FormulaText
{
    const char *stat, *base, *cut, *pieces, *whole, *ground, *first;
};
FormulaText Words(Formula f, bool russian)
{
    switch (f)
    {
    case Formula::Magicka:
        return russian ? FormulaText{"Магия", "Вино", "Красный горноцвет", "Красные лепестки", "Вересковое сердце",
                                     "Толчёное сердце", "Красный горноцвет"}
                       : FormulaText{"Magicka", "Wine", "Red flowers", "Red petals", "Briar heart",
                                     "Crushed heart", "Red mountain flower"};
    case Formula::Stamina:
        return russian ? FormulaText{"Запас сил", "Нордский мёд", "Торакс светлячка", "Кусочки торакса", "Большие рога",
                                     "Роговой порошок", "Торакс светлячка"}
                       : FormulaText{"Stamina", "Nord mead", "Torchbug thorax", "Thorax pieces", "Large antlers",
                                     "Antler powder", "Torchbug thorax"};
    default:
        return russian ? FormulaText{"Здоровье", "Вода", "Синий горноцвет", "Лепестки", "Пшеница",
                                     "Толчёная пшеница", "Синий горноцвет"}
                       : FormulaText{"Health", "Water", "Blue flowers", "Cut petals", "Wheat",
                                     "Ground wheat", "Blue mountain flower"};
    }
}
} // namespace

const char* Labels::Name(Product product) const
{
    if (product == Product::None)
    {
        return "";
    }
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
    case Product::RestoreMagicka:
        return "Восстановление магии I";
    case Product::StrongRestoreMagicka:
        return "Восстановление магии II";
    case Product::FortifyMagicka:
        return "Повышение магии I";
    case Product::StrongFortifyMagicka:
        return "Повышение магии II";
    case Product::RestoreStamina:
        return "Восстановление запаса сил I";
    case Product::StrongRestoreStamina:
        return "Восстановление запаса сил II";
    case Product::FortifyStamina:
        return "Повышение запаса сил I";
    case Product::StrongFortifyStamina:
        return "Повышение запаса сил II";
    default:
        return "";
    }
}

std::string Labels::Materials(Product product, const std::optional<Payment>& payment) const
{
    const Recipe recipe = Ingredients(product);
    if (!recipe.output)
    {
        return {};
    }
    const bool weapon = recipe.formula == Formula::Count;
    const auto words = Words(recipe.formula, russian);
    const bool missing = payment && !payment->Ready();
    std::string supplies;
    const auto add = [&](const char* name, int count)
    {
        if (count <= 0)
        {
            return;
        }
        if (!supplies.empty())
        {
            supplies += " + ";
        }
        if (count > 1 || (missing && weapon))
        {
            supplies += std::format("{} x ", count);
        }
        supplies += name;
    };
    if (!weapon && (missing ? payment->liquidMissing : FormulaFor(recipe.formula).liquid != 0))
    {
        add(words.base, 1);
    }
    add(weapon ? Pick("Iron ingot", "Железный слиток") : words.first,
        missing ? payment->firstMissing : static_cast<int>(recipe.count));
    add(weapon ? Pick("Leather strips", "Полоска кожи") : words.whole,
        missing ? int(payment->secondMissing) : 1);
    return missing ? std::format("{} {}", Pick("Need", "Нужно |"), supplies) : supplies;
}

std::string Labels::BrewHint(const Brewing& pot, bool vr, const std::optional<Payment>& payment) const
{
    const auto& b = pot.State();
    const auto words = Words(b.formula, russian);
    std::string text;
    const auto pour = vr ? Pick("Tilt over pot", "Наклоните над котлом")
                         : Pick("Aim over pot + hold Attack", "Цельтесь в котёл и держите атаку");
    const auto pouring = [&](const char* what, float fraction)
    { return std::format("{} | {} | {:.0f}%", what, pour, fraction * 100); };
    switch (b.step)
    {
    case Step::Base:
        text = pouring(words.base, b.volume);
        if (b.volume == 0)
        {
            const auto change = !vr ? Pick("Use to change recipe", "Выбор рецепта — Использовать")
                                : leftHanded ? Pick("Upright jug + left trigger to cycle",
                                                    "Держите кувшин прямо. Левый курок меняет рецепт")
                                             : Pick("Upright jug + right trigger to cycle",
                                                    "Держите кувшин прямо. Правый курок меняет рецепт");
            const auto item = FormulaFor(b.formula).bottles.front().product;
            text += std::format("<br>{}<br>{}", Materials(item, payment), change);
        }
        break;
    case Step::Slice:
        text = std::format("{} | {} | {}/4", words.cut,
                           vr ? Pick("Lift knife and chop at ring", "Поднимите нож и режьте у метки")
                              : Pick("Aim at ring and tap Attack", "Цельтесь в метку и нажмите атаку"),
                           b.slices);
        break;
    case Step::AddPetals:
        text = pouring(words.pieces, b.transfer);
        break;
    case Step::Crush:
        text = std::format("{} | {} | {}/4", words.whole,
                           vr ? Pick("Raise pestle and pound", "Поднимите пестик и толките")
                              : Pick("Aim at mortar and tap Attack", "Цельтесь в ступку и нажмите атаку"),
                           b.pounds);
        break;
    case Step::AddMeal:
        text = pouring(words.ground, b.transfer);
        break;
    case Step::Stir:
    {
        const auto advice = b.heat >= 1 ? Pick("Boiling lowers quality. Keep one direction.",
                                               "Кипение снижает качество. Мешайте в одну сторону.")
                            : b.heat >= .5F ? Pick("Hot enough. Finish both turns in one direction.",
                                                   "Нагрев достаточный. Закончите два круга в одну сторону.")
                            : Pick("Keep one direction. Simmer to 50%.", "Не меняйте направление. Прогрейте до 50%.");
        // Rounded values can otherwise advertise two turns or 50% before
        // those conditions have actually been reached.
        const float turns = std::floor(10 * std::abs(b.winding) / fullTurn) * .1F;
        text = std::format("{} | {:.1f}/2 {} | {} {}%<br>{}",
                           vr ? Pick("Circle inside liquid", "Ведите ложку по кругу")
                              : Pick("Hold Attack and circle in pot", "Держите атаку и ведите по кругу"),
                           turns, Pick("turns", "круга"), Pick("Heat", "Нагрев"), int(b.heat * 100), advice);
        break;
    }
    case Step::Scoop:
        text = vr ? Pick("Dip ladle upright into potion", "Опустите черпак в зелье вертикально")
                  : Pick("Aim into pot and hold Attack to fill ladle", "Зачерпните зелье, удерживая атаку");
        break;
    case Step::Decant:
    {
        const auto where = b.transfer > 0 ? (b.distilled ? Pick("Finish on the right", "Закончите справа")
                                                         : Pick("Finish on the left", "Закончите слева"))
                                          : Pick("Left filter to restore | Right still to fortify",
                                                 "Слева фильтр для восстановления | Справа перегонка для повышения");
        text = std::format("{} | {:.0f}%<br>{}",
                           vr ? Pick("Tip ladle into a funnel", "Наклоните черпак над воронкой")
                              : Pick("Aim at funnel and hold Attack", "Цельтесь в воронку и держите атаку"),
                           b.transfer * 100, where);
        break;
    }
    case Step::Filter:
        text = std::format("{} | {:.0f}%", Pick("Straining", "Процеживание"), 100 * b.time / CollectionTime(false));
        break;
    case Step::Distil:
        text = std::format("{} | {:.0f}%", Pick("Distilling", "Перегонка"), 100 * b.time / CollectionTime(true));
        break;
    case Step::Done:
        text = Pick("Bottled", "Зелье готово");
        break;
    }
    return std::format("<b>{}</b> | {} | {} {}<br>{}", Pick("Apothecary", "Алхимия"), words.stat,
                       Pick("Quality", "Качество"), int(pot.Quality()), text);
}

std::string Labels::ForgeHint(const Forging& forge, const ForgeModel& model, const Placement& pose, float fireX,
                              bool vr) const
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
        const auto gap = forge.Gap(model.GetState());
        if (!gap)
        {
            hint = Pick("Too thin. Start a new blank", "Слишком тонкая заготовка. Начните заново");
        }
        else
        {
            hint = OnAnvil(pose.StationPoint(*gap))
                       ? Pick("Strike between blue marks", "Бейте между синими метками")
                       : Pick("Slide blue marks onto the anvil", "Сместите синие метки на наковальню");
        }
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
                             forge.Fit(model.GetState()), forge.RequiredFit());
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

std::string Labels::ResultHint(Product product, bool vr, const std::optional<Payment>& payment,
                               std::optional<HoldProgress> hold) const
{
    auto text = std::format("<br><b>{}</b> | {}<br>", Name(product), Materials(product, payment));
    if (hold)
    {
        const auto action = hold->taking ? Pick("Take", "Забрать") : Pick("Discard", "Сбросить");
        return text + std::format("{} {}% | {}", action, hold->percent,
                                  Pick("Release to cancel", "Отпустите для отмены"));
    }
    if (!vr)
    {
        return text + Pick("Hold 1s | Attack to take | Block to discard",
                           "Держите 1 с | Атака — забрать | Блок — сбросить");
    }
    // Once quenched the hammer is hidden. Only the tongs remain visible.
    return text + (leftHanded ? Pick("Hold 1s | Left trigger to take | Right to discard",
                                     "Держите 1 с | Левый курок — забрать | Правый — сбросить")
                              : Pick("Hold 1s | Right trigger to take | Left to discard",
                                     "Держите 1 с | Правый курок — забрать | Левый — сбросить"));
}
} // namespace tic
