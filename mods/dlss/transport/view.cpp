#include "../../graphics_settings.h"
#include <charconv>
#include <iomanip>
#include "view.h"
#include "../graphics_features.h"
#include <objbase.h>
#include <iomanip>
#include <vector>
#include <sstream>
#include <fstream>
#include <set>
#include <cmath>
#include <map>

namespace {
struct Handle {
    HANDLE value{};
    ~Handle() {
        if (value)
            CloseHandle(value);
    }
    HANDLE take() {
        HANDLE result = value;
        value = nullptr;
        return result;
    }
};
// The Clone Wars level definition stores a 32-byte inline scene name at +4.
void activeSceneName(char (&out)[33]) {
    __try {
        const auto level = *reinterpret_cast<const int *>(0xfb8438);
        const auto count = *reinterpret_cast<const unsigned *>(0xfb8410);
        const auto catalog = *reinterpret_cast<const uintptr_t *>(0xfb8404);
        if (!catalog || level < 0 || static_cast<unsigned>(level) >= count || count > 4096) return;
        const auto def = catalog + level * 0x1b0;
        if (*reinterpret_cast<const short *>(def + 0x94) != level) return;
        const char *name = reinterpret_cast<const char *>(def + 4);
        size_t len = strnlen(name,32);
        if (!len || len==32) return;
        for (size_t i=0;i<len;++i)
            if (!isalnum(static_cast<unsigned char>(name[i])) && name[i]!='_') return;
        memcpy(out,name,len);
    } __except(EXCEPTION_EXECUTE_HANDLER) { return; }
}
#include "actor_pose.h"
struct ObjectPose { char name[64]; float matrix[16]; };
unsigned sceneObjects(uintptr_t &objects) {
    __try {
        const auto world=*reinterpret_cast<const uintptr_t *>(0xfb4a20);
        const auto scene=*reinterpret_cast<const uintptr_t *>(world+0x244);
        const auto table=*reinterpret_cast<const uintptr_t *>(scene+0x6f8);
        const auto count=*reinterpret_cast<const unsigned *>(table+0x68);
        objects=*reinterpret_cast<const uintptr_t *>(table+0x6c);
        return objects && count<=65536 ? count : 0;
    } __except(EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
bool readPose(uintptr_t object,ObjectPose &pose) {
    __try {
        const char *name=*reinterpret_cast<const char *const *>(object+0xb4);
        if (!name || strnlen(name,64)>=64) return false;
        strcpy_s(pose.name,name);
        memcpy(pose.matrix,reinterpret_cast<const void *>(object),64);
        for (float v:pose.matrix) if (!std::isfinite(v)) return false;
        return true;
    } __except(EXCEPTION_EXECUTE_HANDLER) { return false; }
}
std::wstring channel() {
    GUID id{};
    if (FAILED(CoCreateGuid(&id)))
        return {};
    wchar_t text[40]{};
    StringFromGUID2(id, text, 40);
    return std::wstring(L"Local\\lego-scene-") + text;
}
} // namespace
DlaaView::~DlaaView() { clear(); }
bool DlaaView::directionalShadowsForCurrentScene() const {
    if (!directionalShadows) return false;
    char name[33]{};
    activeSceneName(name);
    return poseScene == name;
}
void DlaaView::clear() {
    directionalShadows = false;
    if (input)
        CloseHandle(input);
    input = nullptr;
    if (child) {
        if (WaitForSingleObject(child, 1000) == WAIT_TIMEOUT) {
            TerminateProcess(child, 1);
            WaitForSingleObject(child, 1000);
        }
        CloseHandle(child);
    }
    child = nullptr;
    if (output)
        CloseHandle(output);
    output = nullptr;
    lego_close_surface(colorToken);
    colorToken = nullptr;
    lego_close_surface(depthToken);
    depthToken = nullptr;
    depthFenceName.clear();
    depthFenceAvailable = true;
    lego_close_surface(materialToken);
    materialToken = nullptr;
    materialName.clear();
    materialPitch = 0;
    for (auto &mask : projectorOutput) {
        lego_close_surface(mask.token);
        mask = {};
    }
    lego_close_surface(realToken);
    realToken = nullptr;
    lego_close_surface(generatedToken);
    generatedToken = nullptr;
}
bool DlaaView::start(const std::filesystem::path &exe, const std::wstring &color, const std::wstring &depth,
                     LUID luid, const D3D12_SUBRESOURCE_FOOTPRINT &layout, UINT zPitch) {
    SECURITY_ATTRIBUTES security{sizeof(security), nullptr, TRUE};
    Handle reader, writer, replies, replyWriter, errors;
    if (!CreatePipe(&reader.value, &writer.value, &security, 0) ||
        !CreatePipe(&replies.value, &replyWriter.value, &security, 0) ||
        !SetHandleInformation(writer.value, HANDLE_FLAG_INHERIT, 0) ||
        !SetHandleInformation(replies.value, HANDLE_FLAG_INHERIT, 0))
        return false;
    errors.value = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &security,
                               OPEN_EXISTING, 0, nullptr);
    if (errors.value == INVALID_HANDLE_VALUE) {
        errors.value = nullptr;
        return false;
    }
    SIZE_T size = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
    std::vector<unsigned char> storage(size);
    auto attrs = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.data());
    if (!InitializeProcThreadAttributeList(attrs, 1, 0, &size))
        return false;
    HANDLE inherit[]{reader.value, replyWriter.value, errors.value};
    STARTUPINFOEXW si{};
    si.StartupInfo.cb = sizeof(si);
    si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    si.StartupInfo.hStdInput = reader.value;
    si.StartupInfo.hStdOutput = replyWriter.value;
    si.StartupInfo.hStdError = errors.value;
    si.lpAttributeList = attrs;
    PROCESS_INFORMATION process{};
    std::wostringstream cmd;
    cmd << L'"' << exe.wstring() << L"\" " << luid.LowPart << L' ' << luid.HighPart << L' ' << layout.Width
        << L' ' << layout.Height << L' ' << layout.RowPitch << L' ' << zPitch << L' ' << color << L' '
        << depth << L" -";
    traceActors=false;
    wchar_t gameExe[MAX_PATH]{};
    if (GetModuleFileNameW(nullptr,gameExe,MAX_PATH)) {

        const bool dlaa = lego::graphicsSettings::get(L"Mode", 0)==lego::graphicsSettings::dlaa;
        if (lego::rayTracingAvailable &&
            (lego::graphicsSettings::get(L"RayTracedContactShadows", 0) ||
             lego::graphicsSettings::get(L"RayTracedBounce", 0) ||
             lego::graphicsSettings::get(L"RayTracedReflections", 0) ||
             lego::graphicsSettings::get(L"RayTracedSpotlights", 0)))
        {
            traceActors=GetFileAttributesW((exe.parent_path()/L"actors.pack").c_str())!=INVALID_FILE_ATTRIBUTES;
            skinKeys.clear();
            std::error_code error;
            std::filesystem::directory_iterator files(exe.parent_path()/L"skin",error), end;
            for (; !error && files != end; files.increment(error)) {
                const auto &path = files->path();
                if (path.extension() != L".bind") continue;
                const auto label = path.stem().string();
                uint64_t key{};
                const auto result = std::from_chars(label.data(),label.data()+label.size(),key,16);
                if (result.ec == std::errc{} && result.ptr == label.data()+label.size())
                    skinKeys.insert(key);
            }
            cmd << (dlaa ? L" --contact-shadows" : L" --shadows-only");
        } else if (!dlaa && static_cast<int>(lego::graphicsSettings::get(L"ColorGrade", 0)) > 0) {
            cmd << L" --color-only";
        }
    }
    auto command = cmd.str();
    bool ok = UpdateProcThreadAttribute(attrs, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherit, sizeof(inherit),
                                        nullptr, nullptr) &&
              CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, TRUE,
                             EXTENDED_STARTUPINFO_PRESENT | CREATE_NO_WINDOW, nullptr,
                             exe.parent_path().c_str(), &si.StartupInfo, &process);
    DeleteProcThreadAttributeList(attrs);
    if (!ok)
        return false;
    CloseHandle(process.hThread);
    child = process.hProcess;
    input = writer.take();
    output = replies.take();
    return true;
}
std::string DlaaView::exchange(const std::string &command, DWORD timeout) {
    DWORD written = 0;
    if (!WriteFile(input, command.data(), static_cast<DWORD>(command.size()), &written, nullptr) ||
        written != command.size())
        return {};
    const auto started = GetTickCount64();
    std::string reply;
    while (GetTickCount64() - started < timeout) {
        DWORD available = 0;
        if (!PeekNamedPipe(output, nullptr, 0, nullptr, &available, nullptr))
            return {};
        if (!available) {
            if (WaitForSingleObject(child, 1) != WAIT_TIMEOUT)
                return {};
            continue;
        }
        char bytes[8];
        DWORD count = 0;
        if (!ReadFile(output, bytes, std::min<DWORD>(available, sizeof(bytes)), &count, nullptr) || !count)
            return {};
        reply.append(bytes, count);
        if (!reply.empty() && reply.back() == '\n') {
            reply.pop_back();
            if (!reply.empty() && reply.back() == '\r')
                reply.pop_back();
            return reply;
        }
        if (reply.size() > 32)
            return {};
    }
    return {};
}
void DlaaView::appendPoses(std::ostringstream &line) const {
    if (!poseNames.empty()) {
        uintptr_t objects=0;
        unsigned count=sceneObjects(objects);
        std::map<std::string,ObjectPose> unique;
        std::set<std::string> duplicates;
        for (unsigned i=0;i<count;++i) {
            ObjectPose pose{};
            if (!readPose(objects+0xe0*i,pose) || !poseNames.count(pose.name)) continue;
            if (!unique.emplace(pose.name,pose).second) duplicates.insert(pose.name);
        }
        for (const auto &entry:unique) {
            if (duplicates.count(entry.first)) continue;
            line << ' ' << entry.first;
            for (float v:entry.second.matrix) line << ' ' << v;
        }
    }
    if (traceActors && !poseScene.empty()) {
        uintptr_t pool=0;
        unsigned count=actorPool(pool);
        std::array<RigidPose,512> parts;
        unsigned serial=0, skinMatrices=0;
        for(unsigned slot=0;slot<count && serial<8192;++slot) {
            SkinFrame skin{};
            auto *captureSkin = !skinKeys.empty() && skinMatrices < 8192 ? &skin : nullptr;
            unsigned n=actorParts(pool+slot*0x1440,parts.data(),static_cast<unsigned>(parts.size()),captureSkin);
            for(unsigned j=0;j<n;++j) {
                line << " @" << std::hex << parts[j].key << '.' << serial++ << std::dec;
                for(float value:parts[j].matrix) line << ' ' << value;
            }
            if (!skin.jointCount) continue;
            bool matched = false;
            for (unsigned j = 0; j < skin.partCount; ++j) {
                const auto &part = skin.parts[j];
                if (!skinKeys.count(part.key)) continue;
                line << " @" << std::hex << std::setw(16) << std::setfill('0') << part.key << std::dec << ".s" << slot;
                for (float value : part.matrix) line << ' ' << value;
                matched = true;
            }
            if (matched) {
                for (unsigned j = 0; j < skin.jointCount; ++j) {
                    line << " $s" << slot << '.' << j;
                    for (float value : skin.joints[j]) line << ' ' << value;
                }
                skinMatrices += skin.jointCount;
            }
        }
    }
}

IDirect3DTexture9 *DlaaView::projectorShadow(IDirect3DDevice9 *device, IDirect3DSurface9 *depth,
                                            const std::array<float,16> &camera,
                                            const lego::NativeSpotlight &light, unsigned slot) {
    char name[33]{};
    activeSceneName(name);
    if (!child || !name[0] || poseScene != name || slot >= projectorOutput.size()) return nullptr;
    auto &mask = projectorOutput[slot];
    D3DSURFACE_DESC info{};
    if (FAILED(depth->GetDesc(&info))) return nullptr;
    Microsoft::WRL::ComPtr<IDirect3DSurface9> surface;
    if (!mask.texture) {
        Microsoft::WRL::ComPtr<IDirect3DTexture9> texture;
        if (FAILED(device->CreateTexture(info.Width,info.Height,1,D3DUSAGE_RENDERTARGET,
                                         D3DFMT_A8R8G8B8,D3DPOOL_DEFAULT,&texture,nullptr)) ||
            FAILED(texture->GetSurfaceLevel(0,&surface)))
            return nullptr;
        mask.name = channel();
        LUID adapter{};
        D3D12_SUBRESOURCE_FOOTPRINT layout{};
        if (mask.name.empty() || FAILED(lego_share_surface(device,surface.Get(),mask.name.c_str(),
                                                           &mask.token,&adapter,&layout)))
            return nullptr;
        mask.texture = std::move(texture);
        mask.pitch = layout.RowPitch;
        mask.readyFenceName = channel();
        if (mask.readyFenceName.empty() ||
            FAILED(lego_share_restore_fence(mask.token,mask.readyFenceName.c_str())))
            mask.readyFenceName.clear();
    } else if (FAILED(mask.texture->GetSurfaceLevel(0,&surface)) || FAILED(lego_finish_surface(mask.token)))
        return nullptr;
    if (depthFenceName.empty()) depthFenceName = channel();
    UINT64 ticket{};
    if (!depthFenceAvailable || depthFenceName.empty() ||
        FAILED(lego_queue_surface(depthToken,depth,depthFenceName.c_str(),&ticket))) {
        depthFenceAvailable = false;
        ticket = 0;
        if (FAILED(lego_refresh_surface(depthToken,depth))) return nullptr;
    }
    std::ostringstream line;
    line.imbue(std::locale::classic());
    line << "PROJECTOR " << name << ' ' << slot << ' ' << std::filesystem::path(mask.name).string()
         << ' ' << mask.pitch << ' ' << (ticket ? std::filesystem::path(depthFenceName).string() : "-")
         << ' ' << ticket << ' ' << (mask.readyFenceName.empty() ? "-" :
                                      std::filesystem::path(mask.readyFenceName).string())
         << std::setprecision(9);
    for (float v : camera) line << ' ' << v;
    for (float v : light.positionAndFalloff) line << ' ' << v;
    for (float v : light.colorAndFalloff) line << ' ' << v;
    for (float v : light.projection) line << ' ' << v;
    appendPoses(line);
    line << '\n';
    const auto reply = exchange(line.str(),2000);
    if (reply.empty()) {
        clear();
        return nullptr;
    }
    if (reply == "NOFENCE") depthFenceAvailable = false;
    UINT64 readyTicket{};
    if (reply != "OK") {
        if (reply.rfind("OK ",0) != 0) return nullptr;
        const auto parsed = std::from_chars(reply.data()+3,reply.data()+reply.size(),readyTicket);
        if (parsed.ec != std::errc{} || parsed.ptr != reply.data()+reply.size() || !readyTicket)
            return nullptr;
    }
    if (FAILED(lego_queue_restore(mask.token,surface.Get(),readyTicket))) return nullptr;
    return mask.texture.Get();
}

bool DlaaView::render(IDirect3DDevice9 *device, IDirect3DSurface9 *scene, IDirect3DSurface9 *depth,
                      const std::filesystem::path &exe, const std::array<float, 16> &matrix, float x, float y,
                      bool cut, const lego::LocalLights &lights, IDirect3DSurface9 *material) {
    const bool first = !child;
    if (first) {
        auto name = channel();
        if (name.empty())
            return false;
        auto colorName = name + L"-rgb", depthName = name + L"-z";
        LUID adapter{}, zAdapter{};
        D3D12_SUBRESOURCE_FOOTPRINT color{}, z{};
        if (FAILED(lego_share_surface(device, scene, colorName.c_str(), &colorToken, &adapter, &color)) ||
            FAILED(lego_share_surface(device, depth, depthName.c_str(), &depthToken, &zAdapter, &z)) ||
            adapter.LowPart != zAdapter.LowPart || adapter.HighPart != zAdapter.HighPart ||
            color.Format != DXGI_FORMAT_B8G8R8A8_UNORM || z.Format != DXGI_FORMAT_R32_TYPELESS ||
            color.Width != z.Width || color.Height != z.Height ||
            !start(exe, colorName, depthName, adapter, color, z.RowPitch))
            return false;
    } else if (FAILED(lego_refresh_surface(colorToken, scene)) ||
               FAILED(lego_refresh_surface(depthToken, depth)))
        return false;
    std::ostringstream line;
    line.imbue(std::locale::classic());
    line << "SCENE " << std::setprecision(9) << x << ' ' << y << ' ' << (cut || first);
    for (float f : matrix)
        line << ' ' << f;
    char sceneName[33]{};
    activeSceneName(sceneName);
    line << ' ' << sceneName;
    if (lego::rayTracingAvailable && sceneName[0] && material) {
        bool ready = false;
        if (materialToken) {
            ready = SUCCEEDED(lego_refresh_surface(materialToken,material));
            if (!ready) {
                lego_close_surface(materialToken);
                materialToken = nullptr;
            }
        } else {
            materialName = channel();
            D3D12_SUBRESOURCE_FOOTPRINT layout{};
            LUID adapter{};
            if (!materialName.empty() &&
                SUCCEEDED(lego_share_surface(device,material,materialName.c_str(),&materialToken,&adapter,&layout))) {
                ready = layout.Format == DXGI_FORMAT_B8G8R8A8_UNORM;
                materialPitch = layout.RowPitch;
                if (!ready) {
                    lego_close_surface(materialToken);
                    materialToken = nullptr;
                }
            }
        }
        if (ready)
            line << " !material " << std::string(materialName.begin(),materialName.end()) << ' ' << materialPitch;
    }
    if constexpr (lego::rayTracingAvailable) {
        if (poseScene!=sceneName) {
            poseScene=sceneName;
            poseNames.clear();
            std::ifstream ranges(exe.parent_path()/L"terrain"/(poseScene+".ranges"));
            std::string name;
            unsigned start,count;
            while (ranges>>name>>start>>count) poseNames.insert(name);
        }
        appendPoses(line);
        for (unsigned i = 0; sceneName[0] && i < lights.count; ++i) {
            const auto &spot = lights.spots[i];
            line << " !spot";
            for (float v : spot.positionAndFalloff) line << ' ' << v;
            for (float v : spot.colorAndFalloff) line << ' ' << v;
            for (float v : spot.projection) line << ' ' << v;
        }
    }
    line << '\n';
    const auto reply = exchange(line.str(), first ? 12000 : 2000);
    const bool restored = (reply == "OK" || reply == "OK-SUN") &&
                          SUCCEEDED(lego_restore_surface(colorToken, scene));
    directionalShadows = restored && reply == "OK-SUN";
    return restored;
}

DlaaView::Presentation DlaaView::generate(IDirect3DDevice9 *d, IDirect3DSurface9 *back) {
    if (!child)
        return Presentation::unavailable;
    const bool first = realToken == nullptr;
    if (first) {
        const auto key = channel();
        if (key.empty())
            return Presentation::unavailable;
        realName = key + L"-real";
        generatedName = key + L"-interpolated";
        LUID adapter{};
        D3D12_SUBRESOURCE_FOOTPRINT layout{};
        if (FAILED(lego_share_surface(d, back, realName.c_str(), &realToken, &adapter, &layout)) ||
            FAILED(lego_share_surface(d, back, generatedName.c_str(), &generatedToken, &adapter, &layout)) ||
            (layout.Format != DXGI_FORMAT_B8G8R8A8_UNORM &&
             layout.Format != DXGI_FORMAT_B8G8R8X8_UNORM))
            return Presentation::unavailable;
        backPitch = layout.RowPitch;
    } else if (FAILED(lego_refresh_surface(realToken, back)))
        return Presentation::unavailable;
    std::ostringstream line;
    line << "FG " << std::string(realName.begin(), realName.end()) << ' '
         << std::string(generatedName.begin(), generatedName.end()) << ' ' << backPitch << ' ' << first
         << '\n';
    const auto reply = exchange(line.str(), first ? 12000 : 2000);
    if (reply == "SKIP")
        return Presentation::realOnly;
    if (reply != "OK" || FAILED(lego_restore_surface(generatedToken, back)))
        return Presentation::unavailable;
    return Presentation::generated;
}
HRESULT DlaaView::restoreReal(IDirect3DSurface9 *back) {
    return lego_restore_surface(realToken, back);
}
