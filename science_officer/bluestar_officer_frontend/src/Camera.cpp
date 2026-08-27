#include "Camera.hpp"

#include "streaming/CameraStream.hpp"
#include "streaming/CameraStreamFactory.hpp"

#include <tiffio.h>

#include <gst/gst.h>
#include <SDL3/SDL.h>

#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <ctime>
#include <iomanip>
#include <iostream>
#include <mutex>
#include <sstream>
#include <thread>
#include <vector>
#include <future>
#include <algorithm>
#include <cmath>
#include "GpuShared.hpp"

namespace fs = std::filesystem;

namespace {

#ifndef EXIFTAG_LENSMODEL
#define EXIFTAG_LENSMODEL 0xA434
#endif

// How long a fresh session gets to deliver its first frame, and how long a
// running one may stall before the session is considered dead.
constexpr auto kInitialFrameTimeout = std::chrono::seconds(8);
constexpr auto kFrameTimeout = std::chrono::seconds(3);

// Once the transport is up, a missing first frame means we are waiting on the
// sender's next keyframe, not on a broken link. A source with a long GOP can
// take several seconds, and reconnecting restarts that wait rather than
// shortening it, so the session gets considerably longer before being dropped.
constexpr auto kConnectedFirstFrameTimeout = std::chrono::seconds(25);

// A short stall is usually lost packets, not a dead link. Ask the sender for a
// keyframe first; only escalate to a full reconnect if that does not help.
constexpr auto kKeyframeStallTimeout = std::chrono::milliseconds(900);
constexpr auto kKeyframeRequestInterval = std::chrono::milliseconds(750);

// A negotiated session that has not produced a frame yet is usually waiting for
// the sender's next IDR; ask for one instead of sitting through the wait.
constexpr auto kFirstFrameKeyframeDelay = std::chrono::milliseconds(1500);

// Reconnect backoff. A camera that is switched off should not be dialled four
// times a second for the rest of the dive.
constexpr auto kReconnectBackoffMin = std::chrono::milliseconds(1000);
constexpr auto kReconnectBackoffMax = std::chrono::seconds(15);

// How long the last decoded frame stays on screen before the no-signal image
// takes over.
constexpr auto kStaleFrameTimeout = std::chrono::milliseconds(3000);

std::string trimWhitespace(const std::string& value) {
    const size_t first = value.find_first_not_of(" \t\r\n");

    if (first == std::string::npos) {
        return {};
    }

    const size_t last = value.find_last_not_of(" \t\r\n");
    return value.substr(first, last - first + 1);
}

// The WHEP backends speak HTTP; anything else is a typo, and dialling it just
// produces a stream of curl errors. Catching it here lets the UI say so.
bool isSupportedStreamUrl(const std::string& url) {
    static constexpr const char* kSchemes[] = {"http://", "https://"};

    for (const char* scheme : kSchemes) {
        const size_t schemeLen = std::strlen(scheme);

        if (url.size() <= schemeLen || url.compare(0, schemeLen, scheme) != 0) {
            continue;
        }

        const std::string rest = url.substr(schemeLen);
        const size_t hostEnd = rest.find_first_of("/?#");
        const std::string host = rest.substr(0, hostEnd);

        return !host.empty() &&
               host.find_first_of(" \t") == std::string::npos;
    }

    return false;
}

std::chrono::milliseconds reconnectDelay(int attempts) {
    auto delay = kReconnectBackoffMin;

    for (int i = 1; i < attempts && delay < kReconnectBackoffMax; ++i) {
        delay *= 2;
    }

    return std::min<std::chrono::milliseconds>(delay, kReconnectBackoffMax);
}

std::mutex gGstMutex;
int gGstUsers = 0;
GMainContext* gGstContext = nullptr;
GMainLoop* gMainLoop = nullptr;
std::thread gMainLoopThread;

void acquireGst() {
    std::lock_guard<std::mutex> lock(gGstMutex);

    if (gGstUsers++ != 0) {
        return;
    }

    gst_init(nullptr, nullptr);

    gGstContext = g_main_context_new();
    gMainLoop = g_main_loop_new(gGstContext, FALSE);

    gMainLoopThread = std::thread([] {
        g_main_context_push_thread_default(gGstContext);
        g_main_loop_run(gMainLoop);
        g_main_context_pop_thread_default(gGstContext);
    });
}

void releaseGst() {
    std::lock_guard<std::mutex> lock(gGstMutex);

    if (--gGstUsers != 0) {
        return;
    }

    if (gMainLoop) {
        g_main_loop_quit(gMainLoop);
    }

    if (gMainLoopThread.joinable()) {
        gMainLoopThread.join();
    }

    if (gMainLoop) {
        g_main_loop_unref(gMainLoop);
        gMainLoop = nullptr;
    }

    if (gGstContext) {
        g_main_context_unref(gGstContext);
        gGstContext = nullptr;
    }
}


void flipBufferVertically(
    std::vector<uint8_t>& pixels,
    int width,
    int height,
    int channels)
{
    const int stride = width * channels;
    std::vector<uint8_t> row(stride);

    for (int y = 0; y < height / 2; ++y) {
        uint8_t* top = pixels.data() + y * stride;
        uint8_t* bottom = pixels.data() + (height - 1 - y) * stride;

        std::memcpy(row.data(), top, stride);
        std::memcpy(top, bottom, stride);
        std::memcpy(bottom, row.data(), stride);
    }
}

void flipBufferHorizontally(
    std::vector<uint8_t>& pixels,
    int width,
    int height,
    int channels)
{
    const int stride = width * channels;

    for (int y = 0; y < height; ++y) {
        uint8_t* row = pixels.data() + y * stride;
        for (int x = 0; x < width / 2; ++x) {
            uint8_t* left = row + x * channels;
            uint8_t* right = row + (width - 1 - x) * channels;

            for (int c = 0; c < channels; ++c) {
                std::swap(left[c], right[c]);
            }
        }
    }
}

bool cropRgbaBuffer(
    const std::vector<uint8_t>& src,
    int srcWidth,
    int srcHeight,
    float left,
    float right,
    float top,
    float bottom,
    std::vector<uint8_t>& dst,
    int& dstWidth,
    int& dstHeight)
{
    if (srcWidth <= 0 || srcHeight <= 0) {
        return false;
    }

    left = std::clamp(left, 0.0f, 0.95f);
    right = std::clamp(right, 0.0f, 0.95f);
    top = std::clamp(top, 0.0f, 0.95f);
    bottom = std::clamp(bottom, 0.0f, 0.95f);

    int cropLeft = static_cast<int>(srcWidth * left);
    int cropRight = static_cast<int>(srcWidth * right);
    int cropTop = static_cast<int>(srcHeight * top);
    int cropBottom = static_cast<int>(srcHeight * bottom);

    int x0 = cropLeft;
    int y0 = cropTop;
    int x1 = srcWidth - cropRight;
    int y1 = srcHeight - cropBottom;

    if (x1 <= x0 || y1 <= y0) {
        return false;
    }

    dstWidth = x1 - x0;
    dstHeight = y1 - y0;

    constexpr int channels = 4;
    dst.resize(static_cast<size_t>(dstWidth) * dstHeight * channels);

    for (int y = 0; y < dstHeight; ++y) {
        const uint8_t* srcRow =
            src.data() + static_cast<size_t>(y0 + y) * srcWidth * channels +
            static_cast<size_t>(x0) * channels;

        uint8_t* dstRow =
            dst.data() + static_cast<size_t>(y) * dstWidth * channels;

        std::memcpy(dstRow, srcRow, static_cast<size_t>(dstWidth) * channels);
    }

    return true;
}

struct ScreenshotMetadata {
    std::string make;
    std::string model;
    std::string lensModel;
    std::string artist;
    std::string software;

    std::string label;
    std::string suffix;
    std::string cameraPosition;

    std::string dateTime;
    std::string subSecondTime;
    std::string description;
    std::string userComment;

    double fNumber = 2.2;
    double physicalFocalLengthMm = 2.75;
    double waterRefractionFactor = 1.333;
    double effectiveFocalLengthMm = 2.75 * 1.333;

    double sensorWidthMm = 6.4512;
    double sensorHeightMm = 3.6288;

    double effectivePixelSizeXmm = 0.0;
    double effectivePixelSizeYmm = 0.0;

    double focalPlaneXResolution = 0.0;
    double focalPlaneYResolution = 0.0;

    uint16_t focalLength35mm = 0;

    int streamWidth = 0;
    int streamHeight = 0;
    int outputWidth = 0;
    int outputHeight = 0;
};

std::string makeExifDateTime(std::chrono::system_clock::time_point timePoint) {
    const std::time_t time = std::chrono::system_clock::to_time_t(timePoint);

    std::tm localTime {};
#if defined(_WIN32)
    localtime_s(&localTime, &time);
#else
    localtime_r(&time, &localTime);
#endif

    std::ostringstream stream;
    stream << std::put_time(&localTime, "%Y:%m:%d %H:%M:%S");
    return stream.str();
}

std::string makeExifSubSecondTime(
    std::chrono::system_clock::time_point timePoint)
{
    const auto milliseconds =
        std::chrono::duration_cast<std::chrono::milliseconds>(
            timePoint.time_since_epoch()) %
        1000;

    std::ostringstream stream;
    stream << std::setw(3) << std::setfill('0') << milliseconds.count();
    return stream.str();
}

bool writeTiffWithExif(
    const std::string& filePath,
    int width,
    int height,
    const std::vector<uint8_t>& rgbaPixels,
    const ScreenshotMetadata& metadata)
{
    if (width <= 0 || height <= 0 || rgbaPixels.empty()) {
        return false;
    }

    TIFF* tif = TIFFOpen(filePath.c_str(), "w+");
    if (!tif) {
        return false;
    }

    constexpr uint16_t samplesPerPixel = 3;
    constexpr uint16_t bitsPerSample = 8;

    TIFFSetField(tif, TIFFTAG_IMAGEWIDTH, static_cast<uint32_t>(width));
    TIFFSetField(tif, TIFFTAG_IMAGELENGTH, static_cast<uint32_t>(height));
    TIFFSetField(tif, TIFFTAG_SAMPLESPERPIXEL, samplesPerPixel);
    TIFFSetField(tif, TIFFTAG_BITSPERSAMPLE, bitsPerSample);
    TIFFSetField(tif, TIFFTAG_ORIENTATION, ORIENTATION_TOPLEFT);
    TIFFSetField(tif, TIFFTAG_PLANARCONFIG, PLANARCONFIG_CONTIG);
    TIFFSetField(tif, TIFFTAG_PHOTOMETRIC, PHOTOMETRIC_RGB);
    TIFFSetField(tif, TIFFTAG_COMPRESSION, COMPRESSION_NONE);

    TIFFSetField(
        tif,
        TIFFTAG_ROWSPERSTRIP,
        TIFFDefaultStripSize(tif, static_cast<uint32_t>(height)));

    TIFFSetField(tif, TIFFTAG_MAKE, metadata.make.c_str());
    TIFFSetField(tif, TIFFTAG_MODEL, metadata.model.c_str());
    TIFFSetField(tif, TIFFTAG_SOFTWARE, metadata.software.c_str());
    TIFFSetField(tif, TIFFTAG_ARTIST, metadata.artist.c_str());
    TIFFSetField(tif, TIFFTAG_DATETIME, metadata.dateTime.c_str());
    TIFFSetField(tif, TIFFTAG_IMAGEDESCRIPTION, metadata.description.c_str());

    std::vector<uint8_t> rgbRow(static_cast<size_t>(width) * 3);

    for (int row = 0; row < height; ++row) {
        const uint8_t* rgbaRow =
            rgbaPixels.data() + static_cast<size_t>(row) * width * 4;

        for (int x = 0; x < width; ++x) {
            rgbRow[static_cast<size_t>(x) * 3 + 0] =
                rgbaRow[static_cast<size_t>(x) * 4 + 0];

            rgbRow[static_cast<size_t>(x) * 3 + 1] =
                rgbaRow[static_cast<size_t>(x) * 4 + 1];

            rgbRow[static_cast<size_t>(x) * 3 + 2] =
                rgbaRow[static_cast<size_t>(x) * 4 + 2];
        }

        if (TIFFWriteScanline(
                tif,
                rgbRow.data(),
                static_cast<uint32_t>(row),
                0) < 0) {
            TIFFClose(tif);
            return false;
        }
    }

    if (!TIFFWriteDirectory(tif)) {
        TIFFClose(tif);
        return false;
    }

    uint64_t exifDirectoryOffset = 0;

    // Important:
    // TIFFCreateEXIFDirectory returns 0 on success in libtiff's own examples.
    if (TIFFCreateEXIFDirectory(tif) != 0) {
        TIFFClose(tif);
        return false;
    }

    TIFFSetField(tif, EXIFTAG_DATETIMEORIGINAL, metadata.dateTime.c_str());
    TIFFSetField(tif, EXIFTAG_DATETIMEDIGITIZED, metadata.dateTime.c_str());

    TIFFSetField(
        tif,
        EXIFTAG_SUBSECTIMEORIGINAL,
        metadata.subSecondTime.c_str());

    TIFFSetField(tif, EXIFTAG_FNUMBER, metadata.fNumber);

    TIFFSetField(
        tif,
        EXIFTAG_FOCALLENGTH,
        metadata.effectiveFocalLengthMm);

    TIFFSetField(
        tif,
        EXIFTAG_FOCALLENGTHIN35MMFILM,
        metadata.focalLength35mm);

    TIFFSetField(
        tif,
        EXIFTAG_FOCALPLANEXRESOLUTION,
        metadata.focalPlaneXResolution);

    TIFFSetField(
        tif,
        EXIFTAG_FOCALPLANEYRESOLUTION,
        metadata.focalPlaneYResolution);

    TIFFSetField(
        tif,
        EXIFTAG_FOCALPLANERESOLUTIONUNIT,
        static_cast<uint16_t>(RESUNIT_INCH));

    TIFFSetField(
        tif,
        EXIFTAG_SENSINGMETHOD,
        static_cast<uint16_t>(2));

    TIFFSetField(
        tif,
        EXIFTAG_COLORSPACE,
        static_cast<uint16_t>(1));

#ifdef EXIFTAG_LENSMODEL
    TIFFSetField(tif, EXIFTAG_LENSMODEL, metadata.lensModel.c_str());
#endif

    std::string userComment("ASCII\0\0\0", 8);
    userComment += metadata.userComment;

    TIFFSetField(
        tif,
        EXIFTAG_USERCOMMENT,
        static_cast<uint32_t>(userComment.size()),
        reinterpret_cast<const unsigned char*>(userComment.data()));

    if (!TIFFWriteCustomDirectory(tif, &exifDirectoryOffset)) {
        TIFFClose(tif);
        return false;
    }

    if (!TIFFSetDirectory(tif, 0)) {
        TIFFClose(tif);
        return false;
    }

    TIFFSetField(tif, TIFFTAG_EXIFIFD, exifDirectoryOffset);

    TIFFClose(tif);
    return true;
}

struct CameraIdentity {
    std::string model;
    std::string position;
};

CameraIdentity cameraIdentityForNumber(int cameraNumber) {
    switch (cameraNumber) {
        case 1:
            return {
                "BlueStar Front Camera",
                "front camera",
            };

        case 2:
            return {
                "BlueStar Back Camera",
                "back camera",
            };

        case 3:
            return {
                "BlueStar Camera 3",
                "camera 3",
            };

        case 4:
            return {
                "BlueStar Camera 4",
                "camera 4",
            };

        default:
            return {
                "IMX708 Underwater Unknown Camera",
                "unknown position",
            };
    }
}

uint16_t calculateFocalLength35mm(
    double focalLengthMm,
    int outputWidth,
    int outputHeight,
    double pixelSizeXmm,
    double pixelSizeYmm)
{
    if (outputWidth <= 0 ||
        outputHeight <= 0 ||
        pixelSizeXmm <= 0.0 ||
        pixelSizeYmm <= 0.0) {
        return 0;
    }

    constexpr double fullFrameDiagonalMm = 43.2666;

    const double usedWidthMm = static_cast<double>(outputWidth) * pixelSizeXmm;
    const double usedHeightMm =
        static_cast<double>(outputHeight) * pixelSizeYmm;

    const double usedDiagonalMm =
        std::sqrt((usedWidthMm * usedWidthMm) + (usedHeightMm * usedHeightMm));

    if (usedDiagonalMm <= 0.0) {
        return 0;
    }

    const double equivalent = focalLengthMm * fullFrameDiagonalMm /
                              usedDiagonalMm;

    return static_cast<uint16_t>(std::lround(equivalent));
}

ScreenshotMetadata makeScreenshotMetadata(
    int cameraNumber,
    const std::string& label,
    const std::string& screenshotSuffix,
    std::chrono::system_clock::time_point now,
    int streamWidth,
    int streamHeight,
    int outputWidth,
    int outputHeight,
    bool flipVertically,
    bool flipHorizontally,
    bool cropEnabled,
    float cropLeft,
    float cropRight,
    float cropTop,
    float cropBottom)
{
    ScreenshotMetadata metadata;

    const CameraIdentity identity = cameraIdentityForNumber(cameraNumber);

    metadata.make = "Eastern Edge";
    metadata.artist = "Eastern Edge";
    metadata.software = "Eastern Edge BlueStar Science Officer GUI";

    metadata.label = label;
    metadata.suffix = screenshotSuffix;
    metadata.cameraPosition = identity.position;

    metadata.lensModel = "Fixed-focus 2.75mm F2.2 lens";

    metadata.physicalFocalLengthMm = 2.75;
    metadata.waterRefractionFactor = 1.333;
    metadata.effectiveFocalLengthMm =
        metadata.physicalFocalLengthMm * metadata.waterRefractionFactor;

    metadata.fNumber = 2.2;

    // IMX708 full active sensor:
    // 4608 x 2592 pixels, 1.4 um pixels.
    metadata.sensorWidthMm = 4608.0 * 0.0014;
    metadata.sensorHeightMm = 2592.0 * 0.0014;

    metadata.streamWidth = streamWidth;
    metadata.streamHeight = streamHeight;
    metadata.outputWidth = outputWidth;
    metadata.outputHeight = outputHeight;

    // Effective pixel size is calculated from the actual stream resolution.
    if (streamWidth > 0) {
        metadata.effectivePixelSizeXmm =
            metadata.sensorWidthMm / static_cast<double>(streamWidth);
    }

    if (streamHeight > 0) {
        metadata.effectivePixelSizeYmm =
            metadata.sensorHeightMm / static_cast<double>(streamHeight);
    }

    if (metadata.effectivePixelSizeXmm > 0.0) {
        metadata.focalPlaneXResolution =
            25.4 / metadata.effectivePixelSizeXmm;
    }

    if (metadata.effectivePixelSizeYmm > 0.0) {
        metadata.focalPlaneYResolution =
            25.4 / metadata.effectivePixelSizeYmm;
    }

    metadata.focalLength35mm = calculateFocalLength35mm(
        metadata.effectiveFocalLengthMm,
        outputWidth,
        outputHeight,
        metadata.effectivePixelSizeXmm,
        metadata.effectivePixelSizeYmm);

    metadata.dateTime = makeExifDateTime(now);
    metadata.subSecondTime = makeExifSubSecondTime(now);

    std::ostringstream model;
    model << identity.model << " stream " << streamWidth << "x" << streamHeight;

    if (outputWidth != streamWidth || outputHeight != streamHeight) {
        model << " crop " << outputWidth << "x" << outputHeight;
    }

    metadata.model = model.str();

    std::ostringstream description;
    description << "IMX708 USB camera " << cameraNumber << ", "
                << identity.position
                << "; stream " << streamWidth << "x" << streamHeight
                << "; final image " << outputWidth << "x" << outputHeight
                << "; physical lens " << metadata.physicalFocalLengthMm
                << "mm F" << metadata.fNumber
                << "; effective underwater focal length "
                << metadata.effectiveFocalLengthMm << "mm";

    metadata.description = description.str();

    std::ostringstream comment;
    comment << "sensor=IMX708"
            << "; camera_id=" << cameraNumber
            << "; camera_position=" << identity.position
            << "; environment=underwater"
            << "; physical_focal_length="
            << metadata.physicalFocalLengthMm << "mm"
            << "; effective_focal_length="
            << metadata.effectiveFocalLengthMm << "mm"
            << "; refraction_factor=" << metadata.waterRefractionFactor
            << "; native_active_area=4608x2592"
            << "; native_pixel_size=1.4um"
            << "; stream_size=" << streamWidth << "x" << streamHeight
            << "; final_size=" << outputWidth << "x" << outputHeight
            << "; effective_pixel_size_x="
            << metadata.effectivePixelSizeXmm * 1000.0 << "um"
            << "; effective_pixel_size_y="
            << metadata.effectivePixelSizeYmm * 1000.0 << "um"
            << "; focal_plane_x_resolution="
            << metadata.focalPlaneXResolution << "ppi"
            << "; focal_plane_y_resolution="
            << metadata.focalPlaneYResolution << "ppi"
            << "; focal_length_35mm_equivalent="
            << metadata.focalLength35mm << "mm"
            << "; shutter=rolling"
            << "; focus=fixed"
            << "; focus_range=1.5m-infinity"
            << "; ir_cut=true"
            << "; flip_vertical=" << (flipVertically ? "true" : "false")
            << "; flip_horizontal=" << (flipHorizontally ? "true" : "false")
            << "; crop_enabled=" << (cropEnabled ? "true" : "false")
            << "; crop_left=" << cropLeft
            << "; crop_right=" << cropRight
            << "; crop_top=" << cropTop
            << "; crop_bottom=" << cropBottom;

    if (!screenshotSuffix.empty()) {
        comment << "; section=" << screenshotSuffix;
    }

    metadata.userComment = comment.str();

    return metadata;
}

} // namespace

template <typename F>
auto runOnGstThread(F&& fn) -> decltype(fn()) {
    using R = decltype(fn());

    auto task =
        std::make_shared<std::packaged_task<R()>>(std::forward<F>(fn));
    auto future = task->get_future();

    g_main_context_invoke_full(
        gGstContext,
        G_PRIORITY_DEFAULT,
        [](gpointer data) -> gboolean {
            auto* taskPtr =
                static_cast<std::shared_ptr<std::packaged_task<R()>>*>(data);
            (**taskPtr)();
            delete taskPtr;
            return G_SOURCE_REMOVE;
        },
        new std::shared_ptr<std::packaged_task<R()>>(task),
        nullptr);

    return future.get();
}

Camera::Camera(
    std::string url,
    std::string videoCaps,
    std::string audioCaps,
    ImTextureID fallback,
    int cameraNumber)
    : fallback(fallback),
      cameraNumber(cameraNumber),
      label("Camera " + std::to_string(cameraNumber)),
      lastFrameTime(std::chrono::steady_clock::now()),
      streamStartTime(std::chrono::steady_clock::now()),
      nextConnectAttempt(std::chrono::steady_clock::now()),
      lastKeyframeRequest(std::chrono::steady_clock::now()) {
    setEndpoint(url, videoCaps, audioCaps);
}

Camera::~Camera() {
    stop();

    drainScreenshotWrites(true);
    destroyGpuResources();
}

void Camera::setEndpoint(
    const std::string& url,
    const std::string& videoCaps,
    const std::string& audioCaps) {
    desiredUrl = trimWhitespace(url);
    desiredVideoCaps = trimWhitespace(videoCaps);
    desiredAudioCaps = trimWhitespace(audioCaps);
    desiredUrlValid = isSupportedStreamUrl(desiredUrl);

    if (!desiredUrl.empty() && !desiredUrlValid) {
        std::cerr << "[" << label << "] Ignoring unusable stream URL: "
                  << desiredUrl
                  << " (expected http://host:port/path or https://...)"
                  << std::endl;
    }
}

void Camera::start() {
    if (running) return;

    acquireGst();

    const auto now = std::chrono::steady_clock::now();
    hasReceivedFrame = false;
    reconnectAttempts = 0;
    lastFrameTime = now;
    streamStartTime = now;
    nextConnectAttempt = now;
    lastKeyframeRequest = now;

    appliedUrl.clear();
    appliedVideoCaps.clear();
    appliedAudioCaps.clear();

    running = true;
    syncStream();
}

void Camera::stop() {
    if (!running) return;

    releaseStream();

    // The teardowns touch GStreamer, so they have to finish before the shared
    // GStreamer main loop is torn down under them.
    drainTeardowns(true);

    appliedUrl.clear();
    appliedVideoCaps.clear();
    appliedAudioCaps.clear();

    running = false;
    hasReceivedFrame = false;
    status_ = Status::Idle;

    destroyGpuResources();
    releaseGst();
}

// Hands the stream off to a worker for shutdown. Stopping a WebRTC session can
// block on a pipeline state change and on the WHEP DELETE, neither of which
// belongs on the render thread.
void Camera::releaseStream() {
    if (!stream) {
        return;
    }

    streamTeardowns.emplace_back(std::async(
        std::launch::async,
        [old = std::move(stream)]() mutable {
            old->stop();
            old.reset();
        }));

    hasReceivedFrame = false;
    activeCodec.clear();
}

void Camera::drainTeardowns(bool wait) {
    for (auto it = streamTeardowns.begin(); it != streamTeardowns.end();) {
        const bool ready =
            it->wait_for(std::chrono::milliseconds(0)) ==
            std::future_status::ready;

        if (!wait && !ready) {
            ++it;
            continue;
        }

        try {
            it->get();
        } catch (const std::exception& e) {
            std::cerr << "[" << label << "] Stream teardown failed: "
                      << e.what() << std::endl;
        } catch (...) {
            std::cerr << "[" << label
                      << "] Stream teardown failed with unknown exception"
                      << std::endl;
        }

        it = streamTeardowns.erase(it);
    }
}

void Camera::syncStream() {
    if (!running) return;

    drainTeardowns(false);

    const auto now = std::chrono::steady_clock::now();

    // A committed endpoint change always restarts from a clean slate: drop the
    // old session, forget the backoff, and dial immediately.
    if (desiredUrl != appliedUrl ||
        desiredVideoCaps != appliedVideoCaps ||
        desiredAudioCaps != appliedAudioCaps) {
        releaseStream();

        appliedUrl = desiredUrl;
        appliedVideoCaps = desiredVideoCaps;
        appliedAudioCaps = desiredAudioCaps;

        reconnectAttempts = 0;
        nextConnectAttempt = now;
    }

    if (appliedUrl.empty()) {
        status_ = Status::Idle;
        return;
    }

    if (!desiredUrlValid) {
        status_ = Status::InvalidUrl;
        return;
    }

    if (stream) {
        const bool streamFailed = stream->failed();

        // A connected transport that has not produced a frame is waiting for a
        // keyframe; an unconnected one is not coming back on its own.
        const auto firstFrameTimeout = stream->connected()
                                           ? kConnectedFirstFrameTimeout
                                           : kInitialFrameTimeout;

        const bool frameTimedOut =
            hasReceivedFrame
                ? (now - lastFrameTime) > kFrameTimeout
                : (now - streamStartTime) > firstFrameTimeout;

        if (!streamFailed && !frameTimedOut) {
            // Nudge the sender for a keyframe rather than throwing the session
            // away: a brief stall is usually lost packets, and a session that
            // has negotiated but shown nothing is usually waiting on an IDR.
            const bool stalled =
                hasReceivedFrame
                    ? (now - lastFrameTime) > kKeyframeStallTimeout
                    : (now - streamStartTime) > kFirstFrameKeyframeDelay;

            if (stalled &&
                (now - lastKeyframeRequest) > kKeyframeRequestInterval) {
                lastKeyframeRequest = now;
                stream->request_keyframe();
            }

            status_ = hasReceivedFrame ? Status::Live : Status::Connecting;
            return;
        }

        std::cerr << "[" << label << "] Dropping WebRTC stream: " << appliedUrl
                  << (streamFailed ? " (stream failed)" : " (frame timeout)")
                  << std::endl;

        releaseStream();

        ++reconnectAttempts;
        nextConnectAttempt = now + reconnectDelay(reconnectAttempts);
    }

    if (now < nextConnectAttempt) {
        status_ = Status::Reconnecting;
        return;
    }

    auto next = createCameraStream();

    StreamConfig cfg;
    cfg.url = appliedUrl;
    cfg.video_caps = appliedVideoCaps;
    cfg.audio_caps = appliedAudioCaps;
    cfg.label = label;

    // Start on the GStreamer thread so every element is created against the
    // same thread-default main context. The backend keeps signalling off this
    // call, so it returns without waiting on the network.
    const bool ok = runOnGstThread([&]() {
        return next->start(cfg);
    });

    if (!ok) {
        ++reconnectAttempts;
        nextConnectAttempt = now + reconnectDelay(reconnectAttempts);
        status_ = Status::Reconnecting;

        std::cerr << "[" << label
                  << "] Failed to start WebRTC stream: " << appliedUrl
                  << " (retry in "
                  << reconnectDelay(reconnectAttempts).count() << "ms)"
                  << std::endl;

        // next->start() failed, but it may still own a partially built
        // pipeline; tear it down off-thread like any other dead stream.
        stream = std::move(next);
        releaseStream();
        return;
    }

    stream = std::move(next);
    hasReceivedFrame = false;
    streamStartTime = now;
    lastFrameTime = now;
    lastKeyframeRequest = now;
    status_ = Status::Connecting;
}

std::string Camera::statusText() const {
    switch (status_) {
        case Status::Idle:
            return "No URL";

        case Status::InvalidUrl:
            return "Invalid URL";

        case Status::Connecting:
            // Separating these two tells you whether to go looking at the
            // network or at the camera's encoder.
            return (stream && stream->connected())
                       ? "Connected, waiting for video..."
                       : "Connecting...";

        case Status::Live:
            return activeCodec.empty() ? "Live" : "Live (" + activeCodec + ")";

        case Status::Reconnecting: {
            const auto remaining =
                std::chrono::duration_cast<std::chrono::milliseconds>(
                    nextConnectAttempt - std::chrono::steady_clock::now());

            const long long seconds =
                std::max<long long>(0, (remaining.count() + 999) / 1000);

            return "Retrying in " + std::to_string(seconds) + "s (attempt " +
                   std::to_string(reconnectAttempts) + ")";
        }
    }

    return "Unknown";
}

void Camera::render(const ImVec2& size) {
    const auto now = std::chrono::steady_clock::now();
    const auto elapsed = now - lastFrameTime;

    if (rgbaTex_ != nullptr && hasReceivedFrame && elapsed <= kStaleFrameTimeout) {
        float u0 = flip_frame_horizontally ? 1.0f : 0.0f;
        float u1 = flip_frame_horizontally ? 0.0f : 1.0f;
        float v0 = flip_frame_vertically ? 0.0f : 1.0f;
        float v1 = flip_frame_vertically ? 1.0f : 0.0f;

        ImGui::Image(
            (ImTextureID)(intptr_t)rgbaTex_,
            size,
            ImVec2(u0, v0),
            ImVec2(u1, v1));

        drawScreenshotCropOverlay(
            ImGui::GetItemRectMin(),
            ImGui::GetItemRectMax());
    } else {
        ImGui::Image(fallback, size);
    }
}

void Camera::flip_vertically() {
    flip_frame_vertically = !flip_frame_vertically;
}

void Camera::flip_horizontally() {
    flip_frame_horizontally = !flip_frame_horizontally;
}

bool Camera::screenshot() {
    fs::path dir;

    if (!screenshotDirectory.empty()) {
        dir = screenshotDirectory;
    } else {
        const char* home = std::getenv("HOME");
        if (!home) {
            return false;
        }

        dir = fs::path(home) / "Pictures";
    }

    std::error_code ec;
    fs::create_directories(dir, ec);

    if (ec || !fs::exists(dir)) {
        std::cerr << "Screenshot directory does not exist: " << dir
                  << std::endl;
        return false;
    }

    take_screenshot = true;
    return true;
}

bool Camera::saveScreenshot() {
    if (rgbaTex_ == nullptr || frameWidth <= 0 || frameHeight <= 0) {
        return false;
    }

    fs::path dir;

    if (!screenshotDirectory.empty()) {
        dir = screenshotDirectory;
    } else {
        const char* home = std::getenv("HOME");
        if (!home) {
            return false;
        }

        dir = fs::path(home) / "Pictures";
    }

    std::error_code ec;
    fs::create_directories(dir, ec);

    if (ec || !fs::exists(dir)) {
        std::cerr << "Screenshot directory does not exist: " << dir << std::endl;
        return false;
    }

    const auto now = std::chrono::system_clock::now();
    const auto timestamp =
        std::chrono::duration_cast<std::chrono::milliseconds>(
            now.time_since_epoch())
            .count();

    std::string safeLabel = label;
    for (char& c : safeLabel) {
        if (c == ' ') {
            c = '_';
        }
    }

    const std::string suffixPart =
    screenshotSuffix.empty() ? "" : "_" + screenshotSuffix;

    fs::path file =
        dir / ("screenshot_" + std::to_string(timestamp) + suffixPart + "_" + safeLabel + ".tiff");

    std::vector<uint8_t> pixels;
    if (!readbackRgba(pixels)) {
        std::cerr << "Screenshot readback failed" << std::endl;
        return false;
    }

    if (flip_frame_vertically) {
        flipBufferVertically(pixels, frameWidth, frameHeight, 4);
    }

    if (flip_frame_horizontally) {
        flipBufferHorizontally(pixels, frameWidth, frameHeight, 4);
    }

    int outputWidth = frameWidth;
    int outputHeight = frameHeight;
    std::vector<uint8_t> outputPixels = std::move(pixels);

    if (screenshotCropEnabled) {
        std::vector<uint8_t> croppedPixels;
        int croppedWidth = 0;
        int croppedHeight = 0;

        const bool cropOk = cropRgbaBuffer(
            outputPixels,
            outputWidth,
            outputHeight,
            screenshotCropLeft,
            screenshotCropRight,
            screenshotCropTop,
            screenshotCropBottom,
            croppedPixels,
            croppedWidth,
            croppedHeight);

        if (cropOk) {
            outputPixels = std::move(croppedPixels);
            outputWidth = croppedWidth;
            outputHeight = croppedHeight;
        } else {
            std::cerr << "Invalid screenshot crop; saving uncropped screenshot"
                    << std::endl;
        }
    }

    ScreenshotMetadata metadata = makeScreenshotMetadata(
        cameraNumber,
        label,
        screenshotSuffix,
        now,
        frameWidth,
        frameHeight,
        outputWidth,
        outputHeight,
        flip_frame_vertically,
        flip_frame_horizontally,
        screenshotCropEnabled,
        screenshotCropLeft,
        screenshotCropRight,
        screenshotCropTop,
        screenshotCropBottom);

    const std::string filePath = file.string();
    const int width = outputWidth;
    const int height = outputHeight;

    screenshotWrites.emplace_back(std::async(
        std::launch::async,
        [
            filePath,
            width,
            height,
            pixels = std::move(outputPixels),
            metadata = std::move(metadata)
        ]() mutable {
            return writeTiffWithExif(filePath, width, height, pixels, metadata);
        }));

    return true;
}

void Camera::drainScreenshotWrites(bool wait) {
    for (auto it = screenshotWrites.begin(); it != screenshotWrites.end();) {
        const bool ready =
            it->wait_for(std::chrono::milliseconds(0)) ==
            std::future_status::ready;

        if (wait || ready) {
            bool ok = false;

            try {
                ok = it->get();
            } catch (const std::exception& e) {
                std::cerr << "Screenshot writer failed: " << e.what()
                          << std::endl;
            } catch (...) {
                std::cerr << "Screenshot writer failed with unknown exception"
                          << std::endl;
            }

            if (!ok) {
                std::cerr << "Failed to save screenshot" << std::endl;
            }

            it = screenshotWrites.erase(it);
        } else {
            ++it;
        }
    }
}

void Camera::waitForScreenshotWrites() {
    drainScreenshotWrites(true);
}

void Camera::setScreenshotSuffix(const std::string& suffix) {
    screenshotSuffix = suffix;
}

void Camera::setScreenshotDirectory(const std::string& directory) {
    screenshotDirectory = directory;
}

void Camera::setScreenshotCrop(
    bool enabled,
    float left,
    float right,
    float top,
    float bottom)
{
    screenshotCropEnabled = enabled;

    screenshotCropLeft = std::clamp(left, 0.0f, 0.95f);
    screenshotCropRight = std::clamp(right, 0.0f, 0.95f);
    screenshotCropTop = std::clamp(top, 0.0f, 0.95f);
    screenshotCropBottom = std::clamp(bottom, 0.0f, 0.95f);
}

void Camera::drawScreenshotCropOverlay(
    const ImVec2& imageMin,
    const ImVec2& imageMax) const
{
    if (!screenshotCropEnabled) {
        return;
    }

    const float imageWidth = imageMax.x - imageMin.x;
    const float imageHeight = imageMax.y - imageMin.y;

    if (imageWidth <= 0.0f || imageHeight <= 0.0f) {
        return;
    }

    float left = std::clamp(screenshotCropLeft, 0.0f, 0.95f);
    float right = std::clamp(screenshotCropRight, 0.0f, 0.95f);
    float top = std::clamp(screenshotCropTop, 0.0f, 0.95f);
    float bottom = std::clamp(screenshotCropBottom, 0.0f, 0.95f);

    const float horizontalCrop = left + right;
    const float verticalCrop = top + bottom;

    if (horizontalCrop >= 0.99f || verticalCrop >= 0.99f) {
        return;
    }

    const ImVec2 cropMin(
        imageMin.x + imageWidth * left,
        imageMin.y + imageHeight * top);

    const ImVec2 cropMax(
        imageMax.x - imageWidth * right,
        imageMax.y - imageHeight * bottom);

    ImDrawList* drawList = ImGui::GetWindowDrawList();

    const ImU32 borderColor = IM_COL32(255, 0, 0, 255);
    const ImU32 shadowColor = IM_COL32(0, 0, 0, 180);
    const ImU32 shadeColor = IM_COL32(0, 0, 0, 90);

    // Shade cropped-out regions.
    drawList->AddRectFilled(
        imageMin,
        ImVec2(imageMax.x, cropMin.y),
        shadeColor);

    drawList->AddRectFilled(
        ImVec2(imageMin.x, cropMax.y),
        imageMax,
        shadeColor);

    drawList->AddRectFilled(
        ImVec2(imageMin.x, cropMin.y),
        ImVec2(cropMin.x, cropMax.y),
        shadeColor);

    drawList->AddRectFilled(
        ImVec2(cropMax.x, cropMin.y),
        ImVec2(imageMax.x, cropMax.y),
        shadeColor);

    // Black shadow outline for visibility.
    drawList->AddRect(
        ImVec2(cropMin.x - 1.0f, cropMin.y - 1.0f),
        ImVec2(cropMax.x + 1.0f, cropMax.y + 1.0f),
        shadowColor,
        0.0f,
        0,
        3.0f);

    // Main green crop outline.
    drawList->AddRect(
        cropMin,
        cropMax,
        borderColor,
        0.0f,
        0,
        2.0f);
}


void Camera::ensureTargets(int width, int height) {
    if (rgbaTex_ && frameWidth == width && frameHeight == height) {
        return;
    }

    destroyGpuResources();

    SDL_GPUDevice* device = gpuShared().device;

    SDL_GPUTextureCreateInfo info = {};
    info.type = SDL_GPU_TEXTURETYPE_2D;
    info.layer_count_or_depth = 1;
    info.num_levels = 1;

    info.format = SDL_GPU_TEXTUREFORMAT_R8_UNORM;
    info.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
    info.width = width;
    info.height = height;
    texY_ = SDL_CreateGPUTexture(device, &info);

    info.format = SDL_GPU_TEXTUREFORMAT_R8G8_UNORM;
    info.width = width / 2;
    info.height = height / 2;
    texUV_ = SDL_CreateGPUTexture(device, &info);

    info.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    info.usage =
        SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
    info.width = width;
    info.height = height;
    rgbaTex_ = SDL_CreateGPUTexture(device, &info);

    // Y plane + UV plane (w * h + w * h/2).
    const size_t needed =
        static_cast<size_t>(width) * height +
        static_cast<size_t>(width) * (height / 2);

    SDL_GPUTransferBufferCreateInfo tbInfo = {};
    tbInfo.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
    tbInfo.size = static_cast<Uint32>(needed);
    uploadBuf_ = SDL_CreateGPUTransferBuffer(device, &tbInfo);
    uploadBufSize_ = needed;

    if (!texY_ || !texUV_ || !rgbaTex_ || !uploadBuf_) {
        std::cerr << "[" << label << "] Failed to create GPU resources: "
                  << SDL_GetError() << std::endl;
    }

    displayBinding_.texture = rgbaTex_;
    displayBinding_.sampler = gpuShared().sampler;

    frameWidth = width;
    frameHeight = height;
}

void Camera::destroyGpuResources() {
    SDL_GPUDevice* device = gpuShared().device;
    if (!device) return;

    if (uploadBuf_) {
        SDL_ReleaseGPUTransferBuffer(device, uploadBuf_);
        uploadBuf_ = nullptr;
        uploadBufSize_ = 0;
    }
    if (texY_)   { SDL_ReleaseGPUTexture(device, texY_);   texY_ = nullptr; }
    if (texUV_)  { SDL_ReleaseGPUTexture(device, texUV_);  texUV_ = nullptr; }
    if (rgbaTex_) {
        SDL_ReleaseGPUTexture(device, rgbaTex_);
        rgbaTex_ = nullptr;
    }
    displayBinding_ = {};
}

void Camera::prepare(SDL_GPUCommandBuffer* cmd) {
    drainScreenshotWrites(false);
    syncStream();

    if (!stream) return;

    FrameData frame;
    if (!stream->poll_frame(frame)) {
        return;
    }

    if (frame.width <= 0 || frame.height <= 0) {
        return;
    }

    ensureTargets(frame.width, frame.height);

    if (!uploadBuf_ || !rgbaTex_) {
        return;
    }

    SDL_GPUDevice* device = gpuShared().device;

    // --- Upload NV12 planes ---
    const size_t ySize = static_cast<size_t>(frame.width) * frame.height;
    const size_t uvSize =
        static_cast<size_t>(frame.width) * (frame.height / 2);

    uint8_t* mapped = static_cast<uint8_t*>(
        SDL_MapGPUTransferBuffer(device, uploadBuf_, true));

    if (!mapped) {
        std::cerr << "[" << label << "] Failed to map transfer buffer: "
                  << SDL_GetError() << std::endl;
        return;
    }

    std::memcpy(mapped, frame.y_plane.data(), ySize);
    std::memcpy(mapped + ySize, frame.uv_plane.data(), uvSize);
    SDL_UnmapGPUTransferBuffer(device, uploadBuf_);

    SDL_GPUCopyPass* copyPass = SDL_BeginGPUCopyPass(cmd);

    SDL_GPUTextureTransferInfo src = {};
    SDL_GPUTextureRegion dst = {};
    dst.w = frame.width;
    dst.h = frame.height;
    dst.d = 1;

    src.transfer_buffer = uploadBuf_;
    src.offset = 0;
    dst.texture = texY_;
    SDL_UploadToGPUTexture(copyPass, &src, &dst, false);

    src.offset = static_cast<Uint32>(ySize);
    dst.texture = texUV_;
    dst.w = frame.width / 2;
    dst.h = frame.height / 2;
    SDL_UploadToGPUTexture(copyPass, &src, &dst, false);

    SDL_EndGPUCopyPass(copyPass);

    // --- NV12 -> RGBA conversion pass ---
    SDL_GPUColorTargetInfo target = {};
    target.texture = rgbaTex_;
    target.load_op = SDL_GPU_LOADOP_DONT_CARE;
    target.store_op = SDL_GPU_STOREOP_STORE;

    SDL_GPURenderPass* pass = SDL_BeginGPURenderPass(cmd, &target, 1, nullptr);

    SDL_BindGPUGraphicsPipeline(pass, gpuShared().nv12Pipeline);

    SDL_GPUTextureSamplerBinding bindings[2] = {};
    bindings[0].texture = texY_;
    bindings[0].sampler = gpuShared().sampler;
    bindings[1].texture = texUV_;
    bindings[1].sampler = gpuShared().sampler;
    SDL_BindGPUFragmentSamplers(pass, 0, bindings, 2);

    SDL_DrawGPUPrimitives(pass, 3, 1, 0, 0);
    SDL_EndGPURenderPass(pass);

    lastFrameTime = std::chrono::steady_clock::now();

    // First frame of a session: the endpoint works, so the retry series that
    // got us here is over.
    if (!hasReceivedFrame) {
        hasReceivedFrame = true;
        reconnectAttempts = 0;

        const auto connectMs =
            std::chrono::duration_cast<std::chrono::milliseconds>(
                lastFrameTime - streamStartTime)
                .count();

        activeCodec = stream->codec_summary();

        std::cout << "[" << label << "] Live: " << frame.width << "x"
                  << frame.height;

        if (!activeCodec.empty()) {
            std::cout << " " << activeCodec;
        }

        std::cout << ", first frame in " << connectMs << "ms" << std::endl;
    }

    status_ = Status::Live;

    if (take_screenshot) {
        take_screenshot = false;
        if (!saveScreenshot()) {
            std::cerr << "Failed to save screenshot" << std::endl;
        }
    }
}


bool Camera::readbackRgba(std::vector<uint8_t>& outPixels) {
    SDL_GPUDevice* device = gpuShared().device;

    const size_t byteCount =
        static_cast<size_t>(frameWidth) * frameHeight * 4;

    SDL_GPUTransferBufferCreateInfo tbInfo = {};
    tbInfo.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD;
    tbInfo.size = static_cast<Uint32>(byteCount);

    SDL_GPUTransferBuffer* downloadBuf =
        SDL_CreateGPUTransferBuffer(device, &tbInfo);

    if (!downloadBuf) {
        return false;
    }

    SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(device);
    SDL_GPUCopyPass* copyPass = SDL_BeginGPUCopyPass(cmd);

    SDL_GPUTextureRegion region = {};
    region.texture = rgbaTex_;
    region.w = frameWidth;
    region.h = frameHeight;
    region.d = 1;

    SDL_GPUTextureTransferInfo dst = {};
    dst.transfer_buffer = downloadBuf;

    SDL_DownloadFromGPUTexture(copyPass, &region, &dst);
    SDL_EndGPUCopyPass(copyPass);

    SDL_GPUFence* fence = SDL_SubmitGPUCommandBufferAndAcquireFence(cmd);

    if (!fence) {
        SDL_ReleaseGPUTransferBuffer(device, downloadBuf);
        return false;
    }

    SDL_WaitForGPUFences(device, true, &fence, 1);
    SDL_ReleaseGPUFence(device, fence);

    void* mapped = SDL_MapGPUTransferBuffer(device, downloadBuf, false);

    if (!mapped) {
        SDL_ReleaseGPUTransferBuffer(device, downloadBuf);
        return false;
    }

    outPixels.resize(byteCount);
    std::memcpy(outPixels.data(), mapped, byteCount);

    SDL_UnmapGPUTransferBuffer(device, downloadBuf);
    SDL_ReleaseGPUTransferBuffer(device, downloadBuf);

    // The NV12 conversion pass leaves rgbaTex_ bottom-up -- Camera::render
    // compensates for that with inverted V texcoords, so do the equivalent
    // here to hand callers conventional top-down rows.
    flipBufferVertically(outPixels, frameWidth, frameHeight, 4);

    return true;
}