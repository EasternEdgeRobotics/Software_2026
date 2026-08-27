#include "Image.hpp"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include "imgui.h"
#include "backends/imgui_impl_sdl3.h"
#include "backends/imgui_impl_sdlgpu3.h"
#include "GpuShared.hpp"

#include <nlohmann/json.hpp>

#include "Config.hpp"
#include "Camera.hpp"
#include "Theme.hpp"

#include <iostream>
#include <cstdint>
#include <memory>

#include "images/logo.h"
#include "images/nosignal.h"

#include "streaming/CameraStreamFactory.hpp"

#include <optional>
#include <stdexcept>
#include <algorithm>
#include <filesystem>
#include <chrono>
#include <ctime>
#include <iomanip>
#include <sstream>
#include <cstdlib>
#include <future>
#include <cstdio>
#include <fstream>

using json = nlohmann::json;
namespace fs = std::filesystem;

BlueStarConfig bluestar_config;

bool showConfigWindow = false;
bool showCameraWindow = true;



bool flipCam1VerticallyButtonPressedLatch = false;
bool flipCam2VerticallyButtonPressedLatch = false;
bool flipCam3VerticallyButtonPressedLatch = false;
bool flipCam4VerticallyButtonPressedLatch = false;

bool flipCam1HorizontallyButtonPressedLatch = false;
bool flipCam2HorizontallyButtonPressedLatch = false;
bool flipCam3HorizontallyButtonPressedLatch = false;
bool flipCam4HorizontallyButtonPressedLatch = false;

bool cam1ScreenshotButtonPressedLatch = false;
bool cam2ScreenshotButtonPressedLatch = false;
bool cam3ScreenshotButtonPressedLatch = false;
bool cam4ScreenshotButtonPressedLatch = false;

bool camIncrementSectionPressedLatch = false;
int camScreenshotSection = 0;

bool cam1ScreenshotCropButtonPressedLatch = false;
bool cam2ScreenshotCropButtonPressedLatch = false;
bool cam3ScreenshotCropButtonPressedLatch = false;
bool cam4ScreenshotCropButtonPressedLatch = false;

bool cam1ScreenshotCropEnabled = false;
float cam1ScreenshotCropLeft = 0.0f;
float cam1ScreenshotCropRight = 0.0f;
float cam1ScreenshotCropTop = 0.0f;
float cam1ScreenshotCropBottom = 0.0f;

bool cam2ScreenshotCropEnabled = false;
float cam2ScreenshotCropLeft = 0.0f;
float cam2ScreenshotCropRight = 0.0f;
float cam2ScreenshotCropTop = 0.0f;
float cam2ScreenshotCropBottom = 0.0f;

bool cam3ScreenshotCropEnabled = false;
float cam3ScreenshotCropLeft = 0.0f;
float cam3ScreenshotCropRight = 0.0f;
float cam3ScreenshotCropTop = 0.0f;
float cam3ScreenshotCropBottom = 0.0f;

bool cam4ScreenshotCropEnabled = false;
float cam4ScreenshotCropLeft = 0.0f;
float cam4ScreenshotCropRight = 0.0f;
float cam4ScreenshotCropTop = 0.0f;
float cam4ScreenshotCropBottom = 0.0f;

bool camWebODMUploadPressedLatch = false;
int camSectionTotalPhotos = 0;

#if defined(BLUESTAR_THEME_EDITOR)
bool showThemeEditor = false;
bool themeEditorTogglePressedLatch = false;
#endif

const char* app_id = "EasternEdge.BlueStar.OfficerFrontend";

std::string currentScreenshotSectionName;
fs::path currentScreenshotSectionDir;

void normalizeScreenshotCrop(
    float& left,
    float& right,
    float& top,
    float& bottom)
{
    left = std::clamp(left, 0.0f, 0.95f);
    right = std::clamp(right, 0.0f, 0.95f);
    top = std::clamp(top, 0.0f, 0.95f);
    bottom = std::clamp(bottom, 0.0f, 0.95f);

    const float horizontalCrop = left + right;
    const float verticalCrop = top + bottom;

    if (horizontalCrop > 0.95f) {
        const float scale = 0.95f / horizontalCrop;
        left *= scale;
        right *= scale;
    }

    if (verticalCrop > 0.95f) {
        const float scale = 0.95f / verticalCrop;
        top *= scale;
        bottom *= scale;
    }
}

std::string trimWhitespace(const std::string& value) {
    const size_t first = value.find_first_not_of(" \t\r\n");

    if (first == std::string::npos) {
        return {};
    }

    const size_t last = value.find_last_not_of(" \t\r\n");
    return value.substr(first, last - first + 1);
}

// True when the text boxes hold exactly what the camera has been told to dial.
bool endpointEquals(
    const Camera& camera,
    const char* url,
    const char* videoCaps,
    const char* audioCaps)
{
    return camera.endpointUrl() == trimWhitespace(url) &&
           camera.endpointVideoCaps() == trimWhitespace(videoCaps) &&
           camera.endpointAudioCaps() == trimWhitespace(audioCaps);
}

ImVec4 statusColor(Camera::Status status) {
    switch (status) {
        case Camera::Status::Live:
            return ImVec4(0.40f, 0.85f, 0.45f, 1.0f);

        case Camera::Status::Connecting:
            return ImVec4(0.55f, 0.75f, 1.00f, 1.0f);

        case Camera::Status::Reconnecting:
            return ImVec4(1.00f, 0.60f, 0.35f, 1.0f);

        case Camera::Status::InvalidUrl:
            return ImVec4(1.00f, 0.40f, 0.40f, 1.0f);

        case Camera::Status::Idle:
            break;
    }

    return ImVec4(0.70f, 0.70f, 0.70f, 1.0f);
}

std::string makeLocalTimestampForPath() {
    const auto now = std::chrono::system_clock::now();
    const std::time_t nowTime = std::chrono::system_clock::to_time_t(now);

    std::tm localTime {};
#if defined(_WIN32)
    localtime_s(&localTime, &nowTime);
#else
    localtime_r(&nowTime, &localTime);
#endif

    std::ostringstream stream;
    stream << std::put_time(&localTime, "%Y-%m-%d_%H-%M-%S");
    return stream.str();
}

fs::path defaultCaptureRoot() {
    const char* home = std::getenv("HOME");

    if (!home) {
        return fs::path("bluestar_captures");
    }

    return fs::path(home) / "Pictures" / "bluestar_captures";
}

fs::path defaultConfigPath() {
    const char* configPath = std::getenv("BLUESTAR_CONFIG_PATH");

    if (configPath && configPath[0] != '\0') {
        return fs::path(configPath);
    }

    const char* home = std::getenv("HOME");

    if (!home || home[0] == '\0') {
        return fs::path("bluestar_config.json");
    }

#if defined(__APPLE__)
    return fs::path(home) / "Library" / "Application Support" / "BlueStar" /
           "bluestar_config.json";
#else
    return fs::path(home) / ".config" / "bluestar" / "bluestar_config.json";
#endif
}

template <size_t N>
void copyJsonString(const json& data, const char* key, char (&dest)[N]) {
    if (!data.contains(key) || data[key].is_null()) {
        return;
    }

    if (!data[key].is_string()) {
        std::cerr << "Config key is not a string: " << key << std::endl;
        return;
    }

    std::snprintf(dest, N, "%s", data[key].get<std::string>().c_str());
}

json bluestarConfigToJson(const BlueStarConfig& config) {
    return json{
        {"cam1ip", config.cam1ip},
        {"cam2ip", config.cam2ip},
        {"cam3ip", config.cam3ip},
        {"cam4ip", config.cam4ip},

        {"cam1_video_caps", config.cam1_video_caps},
        {"cam1_audio_caps", config.cam1_audio_caps},

        {"cam2_video_caps", config.cam2_video_caps},
        {"cam2_audio_caps", config.cam2_audio_caps},

        {"cam3_video_caps", config.cam3_video_caps},
        {"cam3_audio_caps", config.cam3_audio_caps},

        {"cam4_video_caps", config.cam4_video_caps},
        {"cam4_audio_caps", config.cam4_audio_caps},

        {"photogrammetry_script", config.photogrammetry_script},
    };
}

bool saveBluestarConfigToFile(
    const fs::path& path,
    const BlueStarConfig& config)
{
    std::error_code ec;

    if (path.has_parent_path()) {
        fs::create_directories(path.parent_path(), ec);

        if (ec) {
            std::cerr << "Failed to create config directory: "
                      << path.parent_path() << std::endl;
            return false;
        }
    }

    std::ofstream output(path);

    if (!output) {
        std::cerr << "Failed to open config file for writing: " << path
                  << std::endl;
        return false;
    }

    output << bluestarConfigToJson(config).dump(4) << std::endl;
    return true;
}

bool loadBluestarConfigFromFile(
    const fs::path& path,
    BlueStarConfig& config)
{
    if (!fs::exists(path)) {
        std::cerr << "Config file does not exist. Creating default config: "
                  << path << std::endl;

        saveBluestarConfigToFile(path, config);
        return false;
    }

    std::ifstream input(path);

    if (!input) {
        std::cerr << "Failed to open config file: " << path << std::endl;
        return false;
    }

    try {
        json data;
        input >> data;

        copyJsonString(data, "cam1ip", config.cam1ip);
        copyJsonString(data, "cam2ip", config.cam2ip);
        copyJsonString(data, "cam3ip", config.cam3ip);
        copyJsonString(data, "cam4ip", config.cam4ip);

        copyJsonString(data, "cam1_video_caps", config.cam1_video_caps);
        copyJsonString(data, "cam1_audio_caps", config.cam1_audio_caps);

        copyJsonString(data, "cam2_video_caps", config.cam2_video_caps);
        copyJsonString(data, "cam2_audio_caps", config.cam2_audio_caps);

        copyJsonString(data, "cam3_video_caps", config.cam3_video_caps);
        copyJsonString(data, "cam3_audio_caps", config.cam3_audio_caps);

        copyJsonString(data, "cam4_video_caps", config.cam4_video_caps);
        copyJsonString(data, "cam4_audio_caps", config.cam4_audio_caps);

        copyJsonString(data, "photogrammetry_script", config.photogrammetry_script);
    } catch (const std::exception& e) {
        std::cerr << "Failed to parse config file " << path << ": "
                  << e.what() << std::endl;
        return false;
    }

    return true;
}

std::string makeSectionName(int section) {
    return "section_" + std::to_string(section);
}

std::string shellQuote(const std::string& value) {
    std::string quoted = "'";

    for (char c : value) {
        if (c == '\'') {
            quoted += "'\\''";
        } else {
            quoted += c;
        }
    }

    quoted += "'";
    return quoted;
}

std::string photogrammetryScript(const BlueStarConfig& config) {
    const char* script = std::getenv("BLUESTAR_WEBODM_SCRIPT");

    if (script && script[0] != '\0') {
        return script;
    }

    if (config.photogrammetry_script[0] != '\0') {
        return config.photogrammetry_script;
    }

    return "";
}

// On Windows, SDL_main.h redefines main() to SDL_main and SDL supplies the
// real WinMain, which calls SDL_main(int, char**). The signature has to match
// exactly or the link fails; the arguments are unused for now.
int main(int argc, char** argv) {
    (void)argc;
    (void)argv;

    SDL_SetAppMetadata(
        "Eastern Edge BlueStar Science Officer GUI",
        "1.0",
        app_id);

    // Optional, but useful on Linux desktops/Wayland/X11.
    SDL_SetHint(SDL_HINT_APP_ID, app_id);

    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS)) {
        std::cerr << "SDL_Init failed: " << SDL_GetError() << std::endl;
        return -1;
    }

    SDL_Window* window = SDL_CreateWindow(
        "Eastern Edge BlueStar Science Officer GUI",
        800,
        800,
        SDL_WINDOW_RESIZABLE |
            SDL_WINDOW_MAXIMIZED |
            SDL_WINDOW_HIGH_PIXEL_DENSITY); // no SDL_WINDOW_OPENGL

    if (!window) {
        std::cerr << "SDL_CreateWindow failed: " << SDL_GetError() << std::endl;
        SDL_Quit();
        return -1;
    }

    SDL_GPUShaderFormat shaderFormats =
        SDL_GPU_SHADERFORMAT_SPIRV | SDL_GPU_SHADERFORMAT_MSL;

#if defined(BLUESTAR_HAVE_DXIL)
    // Only advertise DXIL when the DXIL blobs were actually built, otherwise
    // SDL could pick the D3D12 backend and then fail to create shaders.
    shaderFormats |= SDL_GPU_SHADERFORMAT_DXIL;
#endif

    // The D3D12 debug layer needs the "Graphics Tools" optional Windows
    // feature installed; asking for it without that present fails device
    // creation outright.
#if defined(NDEBUG)
    const bool gpuDebugMode = false;
#else
    const bool gpuDebugMode = true;
#endif

    SDL_GPUDevice* gpuDevice = SDL_CreateGPUDevice(
        shaderFormats,
        gpuDebugMode,
        nullptr);

    if (!gpuDevice) {
        std::cerr << "SDL_CreateGPUDevice failed: " << SDL_GetError()
                  << std::endl;
        SDL_DestroyWindow(window);
        SDL_Quit();
        return -1;
    }

    if (!SDL_ClaimWindowForGPUDevice(gpuDevice, window)) {
        std::cerr << "SDL_ClaimWindowForGPUDevice failed: " << SDL_GetError()
                  << std::endl;
        return -1;
    }

    SDL_SetGPUSwapchainParameters(
        gpuDevice,
        window,
        SDL_GPU_SWAPCHAINCOMPOSITION_SDR,
        SDL_GPU_PRESENTMODE_VSYNC);

    if (!initGpuShared(gpuDevice)) {
        std::cerr << "Failed to init shared GPU resources" << std::endl;
        return -1;
    }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    ImGui::StyleColorsDark();
    applyBlueStarTheme(); // see src/Theme.cpp to tweak

    ImGui_ImplSDL3_InitForSDLGPU(window);

    ImGui_ImplSDLGPU3_InitInfo initInfo = {};
    initInfo.Device = gpuDevice;
    initInfo.ColorTargetFormat =
        SDL_GetGPUSwapchainTextureFormat(gpuDevice, window);
    initInfo.MSAASamples = SDL_GPU_SAMPLECOUNT_1;
    ImGui_ImplSDLGPU3_Init(&initInfo);

    const char* gpuBackend = SDL_GetGPUDeviceDriver(gpuDevice);

    SDL_PropertiesID gpuProps = SDL_GetGPUDeviceProperties(gpuDevice);

    const char* gpuName = SDL_GetStringProperty(
        gpuProps, SDL_PROP_GPU_DEVICE_NAME_STRING, "unknown");

    const char* gpuDriverName = SDL_GetStringProperty(
        gpuProps, SDL_PROP_GPU_DEVICE_DRIVER_NAME_STRING, "unknown");

    const char* gpuDriverVersion = SDL_GetStringProperty(
        gpuProps, SDL_PROP_GPU_DEVICE_DRIVER_VERSION_STRING, "unknown");

    const fs::path configPath = defaultConfigPath();

    std::string configStatus;

    if (loadBluestarConfigFromFile(configPath, bluestar_config)) {
        configStatus = "Config loaded";
        std::cout << "Loaded config file: " << configPath << std::endl;
    } else {
        configStatus = "Using default config";
        std::cout << "Using default config. Config path: " << configPath
                  << std::endl;
    }
    
    //create images
    ImTextureID noSignal = loadEmbeddedTexture(
        gpuDevice, nosignal_jpg, nosignal_jpg_len);

    Camera cam1(bluestar_config.cam1ip, bluestar_config.cam1_video_caps, bluestar_config.cam1_audio_caps, noSignal, 1);
    Camera cam2(bluestar_config.cam2ip, bluestar_config.cam2_video_caps, bluestar_config.cam2_audio_caps, noSignal, 2);
    Camera cam3(bluestar_config.cam3ip, bluestar_config.cam3_video_caps, bluestar_config.cam3_audio_caps, noSignal, 3);
    Camera cam4(bluestar_config.cam4ip, bluestar_config.cam4_video_caps, bluestar_config.cam4_audio_caps, noSignal, 4);

    Camera* cameras[] = {&cam1, &cam2, &cam3, &cam4};

    const std::string captureSessionId = makeLocalTimestampForPath();

    const fs::path captureRoot = defaultCaptureRoot();
    const fs::path captureSessionDir = captureRoot / captureSessionId;

    std::error_code captureDirError;
    fs::create_directories(captureSessionDir, captureDirError);

    if (captureDirError) {
        std::cerr << "Failed to create capture session directory: "
                << captureSessionDir << std::endl;
    } else {
        std::cout << "Capture session directory: " << captureSessionDir
                << std::endl;
    }

    auto updateScreenshotSection = [&]() {
        const std::string sectionName = makeSectionName(camScreenshotSection);
        const fs::path sectionDir = captureSessionDir / sectionName;

        currentScreenshotSectionName = sectionName;
        currentScreenshotSectionDir = sectionDir;

        std::error_code sectionDirError;
        fs::create_directories(sectionDir, sectionDirError);

        if (sectionDirError) {
            std::cerr << "Failed to create section directory: " << sectionDir
                    << std::endl;
        }

        cam1.setScreenshotSuffix(sectionName);
        cam2.setScreenshotSuffix(sectionName);
        cam3.setScreenshotSuffix(sectionName);
        cam4.setScreenshotSuffix(sectionName);

        cam1.setScreenshotDirectory(sectionDir.string());
        cam2.setScreenshotDirectory(sectionDir.string());
        cam3.setScreenshotDirectory(sectionDir.string());
        cam4.setScreenshotDirectory(sectionDir.string());

        std::cout << "Screenshot section set to: " << sectionName << std::endl;
        std::cout << "Screenshot directory set to: " << sectionDir << std::endl;
    };

    updateScreenshotSection();

    auto updateScreenshotCrop = [&]() {
        cam1.setScreenshotCrop(
            cam1ScreenshotCropEnabled,
            cam1ScreenshotCropLeft,
            cam1ScreenshotCropRight,
            cam1ScreenshotCropTop,
            cam1ScreenshotCropBottom);

        cam2.setScreenshotCrop(
            cam2ScreenshotCropEnabled,
            cam2ScreenshotCropLeft,
            cam2ScreenshotCropRight,
            cam2ScreenshotCropTop,
            cam2ScreenshotCropBottom);

        cam3.setScreenshotCrop(
            cam3ScreenshotCropEnabled,
            cam3ScreenshotCropLeft,
            cam3ScreenshotCropRight,
            cam3ScreenshotCropTop,
            cam3ScreenshotCropBottom);

        cam4.setScreenshotCrop(
            cam4ScreenshotCropEnabled,
            cam4ScreenshotCropLeft,
            cam4ScreenshotCropRight,
            cam4ScreenshotCropTop,
            cam4ScreenshotCropBottom);
    };

    updateScreenshotCrop();

    std::future<int> webodmUploadFuture;
    std::string webodmUploadStatus = "Photogramatry: idle";

    auto pollWebodmUpload = [&]() {
        if (!webodmUploadFuture.valid()) {
            return false;
        }

        const auto status =
            webodmUploadFuture.wait_for(std::chrono::milliseconds(0));

        if (status != std::future_status::ready) {
            return true;
        }

        try {
            const int exitCode = webodmUploadFuture.get();

            if (exitCode == 0) {
                webodmUploadStatus = "Photogrammetry: upload / processing complete";
            } else {
                webodmUploadStatus =
                    "Photogrammetry: failed, exit code " +
                    std::to_string(exitCode);
            }
        } catch (const std::exception& e) {
            webodmUploadStatus =
                std::string("Photogrammetry: upload / processing failed: ") + e.what();
        } catch (...) {
            webodmUploadStatus = "Photogrammetry: failed with unknown error";
        }

        return false;
    };

    auto launchWebodmUpload = [&](const fs::path& sectionDir,
                                const std::string& sectionName) {
        if (webodmUploadFuture.valid() &&
            webodmUploadFuture.wait_for(std::chrono::milliseconds(0)) !=
                std::future_status::ready) {
            webodmUploadStatus = "Photogrammetry: already running";
            return;
        }

        if (!fs::exists(sectionDir)) {
            webodmUploadStatus =
                "Photogrammetry: section directory does not exist: " +
                sectionDir.string();
            return;
        }

        const std::string scriptPath = photogrammetryScript(bluestar_config);

        if (scriptPath.empty()) {
            webodmUploadStatus =
                "Photogrammetry: no script configured. Set it in Config Editor.";
            return;
        }

        const std::string command =
            "python3 " + shellQuote(scriptPath) +
            " --section " + shellQuote(sectionName) +
            " --image-dir " + shellQuote(sectionDir.string());

        std::cout << "Launching Photogrammetry: " << command << std::endl;

        webodmUploadStatus = "Photogrammetry: processing " + sectionName;

        webodmUploadFuture = std::async(
            std::launch::async,
            [command]() {
                return std::system(command.c_str());
            });
    };

    cam1.start();
    cam2.start();
    cam3.start();
    cam4.start();

    //render loop
    bool done = false;

    while (!done) {
        SDL_Event event;

        while (SDL_PollEvent(&event)) {
            ImGui_ImplSDL3_ProcessEvent(&event);

            if (event.type == SDL_EVENT_QUIT) {
                done = true;
            }

            if (event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED &&
                event.window.windowID == SDL_GetWindowID(window)) {
                done = true;
            }
        }

        if (SDL_GetWindowFlags(window) & SDL_WINDOW_MINIMIZED) {
            SDL_Delay(10);
            continue;
        }

        ImGui_ImplSDLGPU3_NewFrame();
        ImGui_ImplSDL3_NewFrame();

        // Camera GPU work happens BEFORE ImGui's render pass.
        SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(gpuDevice);

        // Wait for the swapchain here, before sampling the cameras, not after
        // the frame has been built. This call blocks for most of a display
        // interval (~8ms at 120Hz), and any video frame picked up before it
        // would spend that whole time sitting in memory, already stale, waiting
        // to be presented. Waiting first means the frames sampled below are the
        // freshest available for the refresh they are actually going to.
        SDL_GPUTexture* swapchainTex = nullptr;
        SDL_WaitAndAcquireGPUSwapchainTexture(
            cmd, window, &swapchainTex, nullptr, nullptr);

        cam1.prepare(cmd);
        cam2.prepare(cmd);
        cam3.prepare(cmd);
        cam4.prepare(cmd);

        ImGui::NewFrame();

        const bool webodmUploadRunning = pollWebodmUpload();

        bool flipCam1VerticallyButtonPressed = false;
        bool flipCam2VerticallyButtonPressed = false;
        bool flipCam3VerticallyButtonPressed = false;
        bool flipCam4VerticallyButtonPressed = false;
        bool flipCam1HorizontallyButtonPressed = false;
        bool flipCam2HorizontallyButtonPressed = false;
        bool flipCam3HorizontallyButtonPressed = false;
        bool flipCam4HorizontallyButtonPressed = false;
        bool cam1ScreenshotButtonPressed = false;
        bool cam2ScreenshotButtonPressed = false;
        bool cam3ScreenshotButtonPressed = false;
        bool cam4ScreenshotButtonPressed = false;
        bool cam1ScreenshotCropButtonPressed = false;
        bool cam2ScreenshotCropButtonPressed = false;
        bool cam3ScreenshotCropButtonPressed = false;
        bool cam4ScreenshotCropButtonPressed = false;
        bool camIncrementSectionPressed = false;
        bool camWebODMUploadPressed = false;
#if defined(BLUESTAR_THEME_EDITOR)
        bool themeEditorTogglePressed = false;
#endif

        //top menu bar
        if (ImGui::BeginMainMenuBar()) {
            if (ImGui::BeginMenu("Windows")) {
                if (ImGui::MenuItem("Open Camera Window")) {
                    showCameraWindow = true;
                }
                if (ImGui::MenuItem("Open Config Window")) {
                    showConfigWindow = true;
                }          
                ImGui::EndMenu();
            }
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 20.0f); // Offset 
            if (ImGui::Button("Cam1 Screenshot")) {
                cam1ScreenshotButtonPressed = true;
            }
            ImGui::SameLine();
            if (ImGui::Button("Cam2 Screenshot")) {                
                cam2ScreenshotButtonPressed = true;
            }
            ImGui::SameLine();
            if (ImGui::Button("Cam3 Screenshot")) {                
                cam3ScreenshotButtonPressed = true;
            }
            ImGui::SameLine();
            if (ImGui::Button("Cam4 Screenshot")) {                
                cam4ScreenshotButtonPressed = true;
            }
            ImGui::SameLine();
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 20.0f);
            if (ImGui::Button("Increment Section")) {                
                camIncrementSectionPressed = true;
            }

            ImGui::SameLine();
            ImGui::Text("Section: %d", camScreenshotSection);

            ImGui::SameLine();
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 20.0f);
            if (webodmUploadRunning) {
                ImGui::BeginDisabled();
            }

            if (ImGui::Button("Upload")) {
                camWebODMUploadPressed = true;
            }

            if (webodmUploadRunning) {
                ImGui::EndDisabled();
            }

            ImGui::SameLine();
            ImGui::TextUnformatted(webodmUploadStatus.c_str());

            ImGui::SameLine(ImGui::GetWindowWidth() - 180);
            ImGui::Text("Photos: %d", camSectionTotalPhotos);
            
            //fps counter
            ImGui::SameLine();
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 10.0f);
            ImGui::Text("FPS: %.1f", ImGui::GetIO().Framerate);

            ImGui::EndMainMenuBar();
        }

        // Keyboard input handling.
        //
        // SDL_GetKeyboardState reads raw hardware state and knows nothing
        // about ImGui focus, so these shortcuts have to be suppressed while a
        // text field is capturing input -- otherwise typing a camera URL into
        // the Config Editor fires screenshots (A/S/D/F), toggles crop overlays
        // (1-4), increments the section (T) and launches a WebODM upload (U).
        const bool* keys = SDL_GetKeyboardState(nullptr);

        if (!ImGui::GetIO().WantCaptureKeyboard) {
            if (keys[SDL_SCANCODE_A]) cam1ScreenshotButtonPressed = true;
            if (keys[SDL_SCANCODE_S]) cam2ScreenshotButtonPressed = true;
            if (keys[SDL_SCANCODE_D]) cam3ScreenshotButtonPressed = true;
            if (keys[SDL_SCANCODE_F]) cam4ScreenshotButtonPressed = true;
            if (keys[SDL_SCANCODE_1]) cam1ScreenshotCropButtonPressed = true;
            if (keys[SDL_SCANCODE_2]) cam2ScreenshotCropButtonPressed = true;
            if (keys[SDL_SCANCODE_3]) cam3ScreenshotCropButtonPressed = true;
            if (keys[SDL_SCANCODE_4]) cam4ScreenshotCropButtonPressed = true;
            if (keys[SDL_SCANCODE_T]) camIncrementSectionPressed = true;
            if (keys[SDL_SCANCODE_U]) camWebODMUploadPressed = true;
        }

#if defined(BLUESTAR_THEME_EDITOR)
        // Deliberately outside the guard: F10 is never part of text entry, and
        // the editor should stay closable while one of its own inputs has focus.
        if (keys[SDL_SCANCODE_F10]) themeEditorTogglePressed = true;
#endif
        
        // We only want this input to be registered once per button hit 
        // rather than toggling every frame as long as button is pressed
        if (flipCam1VerticallyButtonPressed) {
            if (!flipCam1VerticallyButtonPressedLatch) cam1.flip_vertically();
            flipCam1VerticallyButtonPressedLatch = true;
        } else {
            flipCam1VerticallyButtonPressedLatch = false;
        }
        if (flipCam2VerticallyButtonPressed) {
            if (!flipCam2VerticallyButtonPressedLatch) cam2.flip_vertically();
            flipCam2VerticallyButtonPressedLatch = true;
        } else {
            flipCam2VerticallyButtonPressedLatch = false;
        }
        if (flipCam3VerticallyButtonPressed) {
            if (!flipCam3VerticallyButtonPressedLatch) cam3.flip_vertically();
            flipCam3VerticallyButtonPressedLatch = true;
        } else {
            flipCam3VerticallyButtonPressedLatch = false;
        }
        if (flipCam4VerticallyButtonPressed) {
            if (!flipCam4VerticallyButtonPressedLatch) cam4.flip_vertically();
            flipCam4VerticallyButtonPressedLatch = true;
        } else {
            flipCam4VerticallyButtonPressedLatch = false;
        }
        if (flipCam1HorizontallyButtonPressed) {
            if (!flipCam1HorizontallyButtonPressedLatch) cam1.flip_horizontally();
            flipCam1HorizontallyButtonPressedLatch = true;
        } else {
            flipCam1HorizontallyButtonPressedLatch = false;
        }
        if (flipCam2HorizontallyButtonPressed) {
            if (!flipCam2HorizontallyButtonPressedLatch) cam2.flip_horizontally();
            flipCam2HorizontallyButtonPressedLatch = true;
        } else {
            flipCam2HorizontallyButtonPressedLatch = false;
        }
        if (flipCam3HorizontallyButtonPressed) {
            if (!flipCam3HorizontallyButtonPressedLatch) cam3.flip_horizontally();
            flipCam3HorizontallyButtonPressedLatch = true;
        } else {
            flipCam3HorizontallyButtonPressedLatch = false;
        }
        if (flipCam4HorizontallyButtonPressed) {
            if (!flipCam4HorizontallyButtonPressedLatch) cam4.flip_horizontally();
            flipCam4HorizontallyButtonPressedLatch = true;
        } else {
            flipCam4HorizontallyButtonPressedLatch = false;
        }

        if (cam1ScreenshotButtonPressed) {
            if (!cam1ScreenshotButtonPressedLatch) {
                if (!cam1.screenshot()) {
                    std::cerr << "Failed to take screenshot for Cam1" << std::endl;
                } else {
                    ++camSectionTotalPhotos;
                }
            }
            cam1ScreenshotButtonPressedLatch = true;
        } else {
            cam1ScreenshotButtonPressedLatch = false;
        }

        if (cam2ScreenshotButtonPressed) {
            if (!cam2ScreenshotButtonPressedLatch) {
                if (!cam2.screenshot()) {
                    std::cerr << "Failed to take screenshot for Cam2" << std::endl;
                } else {
                    ++camSectionTotalPhotos;
                }
            }
            cam2ScreenshotButtonPressedLatch = true;
        } else {
            cam2ScreenshotButtonPressedLatch = false;
        }

        if (cam3ScreenshotButtonPressed) {
            if (!cam3ScreenshotButtonPressedLatch) {
                if (!cam3.screenshot()) {
                    std::cerr << "Failed to take screenshot for Cam3" << std::endl;
                } else {
                    ++camSectionTotalPhotos;
                }
            }
            cam3ScreenshotButtonPressedLatch = true;
        } else {
            cam3ScreenshotButtonPressedLatch = false;
        }

        if (cam4ScreenshotButtonPressed) {
            if (!cam4ScreenshotButtonPressedLatch) {
                if (!cam4.screenshot()) {
                    std::cerr << "Failed to take screenshot for Cam4" << std::endl;
                } else {
                    ++camSectionTotalPhotos;
                }
            }
            cam4ScreenshotButtonPressedLatch = true;
        } else {
            cam4ScreenshotButtonPressedLatch = false;
        }

        if (cam1ScreenshotCropButtonPressed) {
            if (!cam1ScreenshotCropButtonPressedLatch) cam1ScreenshotCropEnabled = !cam1ScreenshotCropEnabled;;
            normalizeScreenshotCrop(cam1ScreenshotCropLeft, cam1ScreenshotCropRight, cam1ScreenshotCropTop, cam1ScreenshotCropBottom);
            updateScreenshotCrop();
            cam1ScreenshotCropButtonPressedLatch = true;
        } else {
            cam1ScreenshotCropButtonPressedLatch = false;
        }

        if (cam2ScreenshotCropButtonPressed) {
            if (!cam2ScreenshotCropButtonPressedLatch) cam2ScreenshotCropEnabled = !cam2ScreenshotCropEnabled;;
            normalizeScreenshotCrop(cam2ScreenshotCropLeft, cam2ScreenshotCropRight, cam2ScreenshotCropTop, cam2ScreenshotCropBottom);
            updateScreenshotCrop();
            cam2ScreenshotCropButtonPressedLatch = true;
        } else {
            cam2ScreenshotCropButtonPressedLatch = false;
        }

        if (cam3ScreenshotCropButtonPressed) {
            if (!cam3ScreenshotCropButtonPressedLatch) cam3ScreenshotCropEnabled = !cam3ScreenshotCropEnabled;;
            normalizeScreenshotCrop(cam3ScreenshotCropLeft, cam3ScreenshotCropRight, cam3ScreenshotCropTop, cam3ScreenshotCropBottom);
            updateScreenshotCrop();
            cam3ScreenshotCropButtonPressedLatch = true;
        } else {
            cam3ScreenshotCropButtonPressedLatch = false;
        }

        if (cam4ScreenshotCropButtonPressed) {
            if (!cam4ScreenshotCropButtonPressedLatch) cam4ScreenshotCropEnabled = !cam4ScreenshotCropEnabled;;
            normalizeScreenshotCrop(cam4ScreenshotCropLeft, cam4ScreenshotCropRight, cam4ScreenshotCropTop, cam4ScreenshotCropBottom);
            updateScreenshotCrop();
            cam4ScreenshotCropButtonPressedLatch = true;
        } else {
            cam4ScreenshotCropButtonPressedLatch = false;
        }

        if (camIncrementSectionPressed) {
            if (!camIncrementSectionPressedLatch) {
                ++camScreenshotSection;
                camSectionTotalPhotos = 0;
                updateScreenshotSection();
            }
            camIncrementSectionPressedLatch = true;
        } else {
            camIncrementSectionPressedLatch = false;
        }

        if (camWebODMUploadPressed) {
            if (!camWebODMUploadPressedLatch) {
                cam1.waitForScreenshotWrites();
                cam2.waitForScreenshotWrites();
                cam3.waitForScreenshotWrites();
                cam4.waitForScreenshotWrites();

                launchWebodmUpload(
                    currentScreenshotSectionDir,
                    currentScreenshotSectionName);
            }
            camWebODMUploadPressedLatch = true;
        } else {
            camWebODMUploadPressedLatch = false;
        }

#if defined(BLUESTAR_THEME_EDITOR)
        if (themeEditorTogglePressed) {
            if (!themeEditorTogglePressedLatch) showThemeEditor = !showThemeEditor;
            themeEditorTogglePressedLatch = true;
        } else {
            themeEditorTogglePressedLatch = false;
        }

        drawThemeEditor(&showThemeEditor);
#endif
        
        // config window
        if (showConfigWindow) {
            ImGui::SetNextWindowSize(ImVec2(750, 400), ImGuiCond_FirstUseEver); // Prevents the window from not being resizeable
            ImGui::Begin("Config Editor", &showConfigWindow);
            if (ImGui::BeginTabBar("Config Tabs")) {
                if (ImGui::BeginTabItem("Cameras")) {


                    #if defined(BLUESTAR_CAMERA_BACKEND_WEBRTCBIN)
                        constexpr int cameraColumnCount = 5;
                        constexpr int statusColumnIndex = 4;
                    #else
                        constexpr int cameraColumnCount = 3;
                        constexpr int statusColumnIndex = 2;
                    #endif

                    ImGui::Text("URLs must include all elements. (ie http://192.168.137.200:8889/cam/whep)");

                    #if defined(BLUESTAR_CAMERA_BACKEND_WEBRTCBIN)
                        ImGui::Text("Video and audio caps can be left blank for the defaults. (H264 video; Opus/PCMU/PCMA audio, received and discarded)");
                        ImGui::Text("Set audio caps to \"none\" to offer no audio at all, which suits cameras that do not send any.");
                    #endif

                    // Nothing is dialled while a field still has focus -- a
                    // half-typed URL would otherwise kick off a connection
                    // attempt on every keystroke.
                    ImGui::TextDisabled(
                        "Changes are applied when you click out of a field "
                        "(or press Enter).");

                    ImGui::TextWrapped(
                        "Config file: %s",
                        configPath.string().c_str());

                    if (ImGui::Button("Save Config")) {
                        if (saveBluestarConfigToFile(
                                configPath,
                                bluestar_config)) {
                            configStatus = "Config saved";
                        } else {
                            configStatus = "Failed to save config";
                        }
                    }

                    ImGui::SameLine();
                    ImGui::TextUnformatted(configStatus.c_str());

                    ImGui::Separator();
                    ImGui::Text("Photogrammetry Script:");
                    ImGui::SameLine();
                    ImGui::InputText("##photo_script", bluestar_config.photogrammetry_script, 1024);

                    ImGui::Separator();

                    if (ImGui::BeginTable("Camera Table", cameraColumnCount, ImGuiTableFlags_Borders |
                                ImGuiTableFlags_RowBg |
                                ImGuiTableFlags_SizingStretchSame |
                                ImGuiTableFlags_Resizable)) {

                        ImGui::TableSetupColumn("Number", ImGuiTableColumnFlags_WidthFixed, 100.0f);
                        ImGui::TableSetupColumn("URL", ImGuiTableColumnFlags_WidthStretch);

                        #if defined(BLUESTAR_CAMERA_BACKEND_WEBRTCBIN)
                            ImGui::TableSetupColumn(
                                "Video Caps",
                                ImGuiTableColumnFlags_WidthStretch);

                            ImGui::TableSetupColumn(
                                "Audio Caps",
                                ImGuiTableColumnFlags_WidthStretch);
                        #endif

                        ImGui::TableSetupColumn(
                            "Status",
                            ImGuiTableColumnFlags_WidthFixed,
                            200.0f);

                        ImGui::TableHeadersRow();

                        char* cameraUrls[] = {
                            bluestar_config.cam1ip,
                            bluestar_config.cam2ip,
                            bluestar_config.cam3ip,
                            bluestar_config.cam4ip,
                        };

                        char* cameravcap[] = {
                            bluestar_config.cam1_video_caps,
                            bluestar_config.cam2_video_caps,
                            bluestar_config.cam3_video_caps,
                            bluestar_config.cam4_video_caps,
                        };

                        char* cameraacap[] = {
                            bluestar_config.cam1_audio_caps,
                            bluestar_config.cam2_audio_caps,
                            bluestar_config.cam3_audio_caps,
                            bluestar_config.cam4_audio_caps,
                        };

                        for (size_t cam = 0; cam < 4; ++cam) {
                            ImGui::TableNextRow();

                            // Set once a field is left after being edited
                            // (ImGui counts Enter as leaving it), which is the
                            // only point at which a camera is redialled.
                            bool endpointCommitted = false;

                            ImGui::TableSetColumnIndex(0);
                            ImGui::Text("Camera %zu", cam + 1);

                            ImGui::TableSetColumnIndex(1);
                            ImGui::SetNextItemWidth(-FLT_MIN); // -FLT_MIN Sets it to be as wide as the col
                            ImGui::InputText(
                                (std::string("##camera_url_") + std::to_string(cam)).c_str(),
                                cameraUrls[cam],
                                512);
                            endpointCommitted |= ImGui::IsItemDeactivatedAfterEdit();

                            #if defined(BLUESTAR_CAMERA_BACKEND_WEBRTCBIN)
                                ImGui::TableSetColumnIndex(2);
                                ImGui::SetNextItemWidth(-FLT_MIN);
                                ImGui::InputText(
                                    (std::string("##camera_video_caps_") + std::to_string(cam)).c_str(),
                                    cameravcap[cam],
                                    1024);
                                endpointCommitted |= ImGui::IsItemDeactivatedAfterEdit();

                                ImGui::TableSetColumnIndex(3);
                                ImGui::SetNextItemWidth(-FLT_MIN);
                                ImGui::InputText(
                                    (std::string("##camera_audio_caps_") + std::to_string(cam)).c_str(),
                                    cameraacap[cam],
                                    1024);
                                endpointCommitted |= ImGui::IsItemDeactivatedAfterEdit();
                            #endif

                            if (endpointCommitted) {
                                cameras[cam]->setEndpoint(
                                    cameraUrls[cam],
                                    cameravcap[cam],
                                    cameraacap[cam]);
                            }

                            ImGui::TableSetColumnIndex(statusColumnIndex);

                            // An edit that has not been committed yet is worth
                            // calling out, otherwise "Live" next to a URL the
                            // user just retyped reads as a lie.
                            const bool pending =
                                !endpointEquals(
                                    *cameras[cam],
                                    cameraUrls[cam],
                                    cameravcap[cam],
                                    cameraacap[cam]);

                            if (pending) {
                                ImGui::TextColored(
                                    ImVec4(1.0f, 0.78f, 0.25f, 1.0f),
                                    "Not applied yet");
                            } else {
                                ImGui::TextColored(
                                    statusColor(cameras[cam]->status()),
                                    "%s",
                                    cameras[cam]->statusText().c_str());
                            }
                        }

                        ImGui::EndTable();
                    }

                    ImGui::SeparatorText("VET (Virtual Electrical Tape) Settings");
                    if (ImGui::BeginTable("Camera Crop", 6, ImGuiTableFlags_Borders |
                                     ImGuiTableFlags_RowBg |
                                     ImGuiTableFlags_SizingStretchSame |
                                     ImGuiTableFlags_Borders |
                                     ImGuiTableFlags_Resizable)) {
                    
                        ImGui::TableSetupColumn("Camera", ImGuiTableColumnFlags_WidthFixed, 60.0f);
                        ImGui::TableSetupColumn("Enabled", ImGuiTableColumnFlags_WidthFixed, 60.0f);
                        ImGui::TableSetupColumn("Crop Left", ImGuiTableColumnFlags_WidthStretch);
                        ImGui::TableSetupColumn("Crop Right", ImGuiTableColumnFlags_WidthStretch);
                        ImGui::TableSetupColumn("Crop Top", ImGuiTableColumnFlags_WidthStretch);
                        ImGui::TableSetupColumn("Crop Bottom", ImGuiTableColumnFlags_WidthStretch);
                        ImGui::TableHeadersRow();
                        
                        bool* CropEnabled[] = {&cam1ScreenshotCropEnabled, &cam2ScreenshotCropEnabled, &cam3ScreenshotCropEnabled, &cam4ScreenshotCropEnabled,};
                        float* CropLeft[] = {&cam1ScreenshotCropLeft, &cam2ScreenshotCropLeft, &cam3ScreenshotCropLeft, &cam4ScreenshotCropLeft,};
                        float* CropRight[] = {&cam1ScreenshotCropRight, &cam2ScreenshotCropRight, &cam3ScreenshotCropRight, &cam4ScreenshotCropRight,};
                        float* CropTop[] = {&cam1ScreenshotCropTop, &cam2ScreenshotCropTop, &cam3ScreenshotCropTop, &cam4ScreenshotCropTop,};
                        float* CropBottom[] = {&cam1ScreenshotCropBottom, &cam2ScreenshotCropBottom, &cam3ScreenshotCropBottom, &cam4ScreenshotCropBottom,};
                        bool cropChanged[4] = {};

                        for (size_t cam = 0; cam < 4; ++cam) {
                            ImGui::TableNextRow();

                            ImGui::TableSetColumnIndex(0);
                            ImGui::Text("Camera %zu", cam + 1);

                            ImGui::TableSetColumnIndex(1);
                            cropChanged[cam] |= ImGui::Checkbox((std::string("##camera_crop_enabled_") + std::to_string(cam)).c_str(), CropEnabled[cam]);
                            ImGui::TableSetColumnIndex(2);
                            ImGui::SetNextItemWidth(-FLT_MIN);
                            cropChanged[cam] |= ImGui::SliderFloat((std::string("##camera_crop_left_") + std::to_string(cam)).c_str(), CropLeft[cam], 0.0f, 0.95f,"%.2f");
                            ImGui::TableSetColumnIndex(3);
                            ImGui::SetNextItemWidth(-FLT_MIN);
                            cropChanged[cam] |= ImGui::SliderFloat((std::string("##camera_crop_right_") + std::to_string(cam)).c_str(), CropRight[cam], 0.0f, 0.95f,"%.2f");
                            ImGui::TableSetColumnIndex(4);
                            ImGui::SetNextItemWidth(-FLT_MIN);
                            cropChanged[cam] |= ImGui::SliderFloat((std::string("##camera_crop_top_") + std::to_string(cam)).c_str(), CropTop[cam], 0.0f, 0.95f,"%.2f");
                            ImGui::TableSetColumnIndex(5);
                            ImGui::SetNextItemWidth(-FLT_MIN);
                            cropChanged[cam] |= ImGui::SliderFloat((std::string("##camera_crop_bottom_") + std::to_string(cam)).c_str(), CropBottom[cam], 0.0f, 0.95f,"%.2f");

                            if (cropChanged[cam]) {
                                normalizeScreenshotCrop(*CropLeft[cam], *CropRight[cam], *CropTop[cam], *CropBottom[cam]);
                                updateScreenshotCrop();
                            }
                        }
                        ImGui::EndTable();
                    }
                    ImGui::EndTabItem();

                }

                if (ImGui::BeginTabItem("Controls")) {
                    ImGui::SeparatorText("Screenshot Cameras");
                    ImGui::Text("A - Screenshot Camera 1");
                    ImGui::Text("S - Screenshot Camera 2");
                    ImGui::Text("D - Screenshot Camera 3");
                    ImGui::Text("F - Screenshot Camera 4");
                    ImGui::SeparatorText("Screenshot Crop");
                    ImGui::Text("1 - Crop Camera 1");
                    ImGui::Text("2 - Crop Camera 2");
                    ImGui::Text("3 - Crop Camera 3");
                    ImGui::Text("4 - Crop Camera 4");
                    ImGui::SeparatorText("Other");
                    ImGui::Text("T - Increment Section");
                    ImGui::Text("U - Start Photogramatry");
                    
                    ImGui::EndTabItem();
                }

                if (ImGui::BeginTabItem("About GUI")) {
                    ImGui::Text("Eastern Edge");
                    ImGui::Spacing();
                    ImGui::Text("BlueStar Science Officer GUI");
                    ImGui::Text("MATE ROV 2026");

                    ImGui::Spacing();
                    ImGui::Spacing();

                    ImGui::Text("Camera Backend:");
                    ImGui::SameLine(); 
                    ImGui::TextUnformatted(cameraStreamBackendName());

                    ImGui::Text("GPU Backend:");
                    ImGui::SameLine();
                    ImGui::TextUnformatted(gpuBackend ? gpuBackend : "null");

                    ImGui::Text("GPU:");
                    ImGui::SameLine();
                    ImGui::TextUnformatted(gpuName);

                    ImGui::Text("GPU Driver:");
                    ImGui::SameLine();
                    ImGui::Text("%s %s", gpuDriverName, gpuDriverVersion);
                    ImGui::EndTabItem();
                }
                
                ImGui::EndTabBar();
            }
            ImGui::End();
        }

        //camera window
        if (showCameraWindow) {
            ImGui::SetNextWindowSize(ImVec2(io.DisplaySize.x, (io.DisplaySize.y - ImGui::GetFrameHeight())));
            ImGui::SetNextWindowPos(ImVec2{0, ImGui::GetFrameHeight()});
            // Makes sure 2x2 always fills whole window.
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(4.0f, 4.0f));
            ImGui::Begin("Camera Window", &showCameraWindow, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoBringToFrontOnFocus);
        
            // 2x2 grid filling the content region. Derived from the actual
            // cursor origin and spacing rather than fixed pixel offsets, so it
            // survives changes to padding, font size or DPI.
            const ImVec2 origin = ImGui::GetCursorPos();
            const ImVec2 avail  = ImGui::GetContentRegionAvail();
            const ImVec2 gap    = ImGui::GetStyle().ItemSpacing;

            const ImVec2 cell(
                (avail.x - gap.x) * 0.5f,
                (avail.y - gap.y) * 0.5f);

            const float col2 = origin.x + cell.x + gap.x;
            const float row2 = origin.y + cell.y + gap.y;

            ImGui::SetCursorPos(origin);
            cam1.render(cell);
            ImGui::SetCursorPos(ImVec2(col2, origin.y));
            cam2.render(cell);
            ImGui::SetCursorPos(ImVec2(origin.x, row2));
            cam3.render(cell);
            ImGui::SetCursorPos(ImVec2(col2, row2));
            cam4.render(cell);

            ImGui::End();
            ImGui::PopStyleVar();
        }

        ImGui::Render();
        ImDrawData* drawData = ImGui::GetDrawData();

        if (swapchainTex) {
            ImGui_ImplSDLGPU3_PrepareDrawData(drawData, cmd);

            SDL_GPUColorTargetInfo target = {};
            target.texture = swapchainTex;
            target.load_op = SDL_GPU_LOADOP_CLEAR;
            target.store_op = SDL_GPU_STOREOP_STORE;
            target.clear_color = SDL_FColor{0.0f, 0.0f, 0.0f, 1.0f};

            SDL_GPURenderPass* pass =
                SDL_BeginGPURenderPass(cmd, &target, 1, nullptr);
            ImGui_ImplSDLGPU3_RenderDrawData(drawData, cmd, pass);
            SDL_EndGPURenderPass(pass);
        }

        SDL_SubmitGPUCommandBuffer(cmd);
    }

    SDL_WaitForGPUIdle(gpuDevice);

    ImGui_ImplSDLGPU3_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();

    cam1.stop();
    cam2.stop();
    cam3.stop();
    cam4.stop();

    shutdownGpuShared();
    SDL_ReleaseWindowFromGPUDevice(gpuDevice, window);
    SDL_DestroyGPUDevice(gpuDevice);
    SDL_DestroyWindow(window);
    SDL_Quit();
    
    return 0;
}