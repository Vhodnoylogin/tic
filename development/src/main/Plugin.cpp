#include "tic/ForgeModel.h"
#include "tic/Scene.h"
#include "tic/Feedback.h"

#include <SKSE/SKSE.h>
#include <RE/S/SendHUDMessage.h>
#include <Windows.h>
#include <spdlog/sinks/basic_file_sink.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <format>
#include <memory>
#include <string>
#include <thread>
#include <type_traits>

namespace
{
using Clock = std::chrono::steady_clock;
constexpr std::uint32_t kSaveID = 0x31434954;
constexpr float kPi = 3.14159265359F;
constexpr const char* kHUDPath = "_root.TICAlphaInfo";
constexpr const char* kConfigPath = "Data\\SKSE\\Plugins\\TIC.ini";

void SetHUD(std::string text)
{
    if (const auto* tasks = SKSE::GetTaskInterface())
    {
        tasks->AddUITask(
            [text = std::move(text)]
            {
                auto* ui = RE::UI::GetSingleton();
                auto menu = ui ? ui->GetMenu<RE::HUDMenu>() : nullptr;
                if (!menu || !menu->uiMovie)
                {
                    return;
                }
                auto* movie = menu->uiMovie.get();
                RE::GFxValue field;
                if (!movie->GetVariable(&field, kHUDPath) || !field.IsObject())
                {
                    if (text.empty())
                    {
                        return;
                    }
                    RE::GFxValue root;
                    if (!movie->GetVariable(&root, "_root"))
                    {
                        return;
                    }
                    // The VR HUD is a projected surface. Keep text away from its
                    // far left edge and leave the tools visible beneath it.
                    const bool vr = REL::Module::IsVR();
                    RE::GFxValue args[]{"TICAlphaInfo", 16000, vr ? 362 : 25, vr ? 12 : 58, vr ? 490 : 440, 174};
                    root.Invoke("createTextField", nullptr, args, 6);
                    movie->GetVariable(&field, kHUDPath);
                    if (!field.IsObject())
                    {
                        return;
                    }
                    field.SetMember("html", RE::GFxValue(true));
                    field.SetMember("multiline", RE::GFxValue(true));
                    field.SetMember("wordWrap", RE::GFxValue(true));
                    field.SetMember("selectable", RE::GFxValue(false));
                    field.SetMember("background", RE::GFxValue(true));
                    field.SetMember("backgroundColor", RE::GFxValue(0x17191C));
                    field.SetMember("_alpha", RE::GFxValue(90));
                }
                field.SetMember("_visible", RE::GFxValue(!text.empty()));
                if (!text.empty())
                {
                    const std::string html =
                        "<font face='$EverywhereFont' size='18' color='#F3E7CE'>" + text + "</font>";
                    field.SetMember("htmlText", RE::GFxValue(html.c_str()));
                    RE::GFxValue height;
                    if (field.GetMember("textHeight", &height) && height.IsNumber())
                    {
                        field.SetMember("_height", RE::GFxValue(std::clamp(height.GetNumber() + 9.0, 28.0, 215.0)));
                    }
                }
            });
    }
}

using namespace tic;
constexpr std::uint32_t kWorkID = 0x32434954;
constexpr std::uint32_t kBrewID = 0x33434954;
std::atomic<bool> highRate{};
bool MenuBlocked()
{
    auto* ui = RE::UI::GetSingleton();
    return !ui || ui->GameIsPaused() || ui->IsMenuOpen(RE::Console::MENU_NAME) ||
           ui->IsMenuOpen(RE::InventoryMenu::MENU_NAME) || ui->IsMenuOpen(RE::TweenMenu::MENU_NAME) ||
           ui->IsMenuOpen(RE::JournalMenu::MENU_NAME) || ui->IsMenuOpen(RE::MainMenu::MENU_NAME) ||
           ui->IsMenuOpen(RE::LoadingMenu::MENU_NAME) || ui->IsMenuOpen(RE::DialogueMenu::MENU_NAME);
}

void Notify(const char* text)
{
    RE::SendHUDMessage::ShowHUDMessage(text);
}

struct ViewRay
{
    RE::NiPoint3 origin, direction;
};

std::optional<ViewRay> DesktopRay()
{
    auto* camera = RE::Main::WorldRootCamera();
    ViewRay ray{};
    // WindowPointToRay normalizes x/y by the supplied window dimensions.
    // Sample its centre independently of desktop DPI and game resolution.
    if (!camera || !camera->WindowPointToRay(1, 1, ray.origin, ray.direction, 2.0F, 2.0F) ||
        !Finite(Vector(ray.origin)) || !Finite(Vector(ray.direction)) || ray.direction.SqrLength() < 0.0001F)
    {
        return {};
    }
    ray.direction.Unitize();
    return ray;
}

class Session final : public RE::BSTEventSink<RE::InputEvent*>
{
  public:
    void Install()
    {
        headset_ = REL::Module::IsVR();
        const auto setting = [](const char* section, const char* name, int initial, int lo, int hi)
        {
            const auto value = static_cast<int>(GetPrivateProfileIntA(section, name, initial, kConfigPath));
            return value >= lo && value <= hi ? value : initial;
        };
        labels_.russian = setting("Interface", "Russian", 0, 0, 1) != 0;
        forgeKey_ = setting("Controls", "StartKey", 66, 1, 255);
        brewKey_ = setting("Controls", "AlchemyKey", 65, 1, 255);
        if (brewKey_ == forgeKey_)
        {
            brewKey_ = forgeKey_ == 65 ? 66 : 65;
        }
        leftHand_ = headset_ && setting("VR", "LeftHanded", 0, 0, 1);
        labels_.leftHanded = leftHand_;
        fireX_ = leftHand_ ? 46.0F : -46.0F;
        pitch_ = setting("VR", "PitchDegrees", 0, -70, 70) * kPi / 180;
        drop_ = float(setting("VR", "HeightBelowEyes", 53, 15, 70));
        reach_ = float(setting("VR", "Distance", 47, 32, 75));
        gestures_ = setting("VR", "Gestures", 1, 0, 1) != 0;
        trace_ = setting("Debug", "Trace", 0, 0, 1) != 0;
        if (auto log = spdlog::default_logger(); trace_ && log && log->name() == "TIC")
        {
            log->set_level(spdlog::level::debug);
        }
        haptics_ = setting("VR", "Haptics", 1, 0, 1) != 0;
        if (headset_ && setting("VR", "ToolGrip", 1, 0, 1))
        {
            hands_.Connect();
        }
        if (auto* input = RE::BSInputDeviceManager::GetSingleton())
        {
            input->AddEventSink(this);
        }
        SKSE::log::info("TIC ready: VR={} forge={} alchemy={} leftHand={}", headset_, forgeKey_, brewKey_, leftHand_);
    }
    void Start(Station kind)
    {
        auto* p = RE::PlayerCharacter::GetSingleton();
        auto* map = RE::ControlMap::GetSingleton();
        if (Active() || !p || !map || MenuBlocked() || !p->Get3D() || !p->GetParentCell() || p->IsDead() ||
            p->IsInCombat())
        {
            return;
        }
        SKSE::log::debug("TIC preparing workstation");
        // Attach beside the body, never to a moving bone. In SE interiors
        // the raw cell root can be skipped by the room/portal culler.
        auto* body = p->Get3D(false);
        auto* parent = body ? body->parent : nullptr;
        if (!parent)
        {
            return;
        }
        origin_ = p->GetPosition();
        previousAngle_ = p->GetAngle();
        cell_ = p->GetParentCell()->GetFormID();
        yaw_ = previousAngle_.z;
        RE::NiTransform anchor{};
        if (headset_)
        {
            if (!vr_.Read(*p))
            {
                Notify(labels_.Pick("TIC: two tracked VR controllers required.",
                                    "TIC. Нужно отслеживание двух контроллеров."));
                return;
            }
            if (p->AsActorState()->IsWeaponDrawn())
            {
                Notify(labels_.Pick("TIC: sheathe weapons first.", "Сначала уберите оружие."));
                return;
            }
            const auto forward = vr_.head.rotate.GetVectorY();
            if (std::hypot(forward.x, forward.y) < 0.2F)
            {
                return;
            }
            yaw_ = std::atan2(forward.x, forward.y);
            anchor.rotate.SetEulerAnglesXYZ(0, 0, yaw_);
            anchor.scale = kind == Station::Forge ? 0.78F : 0.88F;
            const float side = kind == Station::Forge ? (leftHand_ ? -7.0F : 7.0F) : 0;
            anchor.translate = vr_.head.translate + anchor.rotate * RE::NiPoint3(side, reach_, -drop_);
        }
        else
        {
            anchor.rotate.SetEulerAnglesXYZ(0, 0, yaw_);
            anchor.translate = origin_ + anchor.rotate * RE::NiPoint3(0, 80, 70);
        }
        SKSE::log::debug("TIC loading models");
        if (!scene_.Open(kind, parent, anchor, model_, forge_.Result(), pot_, fireX_))
        {
            Notify(labels_.Pick("TIC: could not load workshop. See TIC.log.",
                                "Мастерская не загрузилась. Подробности в TIC.log."));
            return;
        }
        SKSE::log::debug("TIC models attached");
        if (headset_)
        {
            // A Vive grip can have toggled sneaking. Disabling the station's
            // native controls below can undo it, moving HMD and wands together.
            // Do not expose an anchor sampled before that transition.
            scene_.root->SetAppCulled(true);
            placementDelay_ = .25F;
        }
        else
        {
            if (auto* camera = RE::PlayerCamera::GetSingleton())
            {
                previousCamera_ = camera->currentState ? camera->currentState->id : 0;
                camera->ForceFirstPerson();
            }
            p->SetLooking(0.6F);
            centerFrames_ = 3;
        }
        using Flag = RE::UserEvents::USER_EVENT_FLAG;
        constexpr auto mask =
            static_cast<std::uint32_t>(Flag::kMovement) | static_cast<std::uint32_t>(Flag::kFighting) |
            static_cast<std::uint32_t>(Flag::kActivate) | static_cast<std::uint32_t>(Flag::kJumping) |
            static_cast<std::uint32_t>(Flag::kSneaking) | static_cast<std::uint32_t>(Flag::kPOVSwitch);
        std::uint32_t enabled{}, stored{};
        SKSE::log::debug("TIC taking station controls");
        map->GetControlsState(enabled, stored);
        disabled_ = mask & enabled;
        if (disabled_)
        {
            map->ToggleControls(static_cast<Flag>(disabled_), false, false);
        }
        station_ = kind;
        highRate = true;
        pose_ = {{}, 0, forge_.work.reversed != 0};
        returnTime_ = 1;
        trackingLost_ = 0;
        hudTime_ = 1;
        lastTick_ = Clock::now();
        Interrupt();
        SKSE::log::info("TIC entered {} cell={:08X} anchor=({:.2f},{:.2f},{:.2f}) yaw={:.3f}",
                        kind == Station::Forge ? "forge" : "alchemy", cell_, anchor.translate.x, anchor.translate.y,
                        anchor.translate.z, yaw_);
        if (trace_)
        {
            inspectPending_ = true;
            scene_.Inspect(*p);
        }
        if (Result() != Product::None)
        {
            Notify(labels_.Name(Result()));
        }
        else if (kind == Station::Forge && !model_.GetState().strikeCount)
        {
            Notify(labels_.Pick("TIC: heat the billet, then work both faces.",
                                "Нагрейте заготовку и проковите обе стороны."));
        }
        else if (kind == Station::Alchemy && pot_.State().step == Step::Base)
        {
            Notify(labels_.Pick("TIC: pour the base into the cauldron.", "Налейте основу в котёл."));
        }
    }

    void Stop(bool restore = true)
    {
        if (!Active())
        {
            return;
        }
        station_ = Station::None;
        highRate = false;
        Interrupt();
        if (auto* map = RE::ControlMap::GetSingleton(); map && disabled_)
        {
            map->ToggleControls(static_cast<RE::UserEvents::USER_EVENT_FLAG>(disabled_), true, false);
        }
        disabled_ = 0;
        scene_.Close();
        if (!headset_ && restore)
        {
            if (auto* player = RE::PlayerCharacter::GetSingleton(); player && player->Get3D())
            {
                player->SetHeading(previousAngle_.z);
                player->SetLooking(previousAngle_.x);
            }
            if (previousCamera_ == static_cast<std::uint32_t>(RE::CameraState::kThirdPerson))
            {
                if (auto* camera = RE::PlayerCamera::GetSingleton())
                {
                    camera->ForceThirdPerson();
                }
            }
        }
        SetHUD("");
        SKSE::log::info("TIC exited: hits={}, brewStep={}", model_.GetState().strikeCount, int(pot_.State().step));
    }
    void Reset()
    {
        Stop(false);
        model_.Reset();
        forge_ = {};
        pot_ = {};
        entry_.Interrupt();
    }

    void Tick()
    {
        const auto now = Clock::now();
        const float dt = std::chrono::duration<float>(now - lastTick_).count();
        lastTick_ = now;
        if (!Active() && (!headset_ || !gestures_))
        {
            return;
        }
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (MenuBlocked())
        {
            Interrupt();
            return;
        }
        if (!player || !player->Get3D() || !player->GetParentCell() || player->IsDead() || player->IsInCombat())
        {
            if (trace_ && Active())
            {
                SKSE::log::info("TIC interrupted: player unavailable, dead or in combat");
            }
            Stop();
            entry_.Interrupt();
            return;
        }
        if (Active() && (player->GetParentCell()->GetFormID() != cell_ ||
                         (player->GetPosition() - origin_).Length() > 100 || !scene_.root->parent))
        {
            if (trace_)
            {
                SKSE::log::info("TIC departed: cell={:08X} distance={:.1f} attached={}",
                                player->GetParentCell()->GetFormID(), (player->GetPosition() - origin_).Length(),
                                scene_.root->parent != nullptr);
            }
            Stop();
            return;
        }
        if (dt <= 0 || dt > 0.09F)
        {
            Interrupt();
            return;
        }
        if (headset_)
        {
            if (!vr_.Read(*player))
            {
                if (trace_ && (traceTime_ += dt) >= 3)
                {
                    SKSE::log::info("TIC waiting for tracked hands");
                    traceTime_ = 0;
                }
                Interrupt();
                if (Active() && (trackingLost_ += dt) > 1.5F)
                {
                    Stop();
                    Notify(labels_.Pick("TIC: tracking lost. Progress retained.",
                                        "Слежение потеряно. Прогресс сохранён."));
                }
                return;
            }
            trackingLost_ = 0;
            if (Active() && placementDelay_ > 0)
            {
                placementDelay_ -= dt;
                if (placementDelay_ > 0)
                {
                    return;
                }
                auto anchor = scene_.root->world;
                anchor.translate.z = vr_.head.translate.z - drop_;
                scene_.root->local = scene_.root->parent->world.Invert() * anchor;
                scene_.root->SetAppCulled(false);
                scene_.Present(0);
                if (trace_)
                {
                    SKSE::log::info("TIC placed sneak={} playerZ={:.2f} headZ={:.2f} stationZ={:.2f}",
                                    player->IsSneaking(), player->GetPosition().z, vr_.head.translate.z,
                                    scene_.root->world.translate.z);
                }
            }
            if (trace_ && lastGrips_ != vr_.grips)
            {
                lastGrips_ = vr_.grips;
                const auto z = player->GetPosition().z;
                SKSE::log::info("TIC grips={} sneak={} playerZ={:.2f} headZ={:.2f} eyeHeight={:.2f}", int(lastGrips_),
                                player->IsSneaking(), z, vr_.head.translate.z, vr_.head.translate.z - z);
            }
            const auto currentCell = player->GetParentCell()->GetFormID();
            if (gestureCell_ != currentCell || vr_.leftTrigger || vr_.rightTrigger ||
                player->AsActorState()->IsWeaponDrawn())
            {
                gestureCell_ = currentCell;
                entry_.Interrupt();
            }
            const bool wasPending = entry_.Pending();
            const auto select = entry_.Update(vr_.grips, vr_.left.translate.z - vr_.right.translate.z, dt);
            if (gestures_ && !wasPending && entry_.Pending())
            {
                if (haptics_)
                {
                    vr_.Pulse(true, 800);
                    vr_.Pulse(false, 800);
                }
                if (trace_)
                {
                    const auto z = player->GetPosition().z;
                    SKSE::log::info("TIC grip held sneak={} playerZ={:.2f} headZ={:.2f} eyeHeight={:.2f}",
                                    player->IsSneaking(), z, vr_.head.translate.z, vr_.head.translate.z - z);
                }
            }
            if (gestures_ && select != Station::None)
            {
                if (Active())
                {
                    Stop();
                }
                else
                {
                    Start(select);
                }
                return;
            }
            if (!Active())
            {
                return;
            }
            primary_ = leftHand_ ? vr_.leftTrigger : vr_.rightTrigger;
            secondary_ = leftHand_ ? vr_.rightTrigger : vr_.leftTrigger;
            if ((vr_.grips == Grips::Both || entry_.Pending()) && gestures_)
            {
                finish_.Interrupt();
                forge_.Interrupt();
                swing_.Interrupt();
                pot_.Interrupt();
                return;
            }
            if ((vr_.head.translate - scene_.root->world.translate).Length() > 145)
            {
                Stop();
                return;
            }
        }
        else
        {
            LimitView(*player);
        }
        if (trace_ && (traceTime_ += dt) >= 0.5F)
        {
            traceTime_ = 0;
            if (inspectPending_)
            {
                scene_.Inspect(*player);
                inspectPending_ = false;
            }
            if (headset_)
            {
                const auto l = vr_.Local(scene_.root->world, true, pitch_),
                           r = vr_.Local(scene_.root->world, false, pitch_);
                const auto& tool = leftHand_ ? l : r;
                SKSE::log::info("TIC hands L {:.2f} {:.2f} {:.2f} R {:.2f} {:.2f} {:.2f} toolForward {:.2f} {:.2f} {:.2f} "
                                "up {:.2f} {:.2f} {:.2f}",
                                l.grip.x, l.grip.y, l.grip.z, r.grip.x, r.grip.y, r.grip.z, tool.forward.x,
                                tool.forward.y, tool.forward.z, tool.up.x, tool.up.y, tool.up.z);
            }
            else if (const auto ray = DesktopRay())
            {
                const auto inverse = scene_.root->world.Invert();
                const auto forward = inverse.rotate * ray->direction;
                const auto at = inverse * ray->origin;
                const auto angle = player->GetAngle();
                SKSE::log::info("TIC view eye {:.2f} {:.2f} {:.2f} forward {:.3f} {:.3f} {:.3f} pitch {:.3f} "
                                "yaw {:.3f} centre frames {}",
                                at.x, at.y, at.z, forward.x, forward.y, forward.z, angle.x, angle.z, centerFrames_);
            }
            if (station_ == Station::Forge)
            {
                SKSE::log::info("TIC stock {:.1f} {:.1f} {:.1f} heat {:.2f} shape {} hits {} aim={}", pose_.base.x,
                                pose_.base.y, pose_.base.z, model_.Evaluate().averageTemperature,
                                scene_.stock.Mesh().vertices.size(), model_.GetState().strikeCount, aim_.has_value());
            }
            else
            {
                SKSE::log::info("TIC brew {} water {:.2f} turns {:.2f} tip {:.2f} {:.2f} {:.2f} tilt {:.2f}",
                                int(pot_.State().step), pot_.State().volume, pot_.State().winding / fullTurn,
                                lastTool_.tip.x, lastTool_.tip.y, lastTool_.tip.z, lastTool_.tilt);
            }
        }
        const bool cycle = headset_ ? primary_ && !previousPrimary_ : cycleRequested_ && !primary_ && !secondary_;
        cycleRequested_ = false;
        const auto result = Result();
        const auto previousHold = finish_.Progress();
        const auto intent = finish_.Update(primary_, secondary_, result != Product::None, dt);
        if (intent == Intent::Clear || intent == Intent::Craft || intent == Intent::Practice)
        {
            Complete(intent, result);
            return;
        }
        if (intent == Intent::Warn || intent == Intent::Block)
        {
            const auto hold = finish_.Progress();
            if (previousHold != hold)
            {
                // A supply may have arrived since the last idle quote.
                // Read once at the start of each choice, not at every tick.
                if (hold && (!previousHold || previousHold->taking != hold->taking))
                {
                    priced_ = Product::None;
                }
                RefreshHUD(now);
            }
            if (intent == Intent::Warn)
            {
                SetHUD(
                    labels_.Pick("<b>Discard current work?</b><br>Release now to keep it. No materials will be spent.",
                                 "<b>Выбросить заготовку или смесь?</b><br>Отпустите кнопки, чтобы продолжить. "
                                 "Материалы останутся."));
            }
            swing_.Interrupt();
            pot_.Interrupt();
            forge_.Interrupt();
            animation_ = -1;
            return;
        }
        if (intent == Intent::Resume || previousHold)
        {
            hudTime_ = 1;
        }
        if (result == Product::None && station_ == Station::Forge)
        {
            if (headset_)
            {
                ForgeVR(dt);
            }
            else
            {
                ForgeDesktop(dt);
            }
        }
        else if (result == Product::None)
        {
            Alchemy(dt, cycle);
        }
        else if (station_ == Station::Forge)
        {
            InspectBlade(dt);
        }
        if (!Active())
        {
            return;
        }
        previousPrimary_ = primary_;
        previousSecondary_ = secondary_;
        if (headset_)
        {
            hands_.Present(station_, pot_.State().step, forge_.work.quenched != 0, leftHand_);
        }
        scene_.Present(dt);
        if ((hudTime_ += dt) >= 0.2F)
        {
            RefreshHUD(now);
            hudTime_ = 0;
        }
    }

    RE::BSEventNotifyControl ProcessEvent(RE::InputEvent* const* events, RE::BSTEventSource<RE::InputEvent*>*) override
    {
        constexpr auto next = RE::BSEventNotifyControl::kContinue;
        if (!events || !*events || MenuBlocked())
        {
            return next;
        }
        auto* names = RE::UserEvents::GetSingleton();
        auto* map = RE::ControlMap::GetSingleton();
        for (auto* event = *events; event; event = event->next)
        {
            auto* button = event->AsButtonEvent();
            if (button && button->GetDevice() == RE::INPUT_DEVICE::kKeyboard && button->IsDown() &&
                (button->GetIDCode() == forgeKey_ || button->GetIDCode() == brewKey_))
            {
                // Do not load models or change control masks while dispatching input.
                const auto kind = button->GetIDCode() == forgeKey_ ? Station::Forge : Station::Alchemy;
                SKSE::GetTaskInterface()->AddTask(
                    [this, kind]
                    {
                        if (Active())
                        {
                            Stop();
                        }
                        else
                        {
                            Start(kind);
                        }
                    });
                break;
            }
            if (!Active() || headset_ || !map || !names)
            {
                continue;
            }
            if (button)
            {
                const auto action = [&](const RE::BSFixedString& name)
                {
                    return button->QUserEvent() == name ||
                           button->GetIDCode() == map->GetMappedKey(name.c_str(), button->GetDevice());
                };
                if (action(names->readyWeapon) && button->IsDown())
                {
                    SKSE::log::debug("TIC closing on ready weapon device={} id={}", int(button->GetDevice()),
                                     button->GetIDCode());
                    Stop();
                    break;
                }
                if (action(names->leftAttack))
                {
                    secondary_ = button->IsPressed();
                }
                if (action(names->rightAttack))
                {
                    primary_ = button->IsPressed();
                    if (button->IsDown() && Result() == Product::None)
                    {
                        if (station_ == Station::Forge && !secondary_ && animation_ < 0 && aim_ && OnAnvil(pose_.base))
                        {
                            strike_ = *aim_;
                            animation_ = 0;
                        }
                        else if (station_ == Station::Alchemy && animation_ < 0 &&
                                 (pot_.State().step == Step::Slice || pot_.State().step == Step::Crush))
                        {
                            animation_ = 0;
                        }
                    }
                }
                if (station_ == Station::Alchemy && action(names->activate) && button->IsDown())
                {
                    cycleRequested_ = true;
                }
                if (station_ != Station::Forge || Result() != Product::None)
                {
                    continue;
                }
                if (action(names->jump) && button->IsDown() && animation_ < 0)
                {
                    if (secondary_)
                    {
                        Flip();
                    }
                    else
                    {
                        pose_.yaw = std::remainder(pose_.yaw + kPi * 0.5F, 2 * kPi);
                    }
                }
                if (action(names->activate) && button->IsDown())
                {
                    forge_.work.sword ^= 1;
                }
                const RE::BSFixedString* keys[]{&names->forward, &names->back, &names->strafeLeft, &names->strafeRight};
                for (int i = 0; i < 4; ++i)
                {
                    if (action(*keys[i]))
                    {
                        moving_[i] = button->IsPressed();
                    }
                }
            }
            else if (auto* stick = event->AsThumbstickEvent(); stick && stick->IsLeft())
            {
                stickX_ = std::abs(stick->xValue) > 0.15F ? stick->xValue : 0;
                stickY_ = std::abs(stick->yValue) > 0.15F ? stick->yValue : 0;
            }
        }
        return next;
    }

    void Save(SKSE::SerializationInterface* serial)
    {
        const auto write = [&](std::uint32_t id, const auto& value, std::uint32_t version = 1)
        {
            static_assert(std::is_trivially_copyable_v<std::decay_t<decltype(value)>>);
            if (!serial->WriteRecord(id, version, &value, sizeof(value)))
            {
                SKSE::log::error("TIC save failed {:08X}", id);
            }
        };
        write(kSaveID, model_.GetState());
        write(kWorkID, forge_.work);
        write(kBrewID, pot_.State(), Brewing::recordVersion);
    }
    void Load(SKSE::SerializationInterface* serial)
    {
        Reset();
        std::uint32_t type{}, version{}, size{};
        ForgeState state{};
        Work work{};
        bool stock = false, progress = false;
        while (serial->GetNextRecordInfo(type, version, size))
        {
            if (type == kBrewID)
            {
                std::array<std::byte, sizeof(Batch)> bytes{};
                if (size > bytes.size() || serial->ReadRecordData(bytes.data(), size) != size ||
                    !pot_.RestoreRecord(version, std::span(bytes).first(size)))
                {
                    SKSE::log::warn("Rejected invalid TIC batch v{} size={}", version, size);
                }
                continue;
            }
            if (version != 1)
            {
                continue;
            }
            const auto read = [&](auto& value)
            { return size == sizeof(value) && serial->ReadRecordData(&value, size) == size; };
            if (type == kSaveID)
            {
                stock = read(state);
            }
            if (type == kWorkID)
            {
                progress = read(work);
            }
        }
        if (stock && model_.SetState(state) && progress && work.hotHits <= state.strikeCount)
        {
            if (!forge_.Restore(work) || (work.quenched && !forge_.Ready(state)))
            {
                forge_ = {};
            }
        }
        SKSE::log::info("TIC loaded: hits={}, brewStep={}, formula={}", model_.GetState().strikeCount,
                        int(pot_.State().step), int(pot_.State().formula));
    }

  private:
    bool Active() const { return station_ != Station::None; }
    Product Result() const { return station_ == Station::Alchemy ? pot_.Result() : forge_.Result(); }
    void RefreshHUD(Clock::time_point now)
    {
        // Refresh only while a price is visible. Selection, menus and a failed
        // confirmation invalidate the preview. Exchange never trusts this cache.
        auto offered = Result();
        if (station_ == Station::Alchemy && pot_.State().step == Step::Base && !pot_.State().volume)
        {
            offered = FormulaFor(pot_.State().formula).bottles.front().product;
        }
        if (offered != Product::None &&
            (offered != priced_ || now - checked_ >= std::chrono::seconds(2)))
        {
            payment_ = CheckSupplies(offered);
            checked_ = now;
        }
        priced_ = offered;
        auto text = station_ == Station::Forge
                        ? labels_.ForgeHint(forge_, model_, pose_, fireX_, headset_)
                        : labels_.BrewHint(pot_, headset_, payment_);
        if (Result() != Product::None)
        {
            text += labels_.ResultHint(Result(), headset_, payment_, finish_.Progress());
        }
        else if (headset_ && gestures_)
        {
            text += labels_.Pick("<br>Exit: hold both grips, one hand higher, then release",
                                 "<br>Выход. Зажмите оба хвата, одна рука выше, затем отпустите");
        }
        else
        {
            text +=
                labels_.Pick("<br>Exit: press station key again", "<br>Для выхода снова нажмите клавишу станка");
        }
        SetHUD(std::move(text));
    }

    void Interrupt()
    {
        hands_.Release();
        priced_ = Product::None;
        entry_.Interrupt();
        forge_.Interrupt();
        swing_.Interrupt();
        pot_.Interrupt();
        aim_.reset();
        primary_ = secondary_ = cycleRequested_ = false;
        previousPrimary_ = previousSecondary_ = true;
        moving_.fill(false);
        stickX_ = stickY_ = 0;
        finish_.Interrupt();
        animation_ = -1;
    }
    void Complete(Intent intent, Product result)
    {
        if (intent == Intent::Craft)
        {
            if (!Exchange(result))
            {
                priced_ = Product::None;
                hudTime_ = 1;
                Notify(labels_.Pick("TIC: no exchange. Item retained.", "Обмен не состоялся. Предмет сохранён."));
                return;
            }
            scene_.Sound(station_ == Station::Forge ? 0x10C646 : 0xC8C74, {});
            Notify(labels_.Name(result));
        }
        else if (intent == Intent::Practice)
        {
            Notify(labels_.Pick("TIC: practice complete. Nothing consumed.",
                                "Тренировка окончена. Материалы не потрачены."));
        }
        else
        {
            Notify(labels_.Pick("TIC: work discarded. Nothing consumed.", "Работа сброшена. Материалы не потрачены."));
        }
        if (station_ == Station::Forge)
        {
            model_.Reset();
            forge_ = {};
        }
        else
        {
            pot_ = {};
        }
        Stop();
    }
    void Flip()
    {
        pose_.reversed = !pose_.reversed;
        forge_.work.reversed = pose_.reversed;
        swing_.Interrupt();
        aim_.reset();
        if (headset_ && haptics_)
        {
            vr_.Pulse(!leftHand_, 650);
        }
    }

    void LimitView(RE::PlayerCharacter& player)
    {
        const auto angle = player.GetAngle();
        if (centerFrames_ > 0)
        {
            // Character height and first-person camera mods can shift the optical
            // centre. Align once after the camera switch, then leave aiming to the player.
            auto* camera = RE::Main::WorldRootCamera();
            auto* view = RE::PlayerCamera::GetSingleton();
            if (view && camera && view->currentState &&
                view->currentState->id == static_cast<std::uint32_t>(RE::CameraState::kFirstPerson))
            {
                if (--centerFrames_ != 0)
                {
                    return;
                }
                const float z = station_ == Station::Forge ? 3.0F : 12.0F;
                auto delta = scene_.root->world * RE::NiPoint3{0, 0, z} - camera->world.translate;
                const float distance = std::hypot(delta.x, delta.y);
                if (distance > 50 && distance < 120 && delta.z < 0)
                {
                    player.SetHeading(std::atan2(delta.x, delta.y));
                    player.SetLooking(std::clamp(std::atan2(-delta.z, distance), 0.05F, 1.22F));
                    return;
                }
            }
        }
        const float limit = secondary_ ? 1.25F : 0.88F;
        const float yaw = yaw_ + std::clamp(std::remainder(angle.z - yaw_, 2 * kPi), -limit, limit);
        const float pitch = std::clamp(angle.x, secondary_ ? -0.3F : 0.05F, 1.22F);
        if (std::abs(pitch - angle.x) > 0.0001F)
        {
            player.SetLooking(pitch);
        }
        if (std::abs(std::remainder(yaw - angle.z, 2 * kPi)) > 0.0001F)
        {
            player.SetHeading(yaw);
        }
    }

    void Strike(Blow hit)
    {
        const auto previous = model_.GetState();
        if (!model_.Strike(hit.local, hit.strength))
        {
            return;
        }
        if (!scene_.stock.Update(StockMesh(model_)))
        {
            SKSE::log::error("Cannot update stock: {}", scene_.stock.LastError());
            (void)model_.SetState(previous);
            Stop();
            return;
        }
        const auto report = forge_.Record(hit.local, hit.strength, model_.GetState());
        const auto point = pose_.StationPoint(hit.local);
        if (report.worked)
        {
            scene_.StrikeAt(point, 0.6F + hit.strength * 0.6F);
        }
        scene_.Sound(report.worked ? 0x40410 : 0xEA51B, point, report.steady ? 1.10F : 0.96F);
        if (headset_ && haptics_)
        {
            vr_.Pulse(leftHand_, static_cast<unsigned short>(700 + hit.strength * 2800));
            vr_.Pulse(!leftHand_, 400);
        }
        SKSE::log::info("TIC strike {} y={:.2f} zone={} force={:.2f} heat={:.2f} steady={}",
                        model_.GetState().strikeCount, hit.local.y, report.zone, hit.strength, report.temperature,
                        report.steady);
    }

    void InspectBlade(float dt)
    {
        if (headset_)
        {
            const auto tongs = vr_.Local(scene_.root->world, !leftHand_, pitch_);
            if (std::hypot(tongs.forward.x, tongs.forward.y) >= 0.12F)
            {
                pose_ = HoldTongs(tongs, pose_.reversed);
            }
        }
        else if (returnTime_ < 1)
        {
            returnTime_ = std::min(1.0F, returnTime_ + dt / .8F);
            const float u = returnTime_ * returnTime_ * (3 - 2 * returnTime_);
            pose_.base = bathPose_.base * (1 - u) + Vec3{0, 0, 48 * u * (1 - u)};
            pose_.yaw = bathPose_.yaw * (1 - u);
        }
        scene_.PlaceStock(pose_);
    }

    bool UpdateStock(float dt)
    {
        scene_.PlaceStock(pose_);
        if (forge_.Advance(model_, pose_, fireX_, dt))
        {
            if (!scene_.stock.Update(StockMesh(model_, forge_.Result())))
            {
                SKSE::log::error("TIC finished blade: {}", scene_.stock.LastError());
                Stop();
                return false;
            }
            scene_.DisplayBlade();
            bathPose_ = pose_;
            returnTime_ = 0;
            scene_.Splash();
            scene_.Sound(0x109E6D, pose_.base);
            if (headset_ && haptics_)
            {
                vr_.Pulse(!leftHand_, 1700);
            }
            SKSE::log::info("TIC quenched: fit={:.1f}", forge_.Fit(model_.GetState()));
            hudTime_ = 1;
            return false;
        }
        const auto& temperatures = model_.GetState().temperature;
        float sum = 0;
        for (float t : temperatures)
        {
            sum += t;
        }
        scene_.stock.SetHeat(sum / kSectionCount);
        scene_.MarkGap(pose_, OnAnvil(pose_.base) && pose_.base.z <= .25F ? forge_.Gap(model_.GetState())
                                                                         : std::nullopt);
        return true;
    }

    void ForgeVR(float dt)
    {
        if (primary_ && !previousPrimary_)
        {
            forge_.work.sword ^= 1;
        }
        if (secondary_ && !previousSecondary_)
        {
            Flip();
        }
        const auto tongs = vr_.Local(scene_.root->world, !leftHand_, pitch_);
        const auto hammer = vr_.Local(scene_.root->world, leftHand_, pitch_);
        if (std::hypot(tongs.forward.x, tongs.forward.y) < 0.12F)
        {
            swing_.Interrupt();
            return;
        }
        const auto held = HoldTongs(tongs, forge_.work.reversed != 0);
        if (Distance(held.base, pose_.base) > 9 || std::abs(std::remainder(held.yaw - pose_.yaw, 2 * kPi)) > 0.35F)
        {
            swing_.Interrupt();
        }
        pose_ = held;
        scene_.Hammer(hammer);
        if (!UpdateStock(dt))
        {
            return;
        }
        if (auto blow = swing_.Sample(hammer, pose_, scene_.stock.Mesh(), dt))
        {
            Strike(*blow);
        }
    }

    void ForgeDesktop(float dt)
    {
        if (animation_ < 0)
        {
            const float x = float(moving_[3]) - float(moving_[2]) + stickX_;
            const float y = float(moving_[0]) - float(moving_[1]) + stickY_;
            pose_.base.x = std::clamp(pose_.base.x + x * dt * 32, -56.0F, 56.0F);
            pose_.base.y = std::clamp(pose_.base.y + y * dt * 26, -19.0F, 19.0F);
            pose_.base.z = std::abs(pose_.base.x) > 17 && std::abs(pose_.base.x) < 32 ? 7.0F : 0;
        }
        if (!UpdateStock(dt))
        {
            return;
        }
        aim_.reset();
        if (const auto ray = DesktopRay())
        {
            Vec3 local{};
            float distance{};
            if (scene_.stock.Raycast(ray->origin, ray->direction, local, distance))
            {
                const auto point = pose_.StationPoint(local);
                if (OnAnvil(point) && point.z > 0.1F)
                {
                    aim_ = point;
                }
            }
        }
        scene_.Aim(secondary_ ? std::nullopt : aim_);
        Vec3 face = aim_.value_or(Vec3{17, 0, 3}) + Vec3{0, 0, 20};
        if (animation_ >= 0)
        {
            const float previous = animation_;
            animation_ += dt;
            if (previous < 0.16F && animation_ >= 0.16F)
            {
                const auto& t = scene_.root->world;
                Vec3 local{};
                float distance{};
                if (scene_.stock.Raycast(t * Point(strike_ + Vec3{0, 0, 20}), -t.rotate.GetVectorZ(), local,
                                         distance) &&
                    distance < 26 && OnAnvil(pose_.StationPoint(local)))
                {
                    Strike({local, 0.55F});
                }
                if (!Active())
                {
                    return;
                }
            }
            face = strike_ + Vec3{0, 0, 20 * std::min(std::abs(animation_ - 0.16F) / 0.16F, 1.0F)};
            if (animation_ > 0.36F)
            {
                animation_ = -1;
            }
        }
        // Offset the desktop handle to the right, keeping the strike point
        // visible down the sight line. The face still terminates at the target.
        scene_.Hammer({face + Vec3{12, -16, 7}, {-0.6F, 0.8F, 0}, {0, 0, 1}});
    }

    Utensil DesktopTool(float dt, RE::NiMatrix3& rotate)
    {
        const auto step = pot_.State().step;
        const bool stroke = step == Step::Slice || step == Step::Crush;
        const bool dip = step == Step::Stir || step == Step::Scoop;
        // Use a fixed rim for pouring. Rising liquid must not shift a stationary aim.
        const float plane = step == Step::Decant ? 16 : stroke ? pot_.Target().z : dip ? pot_.LiquidZ() : 12;
        Vec3 point{0, -40, plane};
        if (const auto ray = DesktopRay())
        {
            const auto t = scene_.root->world.Invert();
            const auto origin = Vector(t * ray->origin), dir = Vector(t.rotate * ray->direction);
            if (dir.z < -0.01F && origin.z > plane)
            {
                point = origin + dir * ((plane - origin.z) / dir.z);
            }
        }
        point.x = std::clamp(point.x, -40.0F, 40.0F);
        point.y = std::clamp(point.y, -30.0F, 30.0F);
        if (stroke)
        {
            point.z = plane + 8;
            if (animation_ >= 0)
            {
                point.z = plane + StrokeOffset(animation_, animation_ + dt);
                animation_ += dt;
                if (animation_ >= 0.3F)
                {
                    animation_ = -1;
                }
            }
        }
        else if (dip)
        {
            point.z = primary_ ? 7.5F : 18;
        }
        else
        {
            point.z = plane + 11;
        }
        const bool pour = primary_ && !stroke && !dip;
        if (pour)
        {
            rotate.SetEulerAnglesXYZ(-1.6F, 0, 0);
        }
        return {point, pour ? 1.0F : 0.0F};
    }

    Utensil HandTool(RE::NiMatrix3& rotate) const
    {
        const auto hand = vr_.Local(scene_.root->world, leftHand_, pitch_);
        rotate = Axes(Vector(Point(hand.forward).Cross(Point(hand.up))), hand.forward, hand.up);
        return WorkingTip(pot_.State().step, hand);
    }

    void Alchemy(float dt, bool cycle)
    {
        const auto old = pot_.State().step;
        RE::NiMatrix3 rotation{};
        auto tool = headset_ ? HandTool(rotation) : DesktopTool(dt, rotation);
        // Change the jug only while upright, before any liquid has entered the pot.
        if (cycle && tool.tilt < 0.4F && pot_.CycleFormula())
        {
            const auto anchor = scene_.root->world;
            Scene::Node parent(scene_.root->parent);
            if (!scene_.Open(Station::Alchemy, parent.get(), anchor, model_, forge_.Result(), pot_, fireX_))
            {
                Stop();
                Notify(labels_.Pick("TIC: check the recipe models.", "Проверьте модели ингредиентов TIC."));
                return;
            }
            SKSE::log::info("TIC selected formula={}", int(pot_.State().formula));
            hudTime_ = 1;
            if (headset_ && haptics_)
            {
                vr_.Pulse(leftHand_, 550);
            }
        }
        const auto cue = pot_.Update(tool, dt);
        const auto step = pot_.State().step;
        if (step != old)
        {
            SKSE::log::info("TIC alchemy {} -> {} quality={:.1f}", int(old), int(step), pot_.Quality());
            hudTime_ = 1;
            animation_ = -1;
            tool = headset_ ? HandTool(rotation) : DesktopTool(0, rotation);
        }
        lastTool_ = tool;
        scene_.Brew(pot_, tool, rotation);
        if (cue != Cue::None)
        {
            constexpr std::uint32_t sounds[]{0, 0xF1B18, 0xC2433, 0xC2431, 0xC2432, 0xFB9A8, 0xF1B18, 0xF1B18, 0x3EDC0};
            scene_.Sound(sounds[static_cast<int>(cue)], pot_.Target());
            if (headset_ && haptics_)
            {
                vr_.Pulse(leftHand_, cue == Cue::Pound ? 1950 : 850);
            }
        }
    }

    Station station_{};
    Scene scene_;
    ForgeModel model_;
    Forging forge_;
    Placement pose_, bathPose_;
    float returnTime_{1};
    Brewing pot_;
    VRInput vr_;
    ToolHands hands_;
    EntryGesture entry_;
    Swing swing_;
    RE::NiPoint3 origin_{}, previousAngle_{};
    std::optional<Vec3> aim_;
    Vec3 strike_{};
    Utensil lastTool_{};
    std::array<bool, 4> moving_{};
    std::uint32_t disabled_{}, cell_{}, gestureCell_{}, previousCamera_{}, forgeKey_{66}, brewKey_{65};
    float yaw_{}, stickX_{}, stickY_{}, hudTime_{}, animation_{-1}, trackingLost_{};
    float pitch_{}, drop_{}, reach_{}, fireX_{-46}, placementDelay_{};
    bool primary_{}, secondary_{}, previousPrimary_{}, previousSecondary_{};
    bool trace_{}, cycleRequested_{};
    int centerFrames_{};
    float traceTime_{};
    bool inspectPending_{};
    Grips lastGrips_{Grips::None};
    FinishInput finish_;
    Labels labels_;
    bool headset_{}, gestures_{}, haptics_{}, leftHand_{};
    Product priced_{};
    std::optional<Payment> payment_;
    Clock::time_point lastTick_{Clock::now()}, checked_{};
};

// SKSE plugins live for the process lifetime; callbacks and queued tasks retain this owner.
Session* session = new Session;
std::atomic<bool> tickQueued{};

void StartTicker()
{
    std::thread(
        []
        {
            for (;;)
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(highRate.load() ? 8 : 36));
                if (!tickQueued.exchange(true))
                {
                    SKSE::GetTaskInterface()->AddTask(
                        []
                        {
                            session->Tick();
                            tickQueued = false;
                        });
                }
            }
        })
        .detach();
}

void OnMessage(SKSE::MessagingInterface::Message* message)
{
    if (!message)
    {
        return;
    }
    switch (message->type)
    {
    case SKSE::MessagingInterface::kInputLoaded:
        session->Install();
        StartTicker();
        break;
    case SKSE::MessagingInterface::kPreLoadGame:
        session->Stop();
        break;
    case SKSE::MessagingInterface::kNewGame:
        session->Reset();
        break;
    default:
        break;
    }
}
} // namespace

extern "C" __declspec(dllexport) constinit SKSE::PluginVersionData SKSEPlugin_Version = []
{
    SKSE::PluginVersionData version;
    version.PluginVersion({0, 3, 1, 0});
    version.PluginName("TIC");
    version.AuthorName("TIC contributors");
    version.versionIndependenceEx = SKSE::PluginVersionData::kVersionIndependentEx_AddressLibraryV5 |
                                    SKSE::PluginVersionData::kVersionIndependentEx_NoStructUse;
    version.CompatibleVersions({SKSE::RUNTIME_SSE_1_7_104, SKSE::RUNTIME_VR_1_4_15});
    return version;
}();

// SKSEVR's MAKE_EXE_VR_VERSION tags the query with subtype 1. The PE
// version and CommonLib's address-library key both use build zero.
static REL::Version FileVersion(REL::Version v)
{
    return v == REL::Version{1, 4, 15, 1} ? SKSE::RUNTIME_VR_1_4_15 : v;
}

extern "C" __declspec(dllexport) bool SKSEPlugin_Query(const SKSE::QueryInterface* skse, SKSE::PluginInfo* info)
{
    if (info)
    {
        info->infoVersion = SKSE::PluginInfo::kVersion;
        info->name = "TIC";
        info->version = 1;
    }
    return info && skse && !skse->IsEditor() &&
           (skse->RuntimeVersion() == SKSE::RUNTIME_SSE_1_7_104 ||
            FileVersion(skse->RuntimeVersion()) == SKSE::RUNTIME_VR_1_4_15);
}

extern "C" __declspec(dllexport) bool SKSEPlugin_Load(const SKSE::LoadInterface* skse)
{
    SKSE::PluginInfo info{};
    if (!SKSEPlugin_Query(skse, &info))
    {
        return false;
    }
    try
    {
        SKSE::Init(skse, {.log = false});
        if (REL::Module::get().version() != FileVersion(skse->RuntimeVersion()))
        {
            return false;
        }
        const auto path = SKSE::log::log_directory();
        if (path)
        {
            auto logger = std::make_shared<spdlog::logger>(
                "TIC", std::make_shared<spdlog::sinks::basic_file_sink_mt>((*path / "TIC.log").string(), true));
            spdlog::set_default_logger(std::move(logger));
            spdlog::set_level(spdlog::level::info);
            spdlog::flush_on(spdlog::level::info);
        }
        const auto* serial = SKSE::GetSerializationInterface();
        if (!serial || !SKSE::GetTaskInterface() || !SKSE::GetMessagingInterface())
        {
            return false;
        }
        serial->SetUniqueID(kSaveID);
        serial->SetSaveCallback([](auto* data) { session->Save(data); });
        serial->SetLoadCallback([](auto* data) { session->Load(data); });
        serial->SetRevertCallback([](auto*) { session->Reset(); });
        SKSE::log::info("TIC 0.3.1 alpha loaded for {}", skse->RuntimeVersion().string());
        return SKSE::GetMessagingInterface()->RegisterListener(OnMessage);
    }
    catch (const std::exception& error)
    {
        SKSE::log::error("TIC load failed: {}", error.what());
        return false;
    }
}
