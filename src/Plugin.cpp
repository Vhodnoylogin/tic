#include "tic/ForgeModel.h"
#include "tic/RuntimeMesh.h"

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

    void UpdateNode(RE::NiAVObject* node)
    {
        if (node) {
            RE::NiUpdateData data{};
            data.flags = RE::NiUpdateData::Flag::kDirty;
            node->Update(data);
        }
    }

    void SetHUD(std::string text)
    {
        if (const auto* tasks = SKSE::GetTaskInterface()) {
            tasks->AddUITask([text = std::move(text)] {
                auto* ui = RE::UI::GetSingleton();
                auto menu = ui ? ui->GetMenu<RE::HUDMenu>() : nullptr;
                if (!menu || !menu->uiMovie) {
                    return;
                }
                auto* movie = menu->uiMovie.get();
                RE::GFxValue field;
                if (!movie->GetVariable(&field, kHUDPath) || !field.IsObject()) {
                    if (text.empty()) {
                        return;
                    }
                    RE::GFxValue root;
                    if (!movie->GetVariable(&root, "_root")) {
                        return;
                    }
                    RE::GFxValue args[]{ "TICAlphaInfo", 16000, 28, 90, 590, 210 };
                    root.Invoke("createTextField", nullptr, args, 6);
                    movie->GetVariable(&field, kHUDPath);
                    if (!field.IsObject()) {
                        return;
                    }
                    field.SetMember("multiline", RE::GFxValue(true));
                    field.SetMember("wordWrap", RE::GFxValue(true));
                    field.SetMember("selectable", RE::GFxValue(false));
                    field.SetMember("background", RE::GFxValue(true));
                    field.SetMember("backgroundColor", RE::GFxValue(0x17191C));
                    field.SetMember("_alpha", RE::GFxValue(90));
                }
                field.SetMember("_visible", RE::GFxValue(!text.empty()));
                if (!text.empty()) {
                    const std::string html = "<font face='$EverywhereFont' size='18' color='#F3E7CE'>" + text + "</font>";
                    field.SetMember("htmlText", RE::GFxValue(html.c_str()));
                }
            });
        }
    }

    class Session final : public RE::BSTEventSink<RE::InputEvent*>
    {
    public:
        void Install()
        {
            startKey_ = static_cast<std::uint32_t>(GetPrivateProfileIntA("Controls", "StartKey", 66, kConfigPath));
            if (startKey_ > 255) {
                startKey_ = 66;
            }
            if (auto* manager = RE::BSInputDeviceManager::GetSingleton()) {
                manager->AddEventSink(this);
            }
            SKSE::log::info("TIC alpha input installed; start scan code {}", startKey_);
        }

        bool Start()
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* ui = RE::UI::GetSingleton();
            if (active_ || !player || !player->Get3D() || !player->GetParentCell() ||
                !ui || ui->GameIsPaused() || player->IsDead() || player->IsInCombat()) {
                return false;
            }
            auto* parent = RE::Main::WorldRootNode();
            if (!parent) {
                return false;
            }
            previousAngle_ = player->GetAngle();
            origin_ = player->GetPosition();
            yaw_ = previousAngle_.z;
            cell_ = player->GetParentCell()->GetFormID();
            if (auto* camera = RE::PlayerCamera::GetSingleton()) {
                previousCamera_ = camera->currentState ? camera->currentState->id : 0;
                camera->ForceFirstPerson();
            }
            root_.reset(RE::NiNode::Create(6));
            if (!root_) {
                RestoreCamera();
                return false;
            }
            root_->name = "TICAlphaWorkstation";
            root_->local.rotate.SetEulerAnglesXYZ(0, 0, -yaw_);
            root_->local.translate = origin_ + RE::NiPoint3(std::sin(yaw_) * 80, std::cos(yaw_) * 80, 70);
            root_->local.scale = 1;
            parent->AttachChild(root_.get(), true);
            std::string error;
            anvil_ = tic::LoadIndependentModel("TIC\\anvil.nif", &error);
            forge_ = tic::LoadIndependentModel("TIC\\forge.nif", &error);
            hammer_ = tic::LoadIndependentModel("TIC\\hammer.nif", &error);
            marker_ = tic::LoadIndependentModel("TIC\\marker.nif", &error);
            tongs_ = tic::LoadIndependentModel("TIC\\tongs.nif", &error);
            if (!anvil_ || !forge_ || !hammer_ || !marker_ || !tongs_ || !billet_.Attach(root_.get(), model_.BuildMesh())) {
                SKSE::log::error("TIC station load failed: {} / {}", error, billet_.LastError());
                ClearScene();
                RestoreCamera();
                RE::SendHUDMessage::ShowHUDMessage("TIC: cannot load workstation assets. See TIC.log.");
                return false;
            }
            root_->AttachChild(anvil_.get(), true);
            root_->AttachChild(forge_.get(), true);
            root_->AttachChild(hammer_.get(), true);
            root_->AttachChild(marker_.get(), true);
            billet_.GetNode()->AttachChild(tongs_.get(), true);
            tongs_->local.translate = { 0, -17, 1.5F };
            forge_->local.translate = { -46, 0, 0 };
            billetPosition_ = { 0, 0, 1 };
            billetAngle_ = 0;
            inspecting_ = false;
            moving_.fill(false);
            stickX_ = stickY_ = 0;
            swing_ = -1;
            auto* map = RE::ControlMap::GetSingleton();
            if (!map) {
                ClearScene();
                RestoreCamera();
                return false;
            }
            using Flag = RE::UserEvents::USER_EVENT_FLAG;
            constexpr auto flags = static_cast<std::uint32_t>(Flag::kMovement) |
                static_cast<std::uint32_t>(Flag::kFighting) | static_cast<std::uint32_t>(Flag::kActivate) |
                static_cast<std::uint32_t>(Flag::kJumping) | static_cast<std::uint32_t>(Flag::kSneaking) |
                static_cast<std::uint32_t>(Flag::kPOVSwitch);
            disabled_ = flags &
                static_cast<std::uint32_t>(map->GetRuntimeData().enabledControls.underlying());
            map->ToggleControls(static_cast<RE::UserEvents::USER_EVENT_FLAG>(disabled_), false, false);
            active_ = true;
            player->SetAngle({ 0.6F, previousAngle_.y, yaw_ });
            lastTick_ = Clock::now();
            hudTime_ = 1;
            UpdateTransforms();
            SKSE::log::info("TIC station entered in cell {:08X}", cell_);
            RE::SendHUDMessage::ShowHUDMessage("TIC alpha: move billet with movement keys. F8 / Ready Weapon exits.");
            return true;
        }

        void Stop(bool restore = true)
        {
            if (!active_ && !root_) {
                return;
            }
            active_ = false;
            if (auto* map = RE::ControlMap::GetSingleton(); map && disabled_) {
                map->ToggleControls(static_cast<RE::UserEvents::USER_EVENT_FLAG>(disabled_), true, false);
            }
            disabled_ = 0;
            ClearScene();
            if (restore) {
                RestoreCamera();
            }
            moving_.fill(false);
            inspecting_ = false;
            SetHUD("");
            SKSE::log::info("TIC station exited; {} strikes retained", model_.GetState().strikeCount);
        }

        void Reset()
        {
            Stop();
            model_.Reset();
        }

        void Tick()
        {
            const auto now = Clock::now();
            const float dt = std::clamp(std::chrono::duration<float>(now - lastTick_).count(), 0.0F, 0.05F);
            lastTick_ = now;
            if (!active_) {
                return;
            }
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* ui = RE::UI::GetSingleton();
            if (!player || !player->Get3D() || !player->GetParentCell() ||
                player->GetParentCell()->GetFormID() != cell_ || player->IsDead() || player->IsInCombat() ||
                (player->GetPosition() - origin_).Length() > 100) {
                Stop();
                return;
            }
            if (!ui || ui->GameIsPaused()) {
                moving_.fill(false);
                inspecting_ = false;
                stickX_ = stickY_ = 0;
                return;
            }
            const bool menu = ui->IsMenuOpen(RE::Console::MENU_NAME) || ui->IsMenuOpen(RE::InventoryMenu::MENU_NAME) ||
                ui->IsMenuOpen(RE::TweenMenu::MENU_NAME) || ui->IsMenuOpen(RE::JournalMenu::MENU_NAME);
            if (menu) {
                moving_.fill(false);
                inspecting_ = false;
                stickX_ = stickY_ = 0;
                return;
            }
            auto angle = player->GetAngle();
            float relative = std::remainder(angle.z - yaw_, 2 * kPi);
            const float maxYaw = inspecting_ ? 1.25F : 0.6F;
            const float minPitch = inspecting_ ? -0.3F : 0.12F;
            const float maxPitch = inspecting_ ? 1.2F : 0.95F;
            const float yaw = yaw_ + std::clamp(relative, -maxYaw, maxYaw);
            const float pitch = std::clamp(angle.x, minPitch, maxPitch);
            if (std::abs(yaw - angle.z) > 0.0001F || std::abs(pitch - angle.x) > 0.0001F) {
                player->SetAngle({ pitch, angle.y, yaw });
            }
            if (swing_ < 0) {
                const float x = static_cast<float>(moving_[3]) - static_cast<float>(moving_[2]) + stickX_;
                const float y = static_cast<float>(moving_[0]) - static_cast<float>(moving_[1]) + stickY_;
                billetPosition_.x = std::clamp(billetPosition_.x + x * dt * 24, -55.0F, 16.0F);
                billetPosition_.y = std::clamp(billetPosition_.y + y * dt * 24, -16.0F, 16.0F);
            }
            heating_ = std::abs(billetPosition_.x + 46) < 13 && std::abs(billetPosition_.y) < 14;
            supported_ = std::abs(billetPosition_.x) < 12 && std::abs(billetPosition_.y) < 13;
            std::array<float, tic::kSectionCount> exposure{};
            const auto& state = model_.GetState();
            for (std::size_t i = 0; i < exposure.size(); ++i) {
                const float y = -tic::kBilletLength * 0.5F + tic::kBilletLength * static_cast<float>(i) / static_cast<float>(exposure.size() - 1);
                const auto point = billet_.GetNode()->local * RE::NiPoint3(state.centerX[i], y, 0);
                const float radius = std::hypot(point.x + 46, point.y);
                exposure[i] = std::clamp((22 - radius) / 5, 0.0F, 1.0F);
            }
            model_.Update(dt, exposure);
            UpdateTransforms();
            UpdateAim();
            if (swing_ >= 0) {
                const float before = swing_;
                swing_ += dt;
                if (before < 0.16F && swing_ >= 0.16F) {
                    Impact();
                }
                const float height = swing_ < 0.16F ? 22 * (1 - swing_ / 0.16F) : 22 * std::min((swing_ - 0.16F) / 0.18F, 1.0F);
                hammer_->local.translate = strikePoint_ + RE::NiPoint3(0, 0, height + 4);
                if (swing_ > 0.36F) {
                    swing_ = -1;
                }
            } else {
                hammer_->local.translate = aimValid_ ? aimRoot_ + RE::NiPoint3(0, 0, 25) : RE::NiPoint3(18, 0, 25);
            }
            hammer_->local.rotate.SetEulerAnglesXYZ(-kPi * 0.5F, 0, 0);
            UpdateNode(root_.get());
            billet_.SetHeat(model_.Evaluate().averageTemperature);
            hudTime_ += dt;
            if (hudTime_ > 0.2F) {
                RefreshHUD();
                hudTime_ = 0;
            }
        }

        RE::BSEventNotifyControl ProcessEvent(RE::InputEvent* const* events, RE::BSTEventSource<RE::InputEvent*>*) override
        {
            if (!events) {
                return RE::BSEventNotifyControl::kContinue;
            }
            auto* ui = RE::UI::GetSingleton();
            if (!ui || ui->GameIsPaused() || ui->IsMenuOpen(RE::Console::MENU_NAME) ||
                ui->IsMenuOpen(RE::InventoryMenu::MENU_NAME) || ui->IsMenuOpen(RE::TweenMenu::MENU_NAME) ||
                ui->IsMenuOpen(RE::JournalMenu::MENU_NAME)) {
                return RE::BSEventNotifyControl::kContinue;
            }
            auto* names = RE::UserEvents::GetSingleton();
            auto* map = RE::ControlMap::GetSingleton();
            if (!names || !map) {
                return RE::BSEventNotifyControl::kContinue;
            }
            for (auto* event = *events; event; event = event->next) {
                if (auto* button = event->AsButtonEvent()) {
                    if (button->GetDevice() == RE::INPUT_DEVICE::kKeyboard && button->GetIDCode() == startKey_ && button->IsDown()) {
                        if (active_) Stop(); else Start();
                        continue;
                    }
                    if (!active_) {
                        continue;
                    }
                    const auto action = [&](const RE::BSFixedString& name) {
                        return button->QUserEvent() == name ||
                            button->GetIDCode() == map->GetMappedKey(name.c_str(), button->GetDevice());
                    };
                    if (action(names->readyWeapon) && button->IsDown()) {
                        Stop();
                        break;
                    }
                    if (action(names->leftAttack)) {
                        inspecting_ = button->IsPressed();
                    } else if (action(names->rightAttack) && button->IsDown() && !inspecting_ && swing_ < 0) {
                        if (aimValid_ && supported_) {
                            strikePoint_ = aimRoot_;
                            swing_ = 0;
                        } else {
                            RE::SendHUDMessage::ShowHUDMessage("TIC: aim at the billet while it rests on the anvil.");
                        }
                    } else if (action(names->jump) && button->IsDown() && swing_ < 0) {
                        billetAngle_ = std::remainder(billetAngle_ + kPi * 0.5F, 2 * kPi);
                        UpdateTransforms();
                    }
                    const RE::BSFixedString* directions[]{ &names->forward, &names->back, &names->strafeLeft, &names->strafeRight };
                    for (std::size_t i = 0; i < 4; ++i) {
                        if (action(*directions[i])) {
                            moving_[i] = button->IsPressed();
                        }
                    }
                    if (action(names->activate) && button->IsDown()) {
                        const auto result = model_.Evaluate();
                        RE::SendHUDMessage::ShowHUDMessage(std::format("TIC: quality {:.0f}, integrity {:.0f}, {} strikes", result.quality, result.integrity, model_.GetState().strikeCount).c_str());
                    }
                } else if (auto* stick = event->AsThumbstickEvent(); active_ && stick && stick->IsLeft()) {
                    stickX_ = std::abs(stick->xValue) > 0.15F ? stick->xValue : 0;
                    stickY_ = std::abs(stick->yValue) > 0.15F ? stick->yValue : 0;
                }
            }
            return RE::BSEventNotifyControl::kContinue;
        }

        void Save(SKSE::SerializationInterface* serial)
        {
            const auto& state = model_.GetState();
            static_assert(std::is_trivially_copyable_v<tic::ForgeState>);
            if (!serial->WriteRecord(kSaveID, 1, &state, sizeof(state))) {
                SKSE::log::error("Cannot save TIC workpiece");
            }
        }

        void Load(SKSE::SerializationInterface* serial)
        {
            Stop(false);
            model_.Reset();
            std::uint32_t type{}, version{}, size{};
            while (serial->GetNextRecordInfo(type, version, size)) {
                if (type == kSaveID && version == 1 && size == sizeof(tic::ForgeState)) {
                    tic::ForgeState state{};
                    if (serial->ReadRecordData(&state, sizeof(state)) == sizeof(state) && model_.SetState(state)) {
                        SKSE::log::info("Restored TIC workpiece: {} strikes", state.strikeCount);
                    } else {
                        SKSE::log::warn("Rejected invalid TIC workpiece record");
                    }
                }
            }
        }

    private:
        void ClearScene()
        {
            billet_.Detach();
            if (root_ && root_->parent) {
                root_->parent->DetachChild(root_.get());
            }
            tongs_.reset(); marker_.reset(); hammer_.reset(); forge_.reset(); anvil_.reset(); root_.reset();
        }

        void RestoreCamera()
        {
            if (auto* player = RE::PlayerCharacter::GetSingleton(); player && player->Get3D()) {
                player->SetAngle(previousAngle_);
            }
            if (previousCamera_ == static_cast<std::uint32_t>(RE::CameraState::kThirdPerson)) {
                if (auto* camera = RE::PlayerCamera::GetSingleton()) {
                    camera->ForceThirdPerson();
                }
            }
        }

        void UpdateTransforms()
        {
            RE::NiTransform transform{};
            transform.rotate.SetEulerAnglesXYZ(0, 0, billetAngle_);
            transform.translate = billetPosition_;
            transform.scale = 1;
            billet_.SetTransform(transform);
            UpdateNode(root_.get());
        }

        void UpdateAim()
        {
            aimValid_ = false;
            if (auto* camera = RE::Main::WorldRootCamera()) {
                RE::NiPoint3 origin{}, direction{};
                float distance{};
                if (camera->WindowPointToRay(640, 360, origin, direction, 1280, 720) &&
                    billet_.Raycast(origin, direction, aimLocal_, distance)) {
                    aimValid_ = true;
                    aimRoot_ = billet_.GetNode()->local * RE::NiPoint3(aimLocal_.x, aimLocal_.y, aimLocal_.z);
                }
            }
            marker_->SetAppCulled(!aimValid_ || inspecting_);
            if (aimValid_) {
                marker_->local.translate = aimRoot_ + RE::NiPoint3(0, 0, 0.35F);
            }
        }

        void Impact()
        {
            const auto worldStart = root_->world * (strikePoint_ + RE::NiPoint3(0, 0, 25));
            const auto direction = root_->world.rotate * RE::NiPoint3(0, 0, -1);
            tic::Vec3 point{};
            float distance{};
            if (supported_ && billet_.Raycast(worldStart, direction, point, distance) && distance < 40) {
                const bool changed = model_.Strike(point, 0.55F);
                if (changed && !billet_.Update(model_.BuildMesh())) {
                    SKSE::log::error("Cannot update billet: {}", billet_.LastError());
                    Stop();
                    return;
                }
                SKSE::log::info("Strike {} at ({:.2f}, {:.2f}, {:.2f}), changed={}", model_.GetState().strikeCount, point.x, point.y, point.z, changed);
            }
        }

        void RefreshHUD()
        {
            const auto result = model_.Evaluate();
            const char* location = heating_ ? "HEATING" : supported_ ? "ANVIL" : "HELD BETWEEN STATIONS";
            SetHUD(std::format(
                "<b>TIC - Trully Immersive Craft | ALPHA 0.1</b><br>"
                "{} | Heat: {:.0f}% | Strikes: {}<br>"
                "Quality: {:.0f} | Integrity: {:.0f} | Thickness: {:.1f}<br>"
                "{}<br>"
                "Movement: move billet | Attack: hammer<br>"
                "Hold block: inspect | Jump: rotate | Ready weapon: exit<br>"
                "Move left over coals to heat, right to the anvil.",
                location, result.averageTemperature * 100, model_.GetState().strikeCount,
                result.quality, result.integrity, result.minThickness,
                inspecting_ ? "INSPECTING" : aimValid_ ? "Contact point selected" : "Aim at the billet"));
        }

        tic::ForgeModel model_;
        tic::RuntimeMesh billet_;
        RE::NiPointer<RE::NiNode> root_, anvil_, forge_, hammer_, marker_, tongs_;
        RE::NiPoint3 origin_{}, previousAngle_{}, billetPosition_{}, strikePoint_{}, aimRoot_{};
        tic::Vec3 aimLocal_{};
        std::array<bool, 4> moving_{};
        std::uint32_t disabled_{}, cell_{}, previousCamera_{}, startKey_{ 66 };
        float yaw_{}, billetAngle_{}, stickX_{}, stickY_{}, hudTime_{}, swing_{ -1 };
        bool active_{}, inspecting_{}, heating_{}, supported_{}, aimValid_{};
        Clock::time_point lastTick_{ Clock::now() };
    };

    // SKSE plugins live for the process lifetime; callbacks and queued tasks retain this owner.
    Session* session = new Session;
    std::atomic<bool> tickQueued{};

    void StartTicker()
    {
        std::thread([] {
            for (;;) {
                std::this_thread::sleep_for(std::chrono::milliseconds(16));
                if (!tickQueued.exchange(true)) {
                    SKSE::GetTaskInterface()->AddTask([] {
                        session->Tick();
                        tickQueued = false;
                    });
                }
            }
        }).detach();
    }

    void OnMessage(SKSE::MessagingInterface::Message* message)
    {
        if (!message) return;
        switch (message->type) {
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
        default: break;
        }
    }
}

extern "C" __declspec(dllexport) constinit SKSE::PluginVersionData SKSEPlugin_Version = [] {
    SKSE::PluginVersionData version;
    version.PluginVersion({ 0, 1, 0, 0 });
    version.PluginName("TIC");
    version.AuthorName("TIC contributors");
    version.versionIndependenceEx = SKSE::PluginVersionData::kVersionIndependentEx_AddressLibraryV5 |
        SKSE::PluginVersionData::kVersionIndependentEx_NoStructUse;
    version.CompatibleVersions({ SKSE::RUNTIME_SSE_1_7_104 });
    return version;
}();

extern "C" __declspec(dllexport) bool SKSEPlugin_Query(const SKSE::QueryInterface* skse, SKSE::PluginInfo* info)
{
    if (info) { info->infoVersion = SKSE::PluginInfo::kVersion; info->name = "TIC"; info->version = 1; }
    return skse && !skse->IsEditor() && skse->RuntimeVersion() == SKSE::RUNTIME_SSE_1_7_104;
}

extern "C" __declspec(dllexport) bool SKSEPlugin_Load(const SKSE::LoadInterface* skse)
{
    if (!skse || skse->RuntimeVersion() != SKSE::RUNTIME_SSE_1_7_104) return false;
    try {
        SKSE::Init(skse);
        const auto path = SKSE::log::log_directory();
        if (path) {
            auto logger = std::make_shared<spdlog::logger>("TIC",
                std::make_shared<spdlog::sinks::basic_file_sink_mt>((*path / "TIC.log").string(), true));
            spdlog::set_default_logger(std::move(logger));
            spdlog::set_level(spdlog::level::info);
            spdlog::flush_on(spdlog::level::info);
        }
        const auto* serial = SKSE::GetSerializationInterface();
        if (!serial || !SKSE::GetTaskInterface() || !SKSE::GetMessagingInterface()) return false;
        serial->SetUniqueID(kSaveID);
        serial->SetSaveCallback([](auto* data) { session->Save(data); });
        serial->SetLoadCallback([](auto* data) { session->Load(data); });
        serial->SetRevertCallback([](auto*) { session->Reset(); });
        SKSE::log::info("TIC 0.1 alpha loaded for {}", skse->RuntimeVersion().string());
        return SKSE::GetMessagingInterface()->RegisterListener(OnMessage);
    } catch (const std::exception& error) {
        SKSE::log::error("TIC load failed: {}", error.what());
        return false;
    }
}
