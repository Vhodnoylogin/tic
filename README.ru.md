# TIC — Trully Immersive Craft

[English](README.md) · [Руководство игрока](development/src/main/README.ru.md) · [Проверки](development/docs/testing/README.ru.md)

В TIC можно выковать клинок молотом и щипцами или вручную сварить зелье в Skyrim.
Версия **0.2.0 alpha** разрабатывается для Skyrim SE 1.7.104.0 и Skyrim VR 1.4.15.0.
Обе редакции используют один плагин SKSE. В кузнице доступны кинжал и меч.
В алхимической мастерской одну смесь можно процедить или перегнать.

Исходный код и оригинальные ресурсы TIC **бесплатны и открыты**
по [лицензии MIT](LICENSE). При распространении сохраняйте текст лицензии и
уведомление об авторских правах. Для зависимостей действуют
[их собственные условия](development/docs/third-party/README.md).

## Исходники и выпуск

```text
architecture/graph/      Исторические требования, решения и результаты проверок
development/docs/        Разработка, создание ресурсов и проверки
development/src/main/    Код SKSE, общие модели, настройки и руководства игрока
development/src/test/    Тесты моделей, архива и сценарии Skyrim Autotest
development/tools/       Создание ресурсов, сборка архива и подготовка профилей
target/                  Локальные результаты сборки и архивы вне Git
```

Разработка ведётся в ветке `develop`. [История и архитектура](architecture/README.md)
описывают происхождение настольного прототипа. В архив входят файлы мода,
руководства игрока, лицензии и перечень файлов с контрольными суммами.
Средства разработки и тесты остаются в репозитории.

## Установка

Установите собранный ZIP в отдельный профиль Mod Organizer 2. Включите подходящие
SKSE и Address Library, установите Visual C++ x64 и отключите старые версии TIC.
Оставьте модели и текстуры распакованными. ESP не нужен.

**F8** открывает кузницу, **F7** — алхимическую мастерскую. В VR уберите оружие
и удерживайте оба хвата 1,2 секунды. Поднимите левую руку для ковки или правую
для варки, затем отпустите оба хвата. [Управление, рецепты и русские подсказки](development/src/main/README.ru.md).

## Сборка и проверка

Для автономной проверки моделей в Windows выполните из корня репозитория

```powershell
cmake -S . -B target/model -A x64 -DTIC_BUILD_PLUGIN=OFF
cmake --build target/model --config Release
ctest --test-dir target/model -C Release --output-on-failure
```

Соберите [плагин](development/docs/engineering.md) и [игровые ресурсы](development/docs/ASSETS.md).
Затем выполните `python -B development/tools/package.py`. Архив по умолчанию
создаётся в `target/release/TIC-0.2.0-alpha-SE-VR.zip`.
[Порядок проверок](development/docs/testing/README.ru.md) охватывает автономные тесты
и игровые сценарии с виртуальным шлемом.

[Репозиторий](https://github.com/Vhodnoylogin/tic) · Разработано при участии [Codex от OpenAI](https://github.com/openai/codex).
