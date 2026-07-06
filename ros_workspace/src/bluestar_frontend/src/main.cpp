#include "Image.hpp"

#include <glad/glad.h>
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include "imgui.h"
#include "backends/imgui_impl_sdl3.h"
#include "backends/imgui_impl_opengl3.h"

#include <nlohmann/json.hpp>

#include "Config.hpp"
#include "ROS.hpp"
#include "Camera.hpp"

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

using json = nlohmann::json;
namespace fs = std::filesystem;

UserConfig user_config;
BlueStarConfig bluestar_config;
Power power;
Power previous_power_settings;
Power fast_mode_settings;

bool showConfigWindow = false;
bool showCameraWindow = false;
bool showPilotWindow = false;

vector<string> names;
vector<string> configs;

int configuration_mode_thruster_number = 0;
bool configuration_mode = false;
bool keyboard_mode = false;
bool fast_mode = false;
bool invert_controls = false;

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

int camScreenshotSection = 0;

bool cam1ScreenshotCropEnabled = false;
float cam1ScreenshotCropLeft = 0.15f;
float cam1ScreenshotCropRight = 0.15f;
float cam1ScreenshotCropTop = 0.00f;
float cam1ScreenshotCropBottom = 0.00f;

bool cam2ScreenshotCropEnabled = false;
float cam2ScreenshotCropLeft = 0.15f;
float cam2ScreenshotCropRight = 0.15f;
float cam2ScreenshotCropTop = 0.00f;
float cam2ScreenshotCropBottom = 0.00f;

bool cam3ScreenshotCropEnabled = false;
float cam3ScreenshotCropLeft = 0.15f;
float cam3ScreenshotCropRight = 0.15f;
float cam3ScreenshotCropTop = 0.00f;
float cam3ScreenshotCropBottom = 0.00f;

bool cam4ScreenshotCropEnabled = false;
float cam4ScreenshotCropLeft = 0.15f;
float cam4ScreenshotCropRight = 0.15f;
float cam4ScreenshotCropTop = 0.00f;
float cam4ScreenshotCropBottom = 0.00f;

bool servo_1_cw_latch = false;
bool servo_2_cw_latch = false;
bool servo_3_cw_latch = false;
bool servo_4_cw_latch = false;
bool servo_1_ccw_latch = false;
bool servo_2_ccw_latch = false;
bool servo_3_ccw_latch = false;
bool servo_4_ccw_latch = false;

bool brighten_led_latch_1 = false;
bool brighten_led_latch_2 = false;
bool dim_led_latch_1 = false;
bool dim_led_latch_2 = false;

bool fast_mode_latch = false;
bool fast_mode_toggle_state = false;
bool fast_mode_toggle_latch = false;

bool invert_controls_latch = false;

bool thruster_macro_latch_1 = false;
bool thruster_macro_latch_2 = false;
bool thruster_macro_latch_3 = false;
bool thruster_macro_latch_4 = false;

int LED_BRIGHTNESS_INCREMENT = 51; // 5 levels
int SERVO_FREQ_INCREMENT = 17; // 15 levels

const char* app_id = "EasternEdge.BlueStar.Frontend";

// Predeclare function
void saveGlobalConfig(std::shared_ptr<SaveConfigPublisher> saveConfigNode, const BlueStarConfig& bluestar_config);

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

struct CliOptions {
    std::optional<std::string> userConfigName;
};

CliOptions parseCliOptions(int argc, char** argv) {
    CliOptions options;

    auto args = rclcpp::remove_ros_arguments(argc, argv);

    for (size_t i = 1; i < args.size(); ++i) {
        const std::string arg = args[i];

        if (arg == "--user-config") {
            if (i + 1 >= args.size()) {
                throw std::runtime_error("--user-config requires a value");
            }

            options.userConfigName = args[++i];
        } else if (arg == "--help") {
            std::cout
                << "BlueStar GUI options:\n"
                << "  --user-config NAME    Load user config from CLI\n";

            std::exit(0);
        }
    }

    return options;
}


// Userconfig loading
bool loadUserConfigFromJson(
    UserConfig& output,
    const std::string& configName,
    const std::string& configString
) {
    try {
        json configData = json::parse(configString);

        std::snprintf(
            output.name,
            sizeof(output.name),
            "%s",
            configData.value("name", configName).c_str()
        );

        output.deadzone = configData.value("deadzone", 0.1f);
        output.controllerName = configData.value("controller1", "");
        output.controllerGuid = configData.value("controller1_guid", "");

        output.show_co_pilot_window = configData.value("show_co_pilot_window", false);
        output.show_camera_window = configData.value("show_camera_window", false);

        showPilotWindow = output.show_co_pilot_window;
        showCameraWindow = output.show_camera_window;

        output.cam1_enable_crop = configData.value("cam1_enable_crop", false);
        output.cam2_enable_crop = configData.value("cam2_enable_crop", false);
        output.cam3_enable_crop = configData.value("cam3_enable_crop", false);
        output.cam4_enable_crop = configData.value("cam4_enable_crop", false);

        cam1ScreenshotCropEnabled = output.cam1_enable_crop;
        cam2ScreenshotCropEnabled = output.cam2_enable_crop;
        cam3ScreenshotCropEnabled = output.cam3_enable_crop;
        cam4ScreenshotCropEnabled = output.cam4_enable_crop;

        output.buttonActions.clear();
        output.axisActions.clear();

        if (configData.contains("mappings") &&
            configData["mappings"].contains("0")) {
            const auto& mappings = configData["mappings"]["0"];

            if (mappings.contains("buttons")) {
                for (auto& mapping : mappings["buttons"].items()) {
                    output.buttonActions.push_back(
                        stringToButtonAction(mapping.value())
                    );
                }
            }

            if (mappings.contains("axes")) {
                for (auto& mapping : mappings["axes"].items()) {
                    output.axisActions.push_back(
                        stringToAxisAction(mapping.value())
                    );
                }
            }

            if (mappings.contains("touchpad_axes")) {
                for (auto& mapping : mappings["touchpad_axes"].items()) {
                    output.touchpadAxisActions.push_back(
                        stringToAxisAction(mapping.value())
                    );
                }
            }
        }

        return true;
    } catch (const std::exception& e) {
        std::cerr << "Failed to load user config '" << configName
                  << "': " << e.what() << std::endl;
        return false;
    }
}

bool loadUserConfigByName(
    UserConfig& output,
    const std::string& configName,
    const std::vector<std::string>& names,
    const std::vector<std::string>& configs
) {
    for (size_t i = 0; i < names.size(); ++i) {
        if (names[i] == configName) {
            return loadUserConfigFromJson(output, names[i], configs[i]);
        }
    }

    std::cerr << "User config not found: " << configName << std::endl;
    return false;
}

struct ControllerState {
    SDL_Gamepad* gamepad = nullptr;
    SDL_JoystickID instanceId = 0;
};

bool hasController(const ControllerState& controller) {
    return controller.gamepad && SDL_GamepadConnected(controller.gamepad);
}

void closeController(ControllerState& controller) {
    if (controller.gamepad) {
        SDL_CloseGamepad(controller.gamepad);
        controller.gamepad = nullptr;
    }

    controller.instanceId = 0;
}

std::string joystickGuidToString(SDL_JoystickID instanceId) {
    char guidString[33] = {};
    SDL_GUIDToString(
        SDL_GetGamepadGUIDForID(instanceId),
        guidString,
        sizeof(guidString));

    return guidString;
}

std::string currentjoystickGuid(const ControllerState& controller) {
    if (!hasController(controller)) {
        return "";
    }

    return joystickGuidToString(controller.instanceId);
}

float normalizeSignedAxis(Sint16 rawAxisValue) {
    if (rawAxisValue < 0) {
        return static_cast<float>(rawAxisValue) / 32768.0f;
    }

    return static_cast<float>(rawAxisValue) / 32767.0f;
}

float getJoystickAxisNormalized(SDL_Gamepad* gamepad, SDL_GamepadAxis axis) {
    return normalizeSignedAxis(SDL_GetGamepadAxis(gamepad, axis));
}


float getTouchpadVirtualAxisValue(SDL_Gamepad* gamepad, int touchpadAxisIndex, bool& fingerDown) {
    fingerDown = false;

    if (!gamepad) {
        return 0.0f;
    }

    const int touchpad = touchpadAxisIndex / 2;
    const bool useX = touchpadAxisIndex % 2 == 0;

    if (touchpad < 0 || touchpad >= SDL_GetNumGamepadTouchpads(gamepad)) {
        return 0.0f;
    }

    if (SDL_GetNumGamepadTouchpadFingers(gamepad, touchpad) <= 0) {
        return 0.0f;
    }

    bool state = false;
    float x = 0.0f;
    float y = 0.0f;
    float pressure = 0.0f;

    if (!SDL_GetGamepadTouchpadFinger(gamepad, touchpad, 0, &state, &x, &y, &pressure)) {
        return 0.0f;
    }

    if (!state) {
        return 0.0f;
    }

    fingerDown = true;

    // SDL touchpad coordinates are 0..1.
    // Convert to axis-ish -1..1, centered on the touchpad.
    const float value01 = useX ? x : y;
    return value01 * 2.0f - 1.0f;
}

std::string touchpadAxisLabel(int touchpadAxisIndex) {
    const int touchpad = touchpadAxisIndex / 2;
    const bool useX = touchpadAxisIndex % 2 == 0;

    return "Touchpad " + std::to_string(touchpad) + " " +
        std::string(useX ? "X" : "Y");
}

void ensureUserConfigActionSizes(UserConfig& config, SDL_Gamepad* gamepad) {
    if (!gamepad) {
        return;
    }

    if (config.buttonActions.size() <
        static_cast<size_t>(SDL_GAMEPAD_BUTTON_COUNT)) {
        config.buttonActions.resize(
            SDL_GAMEPAD_BUTTON_COUNT,
            ButtonAction::NONE);
    }

    if (config.axisActions.size() <
        static_cast<size_t>(SDL_GAMEPAD_AXIS_COUNT)) {
        config.axisActions.resize(
            SDL_GAMEPAD_AXIS_COUNT,
            AxisAction::NONE);
    }

    const int touchpadAxisCount = SDL_GetNumGamepadTouchpads(gamepad) * 2;

    if (config.touchpadAxisActions.size() <
        static_cast<size_t>(touchpadAxisCount)) {
        config.touchpadAxisActions.resize(
            touchpadAxisCount,
            AxisAction::NONE);
    }
}

void openFirstController(ControllerState& controller) {
    if (hasController(controller)) {
        return;
    }

    closeController(controller);

    int joystickCount = 0;
    SDL_JoystickID* joysticks = SDL_GetGamepads(&joystickCount);

    if (!joysticks) {
        return;
    }

    if (joystickCount > 0) {
        controller.gamepad = SDL_OpenGamepad(joysticks[0]);

        if (controller.gamepad) {
            controller.instanceId = SDL_GetGamepadID(controller.gamepad);

            std::cout << "Opened controller: "
                      << SDL_GetGamepadName(controller.gamepad)
                      << std::endl;
        } else {
            std::cerr << "Failed to open controller: "
                      << SDL_GetError()
                      << std::endl;
        }
    }

    SDL_free(joysticks);
}

bool validateUserConfig(
    const UserConfig& config,
    const ControllerState& controller,
    std::string& error)
{
    if (!hasController(controller)) {
        error = "No controller connected";
        return false;
    }

    const char* joystickName = SDL_GetGamepadName(controller.gamepad);
    const std::string joystickGuid = currentjoystickGuid(controller);

    if (!config.controllerGuid.empty()) {
        if (config.controllerGuid != joystickGuid) {
            error = "Controller GUID does not match config";
            return false;
        }
    } else if (!config.controllerName.empty()) {
        if (!joystickName || config.controllerName != joystickName) {
            error = "Controller name does not match config";
            return false;
        }
    } else {
        error = "Config does not contain controller identity metadata";
        return false;
    }
    
    if (config.buttonActions.size() >
        static_cast<size_t>(SDL_GAMEPAD_BUTTON_COUNT)) {
        error = "Config expects more gamepad buttons than SDL exposes";
        return false;
    }

    if (config.axisActions.size() >
        static_cast<size_t>(SDL_GAMEPAD_AXIS_COUNT)) {
        error = "Config expects more gamepad axes than SDL exposes";
        return false;
    }

    const int touchpadAxisCount = SDL_GetNumGamepadTouchpads(controller.gamepad) * 2;

    if (config.touchpadAxisActions.size() >
        static_cast<size_t>(touchpadAxisCount)) {
        error = "Config expects more touchpad axes than gamepad exposes";
        return false;
    }

    error.clear();
    return true;
}

int main(int argc, char **argv) {
    SDL_SetAppMetadata(
        "Eastern Edge BlueStar GUI",
        "1.0",
        app_id);

    // Optional, but useful on Linux desktops/Wayland/X11.
    SDL_SetHint(SDL_HINT_APP_ID, app_id);

    // Steam Controller 2026 exprimentation
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI, "1");
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_STEAM, "1");
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");


    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS | SDL_INIT_GAMEPAD)) {
        std::cerr << "SDL_Init failed: " << SDL_GetError() << std::endl;
        return -1;
    }

    ControllerState controller;
    openFirstController(controller);

    #if defined(__APPLE__)
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 4);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG);
    #else
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, 0);
    #endif

    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);

    SDL_Window* window = SDL_CreateWindow(
        "Eastern Edge BlueStar Science Officer GUI",
        800,
        800,
        SDL_WINDOW_OPENGL |
            SDL_WINDOW_RESIZABLE |
            SDL_WINDOW_MAXIMIZED |
            SDL_WINDOW_HIGH_PIXEL_DENSITY);

    if (!window) {
        std::cerr << "SDL_CreateWindow failed: " << SDL_GetError() << std::endl;
        SDL_Quit();
        return -1;
    }

    SDL_GLContext glContext = SDL_GL_CreateContext(window);

    if (!glContext) {
        std::cerr << "SDL_GL_CreateContext failed: " << SDL_GetError()
                << std::endl;
        SDL_DestroyWindow(window);
        SDL_Quit();
        return -1;
    }

    if (!SDL_GL_MakeCurrent(window, glContext)) {
        std::cerr << "SDL_GL_MakeCurrent failed: " << SDL_GetError()
                << std::endl;
        SDL_GL_DestroyContext(glContext);
        SDL_DestroyWindow(window);
        SDL_Quit();
        return -1;
    }

    SDL_GL_SetSwapInterval(1);

    if (!gladLoadGLLoader((GLADloadproc)SDL_GL_GetProcAddress)) {
        std::cerr << "Failed to initialize GLAD" << std::endl;
        SDL_GL_DestroyContext(glContext);
        SDL_DestroyWindow(window);
        SDL_Quit();
        return -1;
    }

    // OpenGL info
    const GLubyte* version = glGetString(GL_VERSION);
    const GLubyte* renderer = glGetString(GL_RENDERER);

    // std::cerr << "GL_VERSION: "
    //         << (version ? reinterpret_cast<const char*>(version) : "null")
    //         << std::endl;
    // std::cerr << "GL_RENDERER: "
    //         << (renderer ? reinterpret_cast<const char*>(renderer) : "null")
    //         << std::endl;

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    ImGui::StyleColorsDark();
    ImGui_ImplSDL3_InitForOpenGL(window, glContext);
    ImGui_ImplOpenGL3_Init("#version 330");
    rclcpp::init(argc, argv);

    CliOptions cliOptions;

    try {
        cliOptions = parseCliOptions(argc, argv);
    } catch (const std::exception& e) {
        std::cerr << "CLI error: " << e.what() << std::endl;
        return 1;
    }
    
    //create images
    unsigned int noSignal = loadEmbeddedTexture(nosignal_jpg, nosignal_jpg_len);

    //create ros nodes
    auto saveConfigNode = std::make_shared<SaveConfigPublisher>();
    auto pilotInputNode = std::make_shared<PilotInputPublisher>();

    //get configs from ros, then set the names and configs
    std::array<std::vector<std::string>, 2> configRes = getConfigs();
    names = configRes[0];
    configs = configRes[1];

    if (cliOptions.userConfigName.has_value()) {
        UserConfig cliUserConfig;

        if (loadUserConfigByName(
                cliUserConfig,
                *cliOptions.userConfigName,
                names,
                configs
            )) {
            std::string validationError;

            if (validateUserConfig(
                    cliUserConfig,
                    controller,
                    validationError
                )) {
                user_config = cliUserConfig;

                std::cout << "Loaded CLI user config: "
                        << *cliOptions.userConfigName << std::endl;
            } else {
                std::cerr << "Refusing to load CLI user config '"
                        << *cliOptions.userConfigName
                        << "': "
                        << validationError
                        << std::endl;
            }
        }
    }
    // Set the default fast mode settings
    fast_mode_settings.power = 75;
    fast_mode_settings.surge = 75;
    fast_mode_settings.sway = 50;
    fast_mode_settings.heave = 75;
    fast_mode_settings.roll = 0;
    fast_mode_settings.yaw = 30;

    // Load the bluestar config
    for (size_t i = 0; i < names.size(); i++) {
        if (names[i] == "bluestar_config")
        {
            json configData = json::parse(configs[i]);
            if (!configData["thruster_acceleration"].is_null()) bluestar_config.thruster_acceleration = configData["thruster_acceleration"].get<float>();
            if (!configData["thruster_stronger_side_attenuation_constant"].is_null()) bluestar_config.thruster_stronger_side_attenuation_constant = configData["thruster_stronger_side_attenuation_constant"].get<float>();
            for (size_t i = 0; i < std::size(bluestar_config.thruster_map); i++){
                if (!configData["thruster_map"][i].is_null()) std::strncpy(bluestar_config.thruster_map[i], std::to_string(configData["thruster_map"][i].get<int>()).c_str(), sizeof(bluestar_config.thruster_map[i]));
                if (!configData["reverse_thrusters"][i].is_null()) bluestar_config.reverse_thrusters[i] = configData["reverse_thrusters"][i].get<bool>();
                if (!configData["stronger_side_positive"][i].is_null()) bluestar_config.stronger_side_positive[i] = configData["stronger_side_positive"][i].get<bool>();
            }
            for (size_t i = 0; i < std::size(bluestar_config.servo_1_preset_angles); i++){
                if (!configData["servo_1_preset_angles"][i].is_null()) bluestar_config.servo_1_preset_angles[i] = configData["servo_1_preset_angles"][i].get<int>();
            }
            for (size_t i = 0; i < std::size(bluestar_config.servo_2_preset_angles); i++){
                if (!configData["servo_2_preset_angles"][i].is_null()) bluestar_config.servo_2_preset_angles[i] = configData["servo_2_preset_angles"][i].get<int>();
            }

            if (!configData["cam1ip"].is_null()) std::snprintf(bluestar_config.cam1ip, sizeof(bluestar_config.cam1ip), "%s",configData["cam1ip"].get<std::string>().c_str());
            if (!configData["cam2ip"].is_null()) std::snprintf(bluestar_config.cam2ip, sizeof(bluestar_config.cam2ip), "%s",configData["cam2ip"].get<std::string>().c_str());
            if (!configData["cam3ip"].is_null()) std::snprintf(bluestar_config.cam3ip, sizeof(bluestar_config.cam3ip), "%s",configData["cam3ip"].get<std::string>().c_str());
            if (!configData["cam4ip"].is_null()) std::snprintf(bluestar_config.cam4ip, sizeof(bluestar_config.cam4ip), "%s",configData["cam4ip"].get<std::string>().c_str());

            if (!configData["cam1_video_caps"].is_null()) std::snprintf(bluestar_config.cam1_video_caps, sizeof(bluestar_config.cam1_video_caps), "%s",configData["cam1_video_caps"].get<std::string>().c_str());
            if (!configData["cam1_audio_caps"].is_null()) std::snprintf(bluestar_config.cam1_audio_caps, sizeof(bluestar_config.cam1_audio_caps), "%s",configData["cam1_audio_caps"].get<std::string>().c_str());

            if (!configData["cam2_video_caps"].is_null()) std::snprintf(bluestar_config.cam2_video_caps, sizeof(bluestar_config.cam2_video_caps), "%s",configData["cam2_video_caps"].get<std::string>().c_str());
            if (!configData["cam2_audio_caps"].is_null()) std::snprintf(bluestar_config.cam2_audio_caps, sizeof(bluestar_config.cam2_audio_caps), "%s",configData["cam2_audio_caps"].get<std::string>().c_str());

            if (!configData["cam3_video_caps"].is_null()) std::snprintf(bluestar_config.cam3_video_caps, sizeof(bluestar_config.cam3_video_caps), "%s",configData["cam3_video_caps"].get<std::string>().c_str());
            if (!configData["cam3_audio_caps"].is_null()) std::snprintf(bluestar_config.cam3_audio_caps, sizeof(bluestar_config.cam3_audio_caps), "%s",configData["cam3_audio_caps"].get<std::string>().c_str());

            if (!configData["cam4_video_caps"].is_null()) std::snprintf(bluestar_config.cam4_video_caps, sizeof(bluestar_config.cam4_video_caps), "%s",configData["cam4_video_caps"].get<std::string>().c_str());
            if (!configData["cam4_audio_caps"].is_null()) std::snprintf(bluestar_config.cam4_audio_caps, sizeof(bluestar_config.cam4_audio_caps), "%s",configData["cam4_audio_caps"].get<std::string>().c_str());

            break;
        }
    }

    Camera cam1(bluestar_config.cam1ip, bluestar_config.cam1_video_caps, bluestar_config.cam1_audio_caps, noSignal, 1);
    Camera cam2(bluestar_config.cam2ip, bluestar_config.cam2_video_caps, bluestar_config.cam2_audio_caps, noSignal, 2);
    Camera cam3(bluestar_config.cam3ip, bluestar_config.cam3_video_caps, bluestar_config.cam3_audio_caps, noSignal, 3);
    Camera cam4(bluestar_config.cam4ip, bluestar_config.cam4_video_caps, bluestar_config.cam4_audio_caps, noSignal, 4);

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

    cam1.start();
    cam2.start();
    cam3.start();
    cam4.start();

    int Servo1Angle = 127;
    int Servo2Angle = 127;
    int Servo3Angle = 127;
    int Servo4Angle = 127;

    int LED1Brightness = 0;
    int LED2Brightness = 0;

    // Uncomment these to keep the DC motors at a speed w/o holding the button
    // int dc_motor_1 = 0;
    // int dc_motor_2 = 0;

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

            if (event.type == SDL_EVENT_GAMEPAD_ADDED) {
                if (!hasController(controller)) {
                    openFirstController(controller);
                }
            }

            if (event.type == SDL_EVENT_GAMEPAD_REMOVED) {
                if (event.gdevice.which == controller.instanceId) {
                    std::cout << "Controller disconnected" << std::endl;
                    closeController(controller);
                }
            }
        }

        if (controller.gamepad && !SDL_GamepadConnected(controller.gamepad)) {
            closeController(controller);
        }

        if (SDL_GetWindowFlags(window) & SDL_WINDOW_MINIMIZED) {
            SDL_Delay(10);
            continue;
        }

        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplSDL3_NewFrame();
        ImGui::NewFrame();

        int surge = 0;
        int sway = 0;
        int heave = 0;
        int roll = 0;
        int yaw = 0;
        int dc_motor_1 = 0;
        int dc_motor_2 = 0;
        bool LED_1_brighten_pressed = false;
        bool LED_2_brighten_pressed = false;
        bool LED_1_dim_pressed = false;
        bool LED_2_dim_pressed = false;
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
        bool Servo_1_CW_Pressed = false;
        bool Servo_1_CCW_Pressed = false;
        bool Servo_2_CW_Pressed = false;
        bool Servo_2_CCW_Pressed = false;
        bool Servo_3_CW_Pressed = false;
        bool Servo_3_CCW_Pressed = false;
        bool Servo_4_CW_Pressed = false;
        bool Servo_4_CCW_Pressed = false;
        bool fast_mode_toggle_pressed = false;
        bool fast_mode_hold_pressed = false;    
        bool invert_controls_toggle = false;
        bool thrusterMacro1_Pressed = false;
        bool thrusterMacro2_Pressed = false;
        bool thrusterMacro3_Pressed = false;
        bool thrusterMacro4_Pressed = false;

        //top menu bar
        if (ImGui::BeginMainMenuBar()) {
            if (ImGui::BeginMenu("Cameras")) {
                if (ImGui::MenuItem("Open Camera Window")) {
                    showCameraWindow = true;
                }
                ImGui::EndMenu();
            }
            if (ImGui::BeginMenu("Config")) {
                if (ImGui::MenuItem("Open Config Editor")) {
                    showConfigWindow = true;
                }
                if (ImGui::BeginMenu("Load UserConfig")) {
                    for (size_t i = 0; i < names.size(); i++) {
                        if (names[i] == "bluestar_config")
                        {
                            continue;
                        }
                        if (ImGui::MenuItem(names[i].c_str())) {
                            loadUserConfigFromJson(user_config, names[i], configs[i]);
                            updateScreenshotCrop();
                        }
                    }
                    ImGui::EndMenu();
                }
                ImGui::EndMenu();                
            }
            if (ImGui::BeginMenu("Pilot")) {
                if (ImGui::MenuItem("Open Piloting Menu")) {
                    showPilotWindow = true;
                }
                ImGui::EndMenu();
            }

            ImGui::SameLine();
            ImGui::PushStyleColor(ImGuiCol_Text, fast_mode ? ImVec4(0.0f, 1.0f, 0.0f, 1.0f) : ImVec4(0.5f, 0.5f, 0.7f, 1.0f));
            ImGui::Text(fast_mode ? " FAST MODE ON" : "FAST MODE OFF");
            ImGui::PopStyleColor();

            ImGui::SameLine();
            ImGui::PushStyleColor(ImGuiCol_Text, invert_controls ? ImVec4(0.0f, 1.0f, 0.0f, 1.0f) : ImVec4(0.5f, 0.5f, 0.7f, 1.0f));
            ImGui::Text(invert_controls ?  "INVERT CONTROLS ON" : "INVERT CONTROLS OFF");
            ImGui::PopStyleColor();

            ImGui::SameLine();
            ImGui::Checkbox("Keyboard Mode", &keyboard_mode);

            ImGui::SameLine();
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
            
            // Servo debug
            // ImGui::SameLine();
            // ImGui::Text("Servo 1: %.1d", Servo1Angle);
            // ImGui::SameLine();
            // ImGui::Text("Servo 2: %.1d", Servo2Angle);
            // ImGui::SameLine();
            // ImGui::Text("Servo 3: %.1d", Servo3Angle);
            // ImGui::SameLine();
            // ImGui::Text("Servo 4: %.1d", Servo4Angle);
            
            // LED debug
            // ImGui::SameLine();
            // ImGui::Text("LED 1: %.1d", LED1Brightness);
            // ImGui::SameLine();
            // ImGui::Text("LED 2: %.1d", LED2Brightness);
            // ImGui::SameLine();

            //fps counter
            ImGui::SameLine(ImGui::GetWindowWidth() - 100);
            ImGui::Text("FPS: %.1f", ImGui::GetIO().Framerate);

            ImGui::EndMainMenuBar();
        }

        //control loop
        const bool* keys = SDL_GetKeyboardState(nullptr);
        
        if (hasController(controller) || keyboard_mode)
        {
            if (keyboard_mode) {
                // Keyboard input handling
                if (keys[SDL_SCANCODE_W]) surge += 100;
                if (keys[SDL_SCANCODE_S]) surge -= 100;
                if (keys[SDL_SCANCODE_A]) sway -= 100;
                if (keys[SDL_SCANCODE_D]) sway += 100;
                if (keys[SDL_SCANCODE_Q]) yaw -= 100;
                if (keys[SDL_SCANCODE_E]) yaw += 100;
                if (keys[SDL_SCANCODE_R]) roll += 100;
                if (keys[SDL_SCANCODE_G]) roll -= 100;
                if (keys[SDL_SCANCODE_R]) heave += 100;
                if (keys[SDL_SCANCODE_F]) heave -= 100;
                if (keys[SDL_SCANCODE_Z]) LED_1_brighten_pressed = true;
                if (keys[SDL_SCANCODE_X]) LED_1_dim_pressed = true;
                if (keys[SDL_SCANCODE_J]) LED_2_brighten_pressed = true;
                if (keys[SDL_SCANCODE_K]) LED_2_dim_pressed = true;
                if (keys[SDL_SCANCODE_RIGHT]) Servo_1_CW_Pressed = true;
                if (keys[SDL_SCANCODE_LEFT]) Servo_1_CCW_Pressed = true;
                if (keys[SDL_SCANCODE_PAGEUP]) Servo_2_CW_Pressed = true;
                if (keys[SDL_SCANCODE_PAGEDOWN]) Servo_2_CCW_Pressed = true;
                if (keys[SDL_SCANCODE_UP])  Servo_3_CW_Pressed = true;
                if (keys[SDL_SCANCODE_DOWN]) Servo_3_CCW_Pressed = true;
                if (keys[SDL_SCANCODE_HOME]) Servo_4_CW_Pressed = true;
                if (keys[SDL_SCANCODE_END]) Servo_4_CCW_Pressed = true;
                if (keys[SDL_SCANCODE_I]) flipCam1VerticallyButtonPressed = true;
                if (keys[SDL_SCANCODE_O]) flipCam2VerticallyButtonPressed = true;
                if (keys[SDL_SCANCODE_P]) flipCam3VerticallyButtonPressed = true;
                if (keys[SDL_SCANCODE_LEFTBRACKET]) flipCam4VerticallyButtonPressed = true;
                if (keys[SDL_SCANCODE_B]) flipCam1HorizontallyButtonPressed = true;
                if (keys[SDL_SCANCODE_N]) flipCam2HorizontallyButtonPressed = true;
                if (keys[SDL_SCANCODE_M]) flipCam3HorizontallyButtonPressed = true;
                if (keys[SDL_SCANCODE_COMMA]) flipCam4HorizontallyButtonPressed = true;
                if (keys[SDL_SCANCODE_SPACE]) invert_controls_toggle = true;
                if (keys[SDL_SCANCODE_5]) {
                    Servo1Angle = bluestar_config.servo_1_preset_angles[0]; 
                    Servo2Angle = bluestar_config.servo_2_preset_angles[0];
                }
                if (keys[SDL_SCANCODE_6]) {
                    Servo1Angle = bluestar_config.servo_1_preset_angles[1]; 
                    Servo2Angle = bluestar_config.servo_2_preset_angles[1];
                }
                if (keys[SDL_SCANCODE_7]) {
                    Servo1Angle = bluestar_config.servo_1_preset_angles[2]; 
                    Servo2Angle = bluestar_config.servo_2_preset_angles[2];
                }
                if (keys[SDL_SCANCODE_F1]) dc_motor_1 = 127;
                if (keys[SDL_SCANCODE_F2]) dc_motor_1 = 255;
                if (keys[SDL_SCANCODE_F3]) dc_motor_2 = 127;
                if (keys[SDL_SCANCODE_F4]) dc_motor_2 = 255;
            }

            if (hasController(controller)) {
                ensureUserConfigActionSizes(user_config, controller.gamepad);

                for (int i = 0; i < SDL_GAMEPAD_BUTTON_COUNT; ++i) {
                    const auto button = static_cast<SDL_GamepadButton>(i);

                    if (!SDL_GamepadHasButton(controller.gamepad, button)) {
                        continue;
                    }

                    if (!SDL_GetGamepadButton(controller.gamepad, button)) {
                        continue;
                    }

                    switch (user_config.buttonActions[i]) {
                        case ButtonAction::SURGE_BACKWARD:
                            surge -= 100;
                            break;
                        case ButtonAction::SURGE_FORWARD:
                            surge += 100;
                            break;
                        case ButtonAction::SWAY_LEFT:
                            sway -= 100;
                            break;
                        case ButtonAction::SWAY_RIGHT:
                            sway += 100;
                            break;
                        case ButtonAction::HEAVE_DOWN:
                            heave -= 100;
                            break;
                        case ButtonAction::HEAVE_UP:
                            heave += 100;
                            break;
                        case ButtonAction::YAW_LEFT:
                            yaw -= 100;
                            break;
                        case ButtonAction::YAW_RIGHT:
                            yaw += 100;
                            break;
                        case ButtonAction::ROLL_CW:
                            roll += 100;
                            break;
                        case ButtonAction::ROLL_CCW:
                            roll -= 100;
                            break;
                        case ButtonAction::BRIGHTEN_LED_1:
                            LED_1_brighten_pressed = true;
                            break;
                        case ButtonAction::DIM_LED_1:
                            LED_1_dim_pressed = true;
                            break;
                        case ButtonAction::BRIGHTEN_LED_2:
                            LED_2_brighten_pressed = true;
                            break;
                        case ButtonAction::DIM_LED_2:
                            LED_2_dim_pressed = true;
                            break;
                        case ButtonAction::SERVO_1_CW:
                            Servo_1_CW_Pressed = true;
                            break;
                        case ButtonAction::SERVO_1_CCW:
                            Servo_1_CCW_Pressed = true;
                            break;
                        case ButtonAction::SERVO_2_CW:
                            Servo_2_CW_Pressed = true;
                            break;
                        case ButtonAction::SERVO_2_CCW:
                            Servo_2_CCW_Pressed = true;
                            break;
                        case ButtonAction::SERVO_3_CW:
                            Servo_3_CW_Pressed = true;
                            break;
                        case ButtonAction::SERVO_3_CCW:
                            Servo_3_CCW_Pressed = true;
                            break;
                        case ButtonAction::SERVO_4_CW:
                            Servo_4_CW_Pressed = true;
                            break;
                        case ButtonAction::SERVO_4_CCW:
                            Servo_4_CCW_Pressed = true;
                            break;
                        case ButtonAction::DC_MOTOR_1_CW:
                            dc_motor_1 = 127;
                            break;
                        case ButtonAction::DC_MOTOR_1_CCW:
                            dc_motor_1 = 255;
                            break;
                        case ButtonAction::DC_MOTOR_2_CW:
                            dc_motor_2 = 127;
                            break;
                        case ButtonAction::DC_MOTOR_2_CCW:
                            dc_motor_2 = 255;
                            break;
                        case ButtonAction::CONFIGURATION_MODE:
                            configuration_mode = !configuration_mode;
                            break;
                        case ButtonAction::FLIP_CAMERA_1_VERTICALLY:
                            flipCam1VerticallyButtonPressed = true;
                            break;
                        case ButtonAction::FLIP_CAMERA_2_VERTICALLY:
                            flipCam2VerticallyButtonPressed = true;
                            break;
                        case ButtonAction::FLIP_CAMERA_3_VERTICALLY:
                            flipCam3VerticallyButtonPressed = true;
                            break;
                        case ButtonAction::FLIP_CAMERA_4_VERTICALLY:
                            flipCam4VerticallyButtonPressed = true;
                            break;
                        case ButtonAction::FLIP_CAMERA_1_HORIZONTALLY:
                            flipCam1HorizontallyButtonPressed = true;
                            break;
                        case ButtonAction::FLIP_CAMERA_2_HORIZONTALLY:
                            flipCam2HorizontallyButtonPressed = true;
                            break;
                        case ButtonAction::FLIP_CAMERA_3_HORIZONTALLY:
                            flipCam3HorizontallyButtonPressed = true;
                            break;
                        case ButtonAction::FLIP_CAMERA_4_HORIZONTALLY:
                            flipCam4HorizontallyButtonPressed = true;
                            break;
                        case ButtonAction::CAMERA_1_SCREENSHOT:
                            cam1ScreenshotButtonPressed = true;
                            break;
                        case ButtonAction::CAMERA_2_SCREENSHOT:
                            cam2ScreenshotButtonPressed = true;
                            break;
                        case ButtonAction::CAMERA_3_SCREENSHOT:
                            cam3ScreenshotButtonPressed = true;
                            break;
                        case ButtonAction::CAMERA_4_SCREENSHOT:
                            cam4ScreenshotButtonPressed = true;
                            break;
                        case ButtonAction::FAST_MODE_HOLD:
                            fast_mode_hold_pressed = true;
                            break;
                        case ButtonAction::FAST_MODE_TOGGLE:
                            fast_mode_toggle_pressed = true;
                            break;
                        case ButtonAction::USE_SERVO_ANGLE_PRESET_1:
                            Servo1Angle = bluestar_config.servo_1_preset_angles[0];
                            Servo2Angle = bluestar_config.servo_2_preset_angles[0];
                            break;
                        case ButtonAction::USE_SERVO_ANGLE_PRESET_2:
                            Servo1Angle = bluestar_config.servo_1_preset_angles[1];
                            Servo2Angle = bluestar_config.servo_2_preset_angles[1];
                            break;
                        case ButtonAction::USE_SERVO_ANGLE_PRESET_3:
                            Servo1Angle = bluestar_config.servo_1_preset_angles[2];
                            Servo2Angle = bluestar_config.servo_2_preset_angles[2];
                            break;
                        case ButtonAction::INVERT_CONTROLS:
                            invert_controls_toggle = true;
                            break;
                        default:
                            break;
                    }
                }

                for (int i = 0; i < SDL_GAMEPAD_AXIS_COUNT; ++i) {
                    if (i >= static_cast<int>(user_config.axisActions.size())) {
                        continue;
                    }

                    const auto axis = static_cast<SDL_GamepadAxis>(i);

                    if (!SDL_GamepadHasAxis(controller.gamepad, axis)) {
                        continue;
                    }

                    const float axisValue =
                        getJoystickAxisNormalized(controller.gamepad, axis);

                    if (std::abs(axisValue) <= user_config.deadzone) {
                        continue;
                    }

                    switch (user_config.axisActions[i]) {
                        case AxisAction::SURGE:
                            if (surge == 0) surge = -static_cast<int>(axisValue * 100);
                            break;
                        case AxisAction::SWAY:
                            if (sway == 0) sway = -static_cast<int>(axisValue * 100);
                            break;
                        case AxisAction::YAW:
                            if (yaw == 0) yaw = -static_cast<int>(axisValue * 100);
                            break;
                        case AxisAction::ROLL:
                            if (roll == 0) roll = -static_cast<int>(axisValue * 100);
                            break;
                        case AxisAction::HEAVE:
                            if (heave == 0) heave = -static_cast<int>(axisValue * 100);
                            break;
                        default:
                            break;
                    }
                }

                const int touchpadAxisCount = SDL_GetNumGamepadTouchpads(controller.gamepad) * 2;
                for (int i = 0; i < touchpadAxisCount; ++i) {
                    if (i >= static_cast<int>(user_config.touchpadAxisActions.size())) {
                        continue;
                    }

                    bool fingerDown = false;
                    const float axisValue =getTouchpadVirtualAxisValue(controller.gamepad, i, fingerDown);

                    if (!fingerDown) {
                        continue;
                    }

                    if (std::abs(axisValue) <= user_config.deadzone) {
                        continue;
                    }

                    switch (user_config.touchpadAxisActions[i]) {
                        case AxisAction::SURGE:
                            if (surge == 0) surge = -static_cast<int>(axisValue * 100);
                            break;
                        case AxisAction::SWAY:
                            if (sway == 0) sway = -static_cast<int>(axisValue * 100);
                            break;
                        case AxisAction::YAW:
                            if (yaw == 0) yaw = -static_cast<int>(axisValue * 100);
                            break;
                        case AxisAction::ROLL:
                            if (roll == 0) roll = -static_cast<int>(axisValue * 100);
                            break;
                        case AxisAction::HEAVE:
                            if (heave == 0) heave = -static_cast<int>(axisValue * 100);
                            break;
                        default:
                            break;
                    }
                }
            }
        }

        //co-pilot controls window
        if (showPilotWindow) {
            ImGui::Begin("Co-Pilot Window", &showPilotWindow);
            
            ImGui::SliderInt("Power", &power.power, 0, 100);
            ImGui::SliderInt("Surge", &power.surge, 0, 100);
            ImGui::SliderInt("Sway", &power.sway, 0, 100);
            ImGui::SliderInt("Heave", &power.heave, 0, 100);
            ImGui::SliderInt("Roll", &power.roll, 0, 100);
            ImGui::SliderInt("Yaw", &power.yaw, 0, 100);

            ImGui::SeparatorText("Keybinds");
            ImGui::Text("1 / KP 1 - Set all to 0%%");
            ImGui::Text("2 / KP 2 - Set all to 50%%");
            ImGui::Text("3 / KP 3 - Set all to 0%%, set Heave and Power to 100%%");
            ImGui::Text("4 ? KP 0 - Set all to 50%%, Heave to 75%% and Yaw to 30%%");
            ImGui::Text("V (Toggle) - Fast mode");
            ImGui::Text("Escape - Reset ESCs");

            if (keys[SDL_SCANCODE_1]) thrusterMacro1_Pressed = true;
            if (keys[SDL_SCANCODE_2]) thrusterMacro2_Pressed = true;
            if (keys[SDL_SCANCODE_3]) thrusterMacro3_Pressed = true;
            if (keys[SDL_SCANCODE_4]) thrusterMacro4_Pressed = true;

            if (keys[SDL_SCANCODE_KP_1]) thrusterMacro1_Pressed = true;
            if (keys[SDL_SCANCODE_KP_2]) thrusterMacro2_Pressed = true;
            if (keys[SDL_SCANCODE_KP_3]) thrusterMacro3_Pressed = true;
            if (keys[SDL_SCANCODE_KP_4]) thrusterMacro4_Pressed = true;

            if (keys[SDL_SCANCODE_ESCAPE]) power.power = 0;
            if (keys[SDL_SCANCODE_V]) fast_mode_toggle_pressed = true;

            ImGui::SeparatorText("Fast Mode Adjustment");
            ImGui::SliderInt("Fast Mode Power", &fast_mode_settings.power, 0, 100);
            ImGui::SliderInt("Fast Mode Surge", &fast_mode_settings.surge, 0, 100);
            ImGui::SliderInt("Fast Mode Sway", &fast_mode_settings.sway, 0, 100);
            ImGui::SliderInt("Fast Mode Heave", &fast_mode_settings.heave, 0, 100);
            ImGui::SliderInt("Fast Mode Roll", &fast_mode_settings.roll, 0, 100);
            ImGui::SliderInt("Fast Mode Yaw", &fast_mode_settings.yaw, 0, 100);

            ImGui::End();
        }
                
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
            if (!cam1ScreenshotButtonPressedLatch) if (!cam1.screenshot()) RCLCPP_ERROR(rclcpp::get_logger("main"), "Failed to take screenshot for Cam1");;
            cam1ScreenshotButtonPressedLatch = true;
        } else {
            cam1ScreenshotButtonPressedLatch = false;
        }

        if (cam2ScreenshotButtonPressed) {
            if (!cam2ScreenshotButtonPressedLatch) if (!cam2.screenshot()) RCLCPP_ERROR(rclcpp::get_logger("main"), "Failed to take screenshot for Cam2");;
            cam2ScreenshotButtonPressedLatch = true;
        } else {
            cam2ScreenshotButtonPressedLatch = false;
        }

        if (cam3ScreenshotButtonPressed) {
            if (!cam3ScreenshotButtonPressedLatch) if (!cam3.screenshot()) RCLCPP_ERROR(rclcpp::get_logger("main"), "Failed to take screenshot for Cam3");;
            cam3ScreenshotButtonPressedLatch = true;
        } else {
            cam3ScreenshotButtonPressedLatch = false;
        }

        if (cam4ScreenshotButtonPressed) {
            if (!cam4ScreenshotButtonPressedLatch) if (!cam4.screenshot()) RCLCPP_ERROR(rclcpp::get_logger("main"), "Failed to take screenshot for Cam4");;
            cam4ScreenshotButtonPressedLatch = true;
        } else {
            cam4ScreenshotButtonPressedLatch = false;
        }

        if (thrusterMacro1_Pressed) {
            if (!thruster_macro_latch_1) {
                thruster_macro_latch_1 = true;
                power.power = 0;
                power.surge = 0;
                power.sway = 0;
                power.heave = 0;
                power.roll = 0;
                power.yaw = 0;
            }
        } else {
            thruster_macro_latch_1 = false;
        }

        if (thrusterMacro2_Pressed) {
            if (!thruster_macro_latch_2) {
                thruster_macro_latch_2 = true;
                power.power = 50;
                power.surge = 50;
                power.sway = 50;
                power.heave = 50;
                power.roll = 50;
                power.yaw = 50;
            }
        } else {
            thruster_macro_latch_2 = false;
        }

        if (thrusterMacro3_Pressed) {
            if (!thruster_macro_latch_3) {
                thruster_macro_latch_3 = true;
                power.power = 100;
                power.surge = 0;
                power.sway = 0;
                power.heave = 100;
                power.roll = 0;
                power.yaw = 0;
            }
        } else {
            thruster_macro_latch_3 = false;
        }

        if (thrusterMacro4_Pressed) {
            if (!thruster_macro_latch_4) {
                thruster_macro_latch_4 = true;
                power.power = 50;
                power.surge = 50;
                power.sway = 50;
                power.heave = 75;
                power.roll = 50;
                power.yaw = 30;
            }
        } else {
            thruster_macro_latch_4 = false;
        }

        // These have to be pointers, for anyone looking at this in the future, i spent so many commits trying to figure out why i couldnt change the values, it looked like a 2010s minecraft letsplay series. -PC
        bool* servo_latches_cw[]  = {&servo_1_cw_latch,  &servo_2_cw_latch,  &servo_3_cw_latch,  &servo_4_cw_latch};
        bool* servo_latches_ccw[] = {&servo_1_ccw_latch, &servo_2_ccw_latch, &servo_3_ccw_latch, &servo_4_ccw_latch};
        int*  servo_angle_val[]   = {&Servo1Angle, &Servo2Angle, &Servo3Angle, &Servo4Angle};
        bool  servo_cw_state[]    = {Servo_1_CW_Pressed,  Servo_2_CW_Pressed,  Servo_3_CW_Pressed,  Servo_4_CW_Pressed};
        bool  servo_ccw_state[]   = {Servo_1_CCW_Pressed, Servo_2_CCW_Pressed, Servo_3_CCW_Pressed, Servo_4_CCW_Pressed};

        for (int i = 0; i < 4; i++) {
            if (servo_cw_state[i]) {
                if (!*servo_latches_cw[i]) {
                    *servo_angle_val[i] = (*servo_angle_val[i] + SERVO_FREQ_INCREMENT > 255) ? 255 : *servo_angle_val[i] + SERVO_FREQ_INCREMENT;
                    *servo_latches_cw[i] = true;
                }
            } else {
                *servo_latches_cw[i] = false;
            }

            if (servo_ccw_state[i]) {
                if (!*servo_latches_ccw[i]) {
                    *servo_angle_val[i] = (*servo_angle_val[i] < SERVO_FREQ_INCREMENT) ? 0 : *servo_angle_val[i] - SERVO_FREQ_INCREMENT;
                    *servo_latches_ccw[i] = true;
                }
            } else {
                *servo_latches_ccw[i] = false;
            }
        }

        bool* led_latch_bri[]  = {&brighten_led_latch_1,  &brighten_led_latch_2};
        bool* led_latch_dim[] = {&dim_led_latch_1, &dim_led_latch_2};
        int*  led_brightness_val[]   = {&LED1Brightness, &LED2Brightness};
        bool  led_bri_state[]    = {LED_1_brighten_pressed,  LED_2_brighten_pressed};
        bool  led_dim_state[]   = {LED_1_dim_pressed, LED_2_dim_pressed};

        for (int i = 0; i < 2; i++) {
            if (led_bri_state[i]) {
                if (!*led_latch_bri[i]) {
                    *led_brightness_val[i] = (*led_brightness_val[i] + LED_BRIGHTNESS_INCREMENT > 255) ? 255 : *led_brightness_val[i] + LED_BRIGHTNESS_INCREMENT;
                    *led_latch_bri[i] = true;
                }
            } else {
                *led_latch_bri[i] = false;
            }

            if (led_dim_state[i]) {
                if (!*led_latch_dim[i]) {
                    *led_brightness_val[i] = (*led_brightness_val[i] < LED_BRIGHTNESS_INCREMENT) ? 0 : *led_brightness_val[i] - LED_BRIGHTNESS_INCREMENT;
                    *led_latch_dim[i] = true;
                }
            } else {
                *led_latch_dim[i] = false;
            }
        }

        if (invert_controls_toggle) {
            if (!invert_controls_latch) invert_controls = !invert_controls;
            invert_controls_latch = true;
        } else {
            invert_controls_latch = false;
        }

        if (fast_mode_toggle_pressed) {
            if (!fast_mode_toggle_latch) {
                fast_mode_toggle_state = !fast_mode_toggle_state;
            }

            fast_mode_toggle_latch = true;
        } else {
            fast_mode_toggle_latch = false;
        }

        const bool fast_mode_requested =
            fast_mode_toggle_state || fast_mode_hold_pressed;

        if (fast_mode_requested) {
            if (!fast_mode_latch) {
                previous_power_settings = power;
            }

            fast_mode = true;
            power = fast_mode_settings;
            fast_mode_latch = true;
        } else {
            if (fast_mode_latch) {
                power = previous_power_settings;
            }

            fast_mode = false;
            fast_mode_latch = false;
        }

        if (invert_controls)
        {
            surge = -surge;
            yaw = -yaw;
        }

        //user_config window
        if (showConfigWindow) {
            ImGui::SetNextWindowSize(ImVec2(750, 400), ImGuiCond_FirstUseEver); // Prevents the window from not being resizeable
            ImGui::Begin("Config Editor", &showConfigWindow);
            if (ImGui::BeginTabBar("Config Tabs")) {
                if (ImGui::BeginTabItem("Cameras")) {

                    #if defined(BLUESTAR_CAMERA_BACKEND_WEBRTCBIN)
                        constexpr int cameraColumnCount = 4;
                    #else
                        constexpr int cameraColumnCount = 2;
                    #endif

                    ImGui::Text("URLs must include all elements. (ie http://192.168.137.200:8889/cam/whep)");

                    #if defined(BLUESTAR_CAMERA_BACKEND_WEBRTCBIN)
                        ImGui::Text("Video and audio caps can be left blank if they match defaults. (H264 w/ no audio)");
                    #endif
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

                        ImGui::TableHeadersRow();

                        char* cameraUrls[] = {
                            bluestar_config.cam1ip,
                            bluestar_config.cam2ip,
                            bluestar_config.cam3ip,
                            bluestar_config.cam4ip,
                        };

                        for (size_t cam = 0; cam < 4; ++cam) {
                            ImGui::TableNextRow();

                            ImGui::TableSetColumnIndex(0);
                            ImGui::Text("Camera %zu", cam + 1);

                            ImGui::TableSetColumnIndex(1);
                            ImGui::SetNextItemWidth(-FLT_MIN); // -FLT_MIN Sets it to be as wide as the col
                            ImGui::InputText(
                                (std::string("##camera_url_") + std::to_string(cam)).c_str(),
                                cameraUrls[cam],
                                512);

                            #if defined(BLUESTAR_CAMERA_BACKEND_WEBRTCBIN)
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

                                ImGui::TableSetColumnIndex(2);
                                ImGui::SetNextItemWidth(-FLT_MIN);
                                ImGui::InputText(
                                    (std::string("##camera_video_caps_") + std::to_string(cam)).c_str(),
                                    cameravcap[cam],
                                    1024);

                                ImGui::TableSetColumnIndex(3);
                                ImGui::SetNextItemWidth(-FLT_MIN);
                                ImGui::InputText(
                                    (std::string("##camera_audio_caps_") + std::to_string(cam)).c_str(),
                                    cameraacap[cam],
                                    1024);
                            #endif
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
                if (ImGui::BeginTabItem("BlueStar Config")){
                    if (!(keyboard_mode || hasController(controller)))
                    {
                        ImGui::Text("Connect controller or enable keyboard mode to configure BlueStar");
                    }
                    else
                    {
                        bool configuration_mode_checkbox = configuration_mode;
                        ImGui::Checkbox("Configuration Mode (Toggle to Save)", &configuration_mode_checkbox);
                        if (!configuration_mode_checkbox && configuration_mode)
                        {
                            // The backend uses the negative edge of configuration_mode to load the new config
                            // Thus, on the negative edge of configuration_mode, we should save the new global config
                            saveGlobalConfig(saveConfigNode, bluestar_config);
                        }
                        if (configuration_mode_checkbox) { 
                            if (ImGui::BeginTable("Thrusters", 4, ImGuiTableFlags_Borders |
                                     ImGuiTableFlags_RowBg |
                                     ImGuiTableFlags_Resizable)) {
                                ImGui::TableSetupColumn("Name");
                                ImGui::TableSetupColumn("Index");
                                ImGui::TableSetupColumn("Reverse");
                                ImGui::TableSetupColumn("Stronger Side Positive");
                                ImGui::TableHeadersRow();

                                ImGui::TableNextRow();
                                ImGui::TableSetColumnIndex(0);
                                ImGui::Text("For Star (Forward Right)");
                                ImGui::TableSetColumnIndex(1);
                                ImGui::InputText("##for_star", bluestar_config.thruster_map[0], 64);
                                ImGui::TableSetColumnIndex(2);
                                ImGui::Checkbox("##for_star_rev_thruster", &bluestar_config.reverse_thrusters[0]);
                                ImGui::TableSetColumnIndex(3);
                                ImGui::Checkbox("##for_star_thruster_stronger_size_positive", &bluestar_config.stronger_side_positive[0]);

                                ImGui::TableNextRow();
                                ImGui::TableSetColumnIndex(0);
                                ImGui::Text("For Port (Forward Left)");
                                ImGui::TableSetColumnIndex(1);
                                ImGui::InputText("##for_port", bluestar_config.thruster_map[1], 64);
                                ImGui::TableSetColumnIndex(2);
                                ImGui::Checkbox("##for_port_rev_thruster", &bluestar_config.reverse_thrusters[1]);
                                ImGui::TableSetColumnIndex(3);
                                ImGui::Checkbox("##for_port_thruster_stronger_size_positive", &bluestar_config.stronger_side_positive[1]);
                                
                                ImGui::TableNextRow();
                                ImGui::TableSetColumnIndex(0);
                                ImGui::Text("Aft star (Back Right)");
                                ImGui::TableSetColumnIndex(1);
                                ImGui::InputText("##aft_star", bluestar_config.thruster_map[2], 64);
                                ImGui::TableSetColumnIndex(2);
                                ImGui::Checkbox("##aft_star_rev_thruster", &bluestar_config.reverse_thrusters[2]);
                                ImGui::TableSetColumnIndex(3);
                                ImGui::Checkbox("##aft_star_thruster_stronger_size_positive", &bluestar_config.stronger_side_positive[2]);

                                ImGui::TableNextRow();
                                ImGui::TableSetColumnIndex(0);
                                ImGui::Text("Aft Port (Back Left)");
                                ImGui::TableSetColumnIndex(1);
                                ImGui::InputText("##aft_port", bluestar_config.thruster_map[3], 64);
                                ImGui::TableSetColumnIndex(2);
                                ImGui::Checkbox("##aft_port_rev_thruster", &bluestar_config.reverse_thrusters[3]);
                                ImGui::TableSetColumnIndex(3);
                                ImGui::Checkbox("##aft_port_thruster_stronger_size_positive", &bluestar_config.stronger_side_positive[3]);

                                ImGui::TableNextRow();
                                ImGui::TableSetColumnIndex(0);
                                ImGui::Text("Star Top (Right Top)");
                                ImGui::TableSetColumnIndex(1);
                                ImGui::InputText("##star_top", bluestar_config.thruster_map[4], 64);
                                ImGui::TableSetColumnIndex(2);
                                ImGui::Checkbox("##star_top_rev_thruster", &bluestar_config.reverse_thrusters[4]);
                                ImGui::TableSetColumnIndex(3);
                                ImGui::Checkbox("##star_top_thruster_stronger_size_positive", &bluestar_config.stronger_side_positive[4]);

                                ImGui::TableNextRow();
                                ImGui::TableSetColumnIndex(0);
                                ImGui::Text("Port Top (Left Top)");
                                ImGui::TableSetColumnIndex(1);
                                ImGui::InputText("##Port_top", bluestar_config.thruster_map[5], 64);
                                ImGui::TableSetColumnIndex(2);
                                ImGui::Checkbox("##port_top_rev_thruster", &bluestar_config.reverse_thrusters[5]);
                                ImGui::TableSetColumnIndex(3);
                                ImGui::Checkbox("##port_top_thruster_stronger_size_positive", &bluestar_config.stronger_side_positive[5]);

                                ImGui::EndTable();
                            }
                            
                            ImGui::Text("The thruster acceleration determines how fast thrusters ramp up to the commanded speed");

                            ImGui::Text("Thruster Acceleration");
                            ImGui::SameLine();
                            ImGui::SliderFloat("##thruster_acceleration", &bluestar_config.thruster_acceleration, 0.1f, 1.0f, "%.05f", ImGuiSliderFlags_AlwaysClamp);
                            
                            ImGui::Text("The stronger side attentuation constant attenuates the power of the thruster on a given side");

                            ImGui::Text("Thruster Stronger Side Attenuation Constant");
                            ImGui::SameLine();
                            ImGui::SliderFloat("##thruster_stronger_side_attenuation_constant", &bluestar_config.thruster_stronger_side_attenuation_constant, 0.0f, 2.0f, "%.005f", ImGuiSliderFlags_AlwaysClamp);

                            const char* thrusterNumbers[] = { "0", "1", "2", "3", "4", "5" };
                            static int currentThrusterNumber = 0;
                            ImGui::Text("Configuration Mode Thruster Number");
                            ImGui::SameLine();
                            if (ImGui::Combo("##thruster_number", &currentThrusterNumber, thrusterNumbers, IM_ARRAYSIZE(thrusterNumbers))) {
                                configuration_mode_thruster_number = currentThrusterNumber;
                            }

                            if (ImGui::TreeNode("Modify Preset Servo Angles"))
                            {   
                                if (ImGui::BeginTable("Servo Angle Config Table", 3, ImGuiTableFlags_Borders |
                                        ImGuiTableFlags_RowBg |
                                        ImGuiTableFlags_Resizable)) {
                                    ImGui::TableSetupColumn("Preset");
                                    ImGui::TableSetupColumn("Servo 1");
                                    ImGui::TableSetupColumn("Servo 2");
                                    ImGui::TableHeadersRow();
                                    
                                    auto& s1 = bluestar_config.servo_1_preset_angles;
                                    auto& s2 = bluestar_config.servo_2_preset_angles;

                                    size_t row_count = std::max(s1.size(), s2.size());

                                    for (size_t row = 0; row < row_count; ++row) {
                                        ImGui::TableNextRow();

                                        ImGui::TableSetColumnIndex(0);
                                        ImGui::Text("Preset Angle %ld", row + 1);

                                        ImGui::TableSetColumnIndex(1);
                                        if (row < s1.size()) {
                                            ImGui::SliderInt(
                                                (std::string("##preset_servo_1_angle_") + std::to_string(row + 1)).c_str(),
                                                &bluestar_config.servo_1_preset_angles[row],
                                                0, 255, "%d", ImGuiSliderFlags_AlwaysClamp
                                            );
                                        } else {
                                            ImGui::TextUnformatted("-");
                                        }

                                        ImGui::TableSetColumnIndex(2);
                                        if (row < s2.size()) {
                                            ImGui::SliderInt(
                                                (std::string("##preset_servo_2_angle_") + std::to_string(row + 1)).c_str(),
                                                &bluestar_config.servo_2_preset_angles[row],
                                                0, 255, "%d", ImGuiSliderFlags_AlwaysClamp
                                            );
                                        } else {
                                            ImGui::TextUnformatted("-");
                                        }
                                    }
                                    ImGui::EndTable();

                                }
                                ImGui::TreePop();
                            }
                        }
                        configuration_mode = configuration_mode_checkbox;
                    }
                    ImGui::EndTabItem();
                }
                if (ImGui::BeginTabItem("Controls (User)")) {
                    if (keyboard_mode)
                    {
                        ImGui::SeparatorText("Movement");
                        ImGui::Text("W - Surge Forward");
                        ImGui::Text("S - Surge Backward");
                        ImGui::Text("A - Sway Left");
                        ImGui::Text("D - Sway Right");
                        ImGui::Text("Q - Yaw Left");
                        ImGui::Text("E - Yaw Right");
                        ImGui::Text("T - Roll CW");
                        ImGui::Text("G - Roll CCW");
                        ImGui::Text("R - Heave Up");
                        ImGui::Text("F - Heave Down");
                        ImGui::Text("SPACE - Invert Controls (Surge, Sway, Roll)");
                        ImGui::SeparatorText("LEDs");
                        ImGui::Text("Z - Brighten LED 1");
                        ImGui::Text("X - Dim LED 1");
                        ImGui::Text("J - Brighten LED 2");
                        ImGui::Text("K - Dim LED 2");
                        ImGui::SeparatorText("DC Motors");
                        ImGui::Text("F1 - DC Motor 1 CW");
                        ImGui::Text("F2 - DC Motor 1 CCW");
                        ImGui::Text("F3 - DC Motor 2 CW");
                        ImGui::Text("F4 - DC Motor 2 CCW");
                        ImGui::SeparatorText("Servos");
                        ImGui::Text("Right Arrow - Turn Servo 1 Clockwise");
                        ImGui::Text("Left Arrow - Turn Servo 1 Counter-Clockwise");
                        ImGui::Text("Page Up - Turn Servo 2 Clockwise");
                        ImGui::Text("Page Down - Turn Servo 2 Counter-Clockwise");
                        ImGui::Text("Up Arrow - Turn Servo 3 Clockwise");
                        ImGui::Text("Down Arrow - Turn Servo 3 Counter-Clockwise");
                        ImGui::Text("Home - Turn Servo 4 Clockwise");
                        ImGui::Text("End - Turn Servo 4 Counter-Clockwise");
                        ImGui::Text("5 - Use Servo Preset Angle 1");
                        ImGui::Text("6 - Use Servo Preset Angle 2");
                        ImGui::Text("7 - Use Servo Preset Angle 3");
                        ImGui::SeparatorText("Camera Controls");
                        ImGui::Text("I - Flip Camera 1 Vertically");
                        ImGui::Text("O - Flip Camera 2 Vertically");
                        ImGui::Text("P - Flip Camera 3 Vertically");
                        ImGui::Text("[ - Flip Camera 4 Vertically");
                        ImGui::Text("B - Flip Camera 1 Horizontally");
                        ImGui::Text("N - Flip Camera 2 Horizontally");
                        ImGui::Text("M - Flip Camera 3 Horizontally");
                        ImGui::Text(", - Flip Camera 4 Horizontally");
                    }

                    if (hasController(controller)) {
                        ensureUserConfigActionSizes(user_config, controller.gamepad);
                        const char* joystickName = SDL_GetGamepadName(controller.gamepad);
                        
                        ImGui::Text("Connected Controller: %s", joystickName ? joystickName : "Unknown");
                        ImGui::Text("Controller GUID: %s", currentjoystickGuid(controller).c_str());

                        ImGui::Text("Axis Deadzone");
                        ImGui::SameLine();
                        ImGui::SliderFloat("##deadzone", &user_config.deadzone, 0.f, 1.f);

                        ImGui::SeparatorText("Buttons");

                        for (int i = 0; i < SDL_GAMEPAD_BUTTON_COUNT; ++i) {
                            const auto button = static_cast<SDL_GamepadButton>(i);

                            if (!SDL_GamepadHasButton(controller.gamepad, button)) {
                                continue;
                            }

                            const bool pressed = SDL_GetGamepadButton(controller.gamepad, button);
                            const char* buttonName = SDL_GetGamepadStringForButton(button);

                            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, pressed ? 0.0f : 1.0f, 1.0f, 1.0f));

                            ImGui::Text("%s", buttonName ? buttonName : ("Button " + std::to_string(i)).c_str());
                            ImGui::PopStyleColor();

                            ImGui::SameLine();

                            ImGui::Combo(
                                (std::string("##button") + std::to_string(i)).c_str(),
                                reinterpret_cast<int*>(&user_config.buttonActions[i]),
                                buttonActionLabels,
                                static_cast<int>(ButtonAction::SIZE));
                        }

                        ImGui::SeparatorText("Axes");

                        for (int i = 0; i < SDL_GAMEPAD_AXIS_COUNT; ++i) {
                            const auto axis = static_cast<SDL_GamepadAxis>(i);

                            if (!SDL_GamepadHasAxis(controller.gamepad, axis)) {
                                continue;
                            }

                            const float axisValue = getJoystickAxisNormalized(controller.gamepad, axis);
                            const char* axisName = SDL_GetGamepadStringForAxis(axis);

                            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 1.0f - std::abs(axisValue), 1.0f, 1.0f));
                            ImGui::Text("%s: %.3f", axisName ? axisName : ("Axis " + std::to_string(i)).c_str(), axisValue);
                            ImGui::PopStyleColor();

                            ImGui::SameLine();

                            ImGui::Combo(
                                (std::string("##axis") + std::to_string(i)).c_str(),
                                reinterpret_cast<int*>(&user_config.axisActions[i]),
                                axisActionLabels,
                                static_cast<int>(AxisAction::SIZE));
                        }

                        const int touchpadCount = SDL_GetNumGamepadTouchpads(controller.gamepad);

                        if (touchpadCount > 0) {
                            ImGui::SeparatorText("Touchpad Axes");
                            const int touchpadAxisCount = touchpadCount * 2;

                            for (int i = 0; i < touchpadAxisCount; ++i) {
                                bool fingerDown = false;
                                const float axisValue =getTouchpadVirtualAxisValue(controller.gamepad, i, fingerDown);

                                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(fingerDown ? 0.0f : 0.6f, fingerDown ? 1.0f - std::abs(axisValue) : 0.6f, 1.0f, 1.0f));

                                const std::string label = touchpadAxisLabel(i);

                                ImGui::Text("%s: %.3f%s", label.c_str(), axisValue, fingerDown ? "" : " / no finger");

                                ImGui::PopStyleColor();
                                ImGui::SameLine();

                                ImGui::Combo(
                                    (std::string("##touchpad_axis") + std::to_string(i)).c_str(),
                                    reinterpret_cast<int*>(&user_config.touchpadAxisActions[i]),
                                    axisActionLabels,
                                    static_cast<int>(AxisAction::SIZE));
                            }
                        }

                    } else {
                        ImGui::Text("No Controller Connected.");
                    }
                    ImGui::EndTabItem();
                }
                if (ImGui::BeginTabItem("Save User Config")) {
                    ImGui::Text("User Config Name");
                    ImGui::SameLine(); 
                    ImGui::InputText("##configName", user_config.name, 64);

                    if (ImGui::BeginTable("Windows", 2, ImGuiTableFlags_Borders |
                                ImGuiTableFlags_RowBg |
                                ImGuiTableFlags_Resizable)) {
                        ImGui::TableSetupColumn("Window");
                        ImGui::TableSetupColumn("Show");
                        ImGui::TableHeadersRow();

                        ImGui::TableNextRow();
                        ImGui::TableSetColumnIndex(0);
                        ImGui::Text("Camera Window");
                        ImGui::TableSetColumnIndex(1);
                        ImGui::Checkbox("##config_window_show_camera", &user_config.show_camera_window);

                        ImGui::TableNextRow();
                        ImGui::TableSetColumnIndex(0);
                        ImGui::Text("Co-Pilot Window");
                        ImGui::TableSetColumnIndex(1);
                        ImGui::Checkbox("##config_window_show_co_pilot", &user_config.show_co_pilot_window);
                        
                        ImGui::EndTable();
                    }

                    if (!hasController(controller)) {
                        ImGui::Text("Controller must be connected");
                    } else if (ImGui::Button("Save")) {
                        json configJson;
                        configJson["name"] = user_config.name;

                        const char* controllerName = SDL_GetGamepadName(controller.gamepad);
                        const std::string controllerGuid = currentjoystickGuid(controller);

                        configJson["controller1"] = controllerName ? controllerName : "";
                        configJson["controller1_guid"] = controllerGuid;
                        
                        configJson["show_co_pilot_window"] = user_config.show_co_pilot_window;
                        configJson["show_camera_window"] = user_config.show_camera_window;

                        configJson["deadzone"] = user_config.deadzone;
                        for (size_t i = 0; i < user_config.axisActions.size(); i++) {
                            configJson["mappings"]["0"]["deadzones"][std::to_string(i)] = user_config.deadzone; //for compatability with react gui
                        }
                        for (size_t i = 0; i < user_config.buttonActions.size(); i++) {
                            configJson["mappings"]["0"]["buttons"][i] = buttonActionCodes[static_cast<int>(user_config.buttonActions[i])];
                        }
                        for (size_t i = 0; i < user_config.axisActions.size(); i++) {
                            configJson["mappings"]["0"]["axes"][i] = axisActionCodes[static_cast<int>(user_config.axisActions[i])];
                        }
                        for (size_t i = 0; i < user_config.touchpadAxisActions.size(); i++) {
                            configJson["mappings"]["0"]["touchpad_axes"][i] = axisActionCodes[static_cast<int>(user_config.touchpadAxisActions[i])];
                        }
                        
                        configJson["cam1_enable_crop"] = cam1ScreenshotCropEnabled;
                        configJson["cam2_enable_crop"] = cam2ScreenshotCropEnabled;
                        configJson["cam3_enable_crop"] = cam3ScreenshotCropEnabled;
                        configJson["cam4_enable_crop"] = cam4ScreenshotCropEnabled;

                        saveConfigNode->saveConfig(string(user_config.name), configJson.dump());
                    }
                    ImGui::EndTabItem();
                }

                if (ImGui::BeginTabItem("About GUI")) {
                    ImGui::Text("Eastern Edge");
                    ImGui::Spacing();
                    ImGui::Text("BlueStar GUI");
                    ImGui::Text("MATE ROV 2026");

                    ImGui::Spacing();
                    ImGui::Spacing();

                    ImGui::Text("Camera Backend:");
                    ImGui::SameLine(); 
                    ImGui::TextUnformatted(cameraStreamBackendName());

                    ImGui::Text("OpenGL Version:");
                    ImGui::SameLine(); 
                    ImGui::TextUnformatted((version ? reinterpret_cast<const char*>(version) : "null"));

                    ImGui::Text("OpenGL Renderer:");
                    ImGui::SameLine(); 
                    ImGui::TextUnformatted((renderer ? reinterpret_cast<const char*>(renderer) : "null"));
                    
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
            ImGui::Begin("Camera Window", &showCameraWindow, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoBringToFrontOnFocus);
        
            ImVec2 windowPos = ImGui::GetWindowPos();
            ImVec2 availPos = ImGui::GetContentRegionAvail();

            ImGui::SetCursorPos(ImVec2(windowPos.x+8, windowPos.y+8));
            cam1.render(ImVec2((availPos.x-24)/2, (availPos.y-24)/2));
            ImGui::SetCursorPos(ImVec2((availPos.x-24)/2+16, windowPos.y+8));
            cam2.render(ImVec2((availPos.x-24)/2, (availPos.y-24)/2));
            ImGui::SetCursorPos(ImVec2(windowPos.x+8, (availPos.y-24)/2+35));
            cam3.render(ImVec2((availPos.x-24)/2, (availPos.y-24)/2));
            ImGui::SetCursorPos(ImVec2((availPos.x-24)/2+16, (availPos.y-24)/2+35));
            cam4.render(ImVec2((availPos.x-24)/2, (availPos.y-24)/2));

            ImGui::End();
        }

        // THIS MUST MATCH THE ORDER IN ROS.hpp -PC
        pilotInputNode->sendInput(power, surge, sway, heave, yaw, roll, 
            dc_motor_1, dc_motor_2, LED1Brightness, LED2Brightness, 
            Servo1Angle, Servo2Angle, Servo3Angle, Servo4Angle,
            configuration_mode, configuration_mode_thruster_number);

        int drawableWidth = 0;
        int drawableHeight = 0;
        SDL_GetWindowSizeInPixels(window, &drawableWidth, &drawableHeight);

        glViewport(0, 0, drawableWidth, drawableHeight);
        glClear(GL_COLOR_BUFFER_BIT);

        ImGui::Render();
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

        SDL_GL_SwapWindow(window);
    }

    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();

    cam1.stop();
    cam2.stop();
    cam3.stop();
    cam4.stop();

    closeController(controller);

    SDL_GL_DestroyContext(glContext);
    SDL_DestroyWindow(window);
    SDL_Quit();
    
    return 0;
}

void saveGlobalConfig(std::shared_ptr<SaveConfigPublisher> saveConfigNode, const BlueStarConfig& bluestar_config) {
    json configJson;
    configJson["name"] = "bluestar_config";
    configJson["thruster_acceleration"] = bluestar_config.thruster_acceleration;
    configJson["thruster_stronger_side_attenuation_constant"] = bluestar_config.thruster_stronger_side_attenuation_constant;

    for (size_t i = 0; i < std::size(bluestar_config.thruster_map); i++) {
        configJson["thruster_map"][i] = std::stoi(bluestar_config.thruster_map[i]);
        configJson["reverse_thrusters"][i] = bluestar_config.reverse_thrusters[i];
        configJson["stronger_side_positive"][i] = bluestar_config.stronger_side_positive[i];
    }

    for (size_t i = 0; i < std::size(bluestar_config.servo_1_preset_angles); i++) {
        configJson["servo_1_preset_angles"][i] = bluestar_config.servo_1_preset_angles[i];
    }

    for (size_t i = 0; i < std::size(bluestar_config.servo_2_preset_angles); i++) {
        configJson["servo_2_preset_angles"][i] = bluestar_config.servo_2_preset_angles[i];
    }

    configJson["cam1ip"] = bluestar_config.cam1ip;
    configJson["cam2ip"] = bluestar_config.cam2ip;
    configJson["cam3ip"] = bluestar_config.cam3ip;
    configJson["cam4ip"] = bluestar_config.cam4ip;

    configJson["cam1_video_caps"] = bluestar_config.cam1_video_caps;
    configJson["cam1_audio_caps"] = bluestar_config.cam1_audio_caps;

    configJson["cam2_video_caps"] = bluestar_config.cam2_video_caps;
    configJson["cam2_audio_caps"] = bluestar_config.cam2_audio_caps;

    configJson["cam3_video_caps"] = bluestar_config.cam3_video_caps;
    configJson["cam3_audio_caps"] = bluestar_config.cam3_audio_caps;

    configJson["cam4_video_caps"] = bluestar_config.cam4_video_caps;
    configJson["cam4_audio_caps"] = bluestar_config.cam4_audio_caps;

    saveConfigNode->saveConfig("bluestar_config", configJson.dump());
}