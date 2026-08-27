#ifndef CAMERAS_HPP
#define CAMERAS_HPP

#include <SDL3/SDL.h>
#include "imgui.h"

#include <chrono>
#include <memory>
#include <string>
#include <future>
#include <vector>
#include <deque>
#include <cstdint>

class CameraStream;

class Camera {
public:
    // Where the stream currently stands, for the config UI and the logs.
    enum class Status {
        Idle,        // no URL configured
        InvalidUrl,  // a URL is set, but it is not one we can dial
        Connecting,  // session started, no frame yet
        Live,        // frames arriving
        Reconnecting // waiting out the backoff before the next attempt
    };

    Camera(
        std::string url,
        std::string videoCaps,
        std::string audioCaps,
        ImTextureID fallback,
        int cameraNumber);
    ~Camera();

    void prepare(SDL_GPUCommandBuffer* cmd);

    void start();
    void stop();
    void render(const ImVec2& size);

    // Applies a new endpoint. Connecting is deferred to the next frame, so the
    // caller decides *when* a URL is worth dialling (the config UI only commits
    // once the user leaves the text box).
    void setEndpoint(
        const std::string& url,
        const std::string& videoCaps,
        const std::string& audioCaps);

    Status status() const { return status_; }
    std::string statusText() const;
    const std::string& endpointUrl() const { return desiredUrl; }
    const std::string& endpointVideoCaps() const { return desiredVideoCaps; }
    const std::string& endpointAudioCaps() const { return desiredAudioCaps; }

    void flip_vertically();
    void flip_horizontally();
    bool screenshot();
    void waitForScreenshotWrites();
    void setScreenshotSuffix(const std::string& suffix);
    void setScreenshotDirectory(const std::string& directory);
    void setScreenshotCrop(
        bool enabled,
        float left,
        float right,
        float top,
        float bottom);

private:
    void syncStream();
    void releaseStream();
    void drainTeardowns(bool wait);
    bool saveScreenshot();
    void drainScreenshotWrites(bool wait);
    void drawScreenshotCropOverlay(const ImVec2& imageMin, const ImVec2& imageMax) const;
    void ensureTargets(int width, int height);
    void destroyGpuResources();
    bool readbackRgba(std::vector<uint8_t>& outPixels);

    SDL_GPUTexture* texY_ = nullptr;
    SDL_GPUTexture* texUV_ = nullptr;
    SDL_GPUTexture* rgbaTex_ = nullptr;
    SDL_GPUTransferBuffer* uploadBuf_ = nullptr;
    size_t uploadBufSize_ = 0;

    ImTextureID fallback;
    int cameraNumber = 0;
    std::string label;

    std::unique_ptr<CameraStream> stream;

    // What the user asked for...
    std::string desiredUrl;
    std::string desiredVideoCaps;
    std::string desiredAudioCaps;
    bool desiredUrlValid = false;

    // ...and what the current connection attempt (or retry series) is for.
    std::string appliedUrl;
    std::string appliedVideoCaps;
    std::string appliedAudioCaps;

    bool running = false;
    Status status_ = Status::Idle;

    // Codecs the live session negotiated, for the log line and the config UI.
    std::string activeCodec;

    bool flip_frame_vertically = false;
    bool flip_frame_horizontally = false;
    bool take_screenshot = false;

    std::string screenshotSuffix = "section_0";
    std::string screenshotDirectory;

    SDL_GPUTextureSamplerBinding displayBinding_ = {};

    int frameWidth = 0;
    int frameHeight = 0;

    bool screenshotCropEnabled = false;
    float screenshotCropLeft = 0.0f;
    float screenshotCropRight = 0.0f;
    float screenshotCropTop = 0.0f;
    float screenshotCropBottom = 0.0f;

    bool hasReceivedFrame = false;
    int reconnectAttempts = 0;
    std::chrono::steady_clock::time_point lastFrameTime;
    std::chrono::steady_clock::time_point streamStartTime;
    std::chrono::steady_clock::time_point nextConnectAttempt;
    std::chrono::steady_clock::time_point lastKeyframeRequest;

    // Tearing a dead pipeline down can block (state changes, the WHEP DELETE),
    // so it happens off the render thread.
    std::vector<std::future<void>> streamTeardowns;
    std::vector<std::future<bool>> screenshotWrites;
};

#endif