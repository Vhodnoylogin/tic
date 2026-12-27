// Local QASmoke observer. No hooks or rendering state changes. Not part of TIC.
#include <RE/Skyrim.h>
#include <SKSE/SKSE.h>
#include <d3d11.h>
#include <wrl/client.h>
#include <chrono>
#include <memory>
#include <cstdint>
#include <cstring>
#include <string_view>
#include <atomic>
#include <filesystem>
#include <format>
#include <thread>
#include <vector>

namespace
{
using Microsoft::WRL::ComPtr;
namespace fs = std::filesystem;
using namespace std::chrono_literals;
constexpr auto output = TIC_FRAME_OUTPUT;
struct Copy
{
    DWORD w{}, h{}, fmt{}, stride{};
    std::vector<std::uint8_t> data;
    ComPtr<ID3D11Texture2D> cpu;
    std::atomic<bool> complete{false};
    const char *state = nullptr;
    unsigned total = 0, maxStep = 0;
    ULONGLONG capture = 0;
};
struct Guard
{
    RE::BSGraphics::Renderer *renderer;
    explicit Guard(RE::BSGraphics::Renderer *r) : renderer(r)
    {
        renderer->Lock();
    }
    ~Guard()
    {
        renderer->Unlock();
    }
};
bool publish(const fs::path &path, const void *bytes, DWORD count)
{
    HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE)
        return false;
    DWORD n = 0;
    bool ok = WriteFile(f, bytes, count, &n, nullptr) && n == count;
    CloseHandle(f);
    return ok;
}
const char *copy(Copy &out)
{
    auto *game = RE::PlayerCharacter::GetSingleton();
    auto *ui = RE::UI::GetSingleton();
    if (!game || !ui || ui->GameIsPaused() || !game->GetParentCell() || game->GetParentCell()->GetFormID() != 0x32AE7 ||
        !game->Get3D() || !GetModuleHandleW(L"TIC.dll") || !GetModuleHandleW(L"devbench.dll"))
        return "not-in-tic-world";
    auto *renderer = RE::BSGraphics::Renderer::GetSingleton();
    if (!renderer)
        return "no-renderer";
    auto &runtime = renderer->GetRuntimeData();
    auto &window = runtime.renderWindows[0];
    DWORD owner = 0;
    if (!window.hWnd || !GetWindowThreadProcessId(reinterpret_cast<HWND>(window.hWnd), &owner) ||
        owner != GetCurrentProcessId())
        return "not-game-window";
    auto *chain = reinterpret_cast<IDXGISwapChain *>(window.swapChain);
    if (!chain || !runtime.context)
        return "no-swap-chain";
    Guard guard(renderer);
    DXGI_SWAP_CHAIN_DESC props{};
    if (FAILED(chain->GetDesc(&props)) || props.OutputWindow != reinterpret_cast<HWND>(window.hWnd))
        return "wrong-window";
    ComPtr<ID3D11Texture2D> color;
    if (FAILED(chain->GetBuffer(0, IID_PPV_ARGS(color.GetAddressOf()))))
        return "unreadable-buffer";
    D3D11_TEXTURE2D_DESC target{};
    color->GetDesc(&target);
    if (out.cpu && (out.w != target.Width || out.h != target.Height || out.fmt != DWORD(target.Format)))
        return "surface-changed";
    out.w = target.Width;
    out.h = target.Height;
    out.fmt = static_cast<DWORD>(target.Format);
    out.stride = 4 * out.w;
    if (!out.w || !out.h || out.w > 4096 || out.h > 4096 || target.SampleDesc.Count != 1 || target.MipLevels != 1 ||
        target.ArraySize != 1 || !(out.fmt == 28 || out.fmt == 29 || out.fmt == 87 || out.fmt == 91))
        return "unexpected-format";
    ComPtr<ID3D11Device> device;
    color->GetDevice(device.GetAddressOf());
    if (!device)
        return "no-d3d-device";
    ComPtr<ID3D11DeviceContext> context;
    device->GetImmediateContext(context.GetAddressOf());
    if (!context || context.Get() != reinterpret_cast<ID3D11DeviceContext *>(runtime.context))
        return "wrong-immediate-context";
    target.Usage = D3D11_USAGE_STAGING;
    target.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    target.BindFlags = target.MiscFlags = 0;
    if (!out.cpu)
    {
        if (out.stride * out.h > out.data.size())
            return "unsupported-size";
        if (FAILED(device->CreateTexture2D(&target, nullptr, out.cpu.GetAddressOf())))
            return "no-staging-texture";
        context->CopyResource(out.cpu.Get(), color.Get());
        out.capture = GetTickCount64();
        return nullptr;
    }
    ComPtr<ID3D11Device> original;
    out.cpu->GetDevice(original.GetAddressOf());
    if (original.Get() != device.Get())
        return "context-changed";
    D3D11_MAPPED_SUBRESOURCE map{};
    HRESULT result = context->Map(out.cpu.Get(), 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &map);
    if (result == DXGI_ERROR_WAS_STILL_DRAWING)
        return nullptr;
    if (FAILED(result))
        return "unreadable-texture";
    if (map.RowPitch >= out.stride)
    {
        for (DWORD y = 0; y < out.h; ++y)
            std::memcpy(out.data.data() + y * out.stride,
                        static_cast<const std::uint8_t *>(map.pData) + y * map.RowPitch, out.stride);
    }
    context->Unmap(out.cpu.Get(), 0);
    return map.RowPitch >= out.stride ? "ok" : "unexpected-stride";
}
void readFrame(fs::path base)
{
    try
    {
        auto out = std::make_shared<Copy>();
        out->data.resize(1920u * 1080u * 4u);
        for (int attempt = 0; attempt < 24; ++attempt)
        {
            std::this_thread::sleep_for(15ms);
            out->complete.store(false);
            SKSE::GetTaskInterface()->AddTask([out] {
                const auto begin = std::chrono::steady_clock::now();
                try
                {
                    out->state = copy(*out);
                }
                catch (...)
                {
                    out->state = "copy-error";
                }
                unsigned us = static_cast<unsigned>(
                    std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - begin)
                        .count());
                out->total += us;
                if (us > out->maxStep)
                    out->maxStep = us;
                out->complete.store(true, std::memory_order_release);
            });
            const auto until = std::chrono::steady_clock::now() + 1300ms;
            while (!out->complete.load(std::memory_order_acquire))
            {
                if (std::chrono::steady_clock::now() > until)
                    return;
                std::this_thread::sleep_for(4ms);
            }
            if (out->state)
                break;
        }
        auto *state = out->state ? out->state : "unavailable";
        if (std::string_view(state) == "ok" &&
            !publish(base.wstring() + L".raw", out->data.data(), out->stride * out->h))
            state = "write-failed";
        auto timing = std::format("{} {}", out->maxStep, out->total);
        publish(base.wstring() + L".timing", timing.data(), static_cast<DWORD>(timing.size()));
        auto meta = std::format("{} {} {} {} {} {} {}", state, GetCurrentProcessId(), out->w, out->h, out->stride,
                                out->fmt, out->capture);
        publish(base.wstring() + L".result", meta.data(), static_cast<DWORD>(meta.size()));
    }
    catch (...)
    {
    }
}
void start()
{
    // The verifier creates one process-specific request in the build tree.
    // Never create a file under the game directory or MO2 overwrite.
    FILETIME created{}, exit{}, kernel{}, user{};
    if (!GetProcessTimes(GetCurrentProcess(), &created, &exit, &kernel, &user))
        return;
    const auto birth = (std::uint64_t(created.dwHighDateTime) << 32) | created.dwLowDateTime;
    const auto stem = std::format(L"{}-{}", GetCurrentProcessId(), birth);
    for (unsigned i = 0, n = 0; i < 1800 && n < 18; ++i)
    {
        std::this_thread::sleep_for(100ms);
        const auto name = fs::path(output) / stem / std::format(L"shot-{:02}", n);
        std::error_code ec;
        if (!fs::is_regular_file(name.wstring() + L".request", ec))
            continue;
        if (fs::weakly_canonical(name.parent_path(), ec) != name.parent_path() || ec)
            return;
        ++n;
        readFrame(name);
    }
}
void onMessage(SKSE::MessagingInterface::Message *msg)
{
    if (msg && msg->type == SKSE::MessagingInterface::kDataLoaded)
        std::thread(start).detach();
}
} // namespace
extern "C" __declspec(dllexport) constinit SKSE::PluginVersionData SKSEPlugin_Version = [] {
    SKSE::PluginVersionData v;
    v.PluginName("TICFrameProbe");
    v.AuthorName("TIC QA");
    v.PluginVersion({0, 3, 0, 0});
    v.versionIndependenceEx = SKSE::PluginVersionData::kVersionIndependentEx_AddressLibraryV5 |
                              SKSE::PluginVersionData::kVersionIndependentEx_NoStructUse;
    v.CompatibleVersions({SKSE::RUNTIME_SSE_1_7_104});
    return v;
}();
extern "C" __declspec(dllexport) bool SKSEPlugin_Load(const SKSE::LoadInterface *skse)
{
    if (!skse || skse->IsEditor() || skse->RuntimeVersion() != SKSE::RUNTIME_SSE_1_7_104)
        return false;
    SKSE::Init(skse, {.log = false});
    return SKSE::GetTaskInterface() && SKSE::GetMessagingInterface() &&
           SKSE::GetMessagingInterface()->RegisterListener(onMessage);
}
