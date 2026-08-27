# BlueStar Science Officer GUI
The BlueStar Science Officer GUI is a minimal version of the main BlueStar GUI. removing all dependancy on ROS to allow for macOS support, although Linux and Windows are both confirmed to work.

## Dependancies:
### macOS (brew):
```
brew install gstreamer libnice libnice-gstreamer libtiff shaderc
```

### Ubuntu 24.04 (apt):
```
sudo apt install build-essential cmake git pkg-config glslc \
    libgstreamer1.0-dev libgstreamer-plugins-base1.0-dev libgstreamer-plugins-bad1.0-dev \
    gstreamer1.0-plugins-base gstreamer1.0-plugins-good gstreamer1.0-plugins-bad gstreamer1.0-nice \
    libtiff-dev libcurl4-openssl-dev mesa-vulkan-drivers \
    libx11-dev libxext-dev libxrandr-dev libxcursor-dev libxi-dev libxfixes-dev \
    libxkbcommon-dev libwayland-dev libdecor-0-dev libdrm-dev libgbm-dev
```
`glslc` is in the universe repository. `gstreamer1.0-plugins-bad` provides `webrtcbin` and `gstreamer1.0-nice` provides the ICE implementation it needs.

### Windows (winget), from an administrator PowerShell:
```
winget install Git.Git KhronosGroup.VulkanSDK
winget install Microsoft.VisualStudio.2022.BuildTools --override "--wait --quiet --add Microsoft.VisualStudio.Workload.VCTools --includeRecommended"
```
The Vulkan SDK provides both `glslc` and `dxc`. CMake comes with the Visual Studio C++ workload, so it does not need to be installed separately.

GStreamer is not available on winget. Download the MSVC x86_64 installer from https://gstreamer.freedesktop.org/download/ and make sure the development files are selected, not just the runtime.

The remaining libraries come from vcpkg:
```
git clone https://github.com/microsoft/vcpkg C:\vcpkg
C:\vcpkg\bootstrap-vcpkg.bat
C:\vcpkg\vcpkg install tiff:x64-windows curl:x64-windows pkgconf:x64-windows
```

## Building
To build on macOS or Linux run the following:
```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

To build on Windows, run the following in a PowerShell opened *after* the installers above have finished:
```
$env:PATH += ";C:\vcpkg\installed\x64-windows\tools\pkgconf"
$env:PKG_CONFIG_PATH = "$env:GSTREAMER_1_0_ROOT_MSVC_X86_64\lib\pkgconfig;C:\vcpkg\installed\x64-windows\lib\pkgconfig"

cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DCMAKE_TOOLCHAIN_FILE=C:\vcpkg\scripts\buildsystems\vcpkg.cmake
cmake --build build --config Release
```
Environment variables set by an installer only apply to newly opened shells, so a terminal that was already open when GStreamer was installed will not find it. `PKG_CONFIG_PATH` can be made permanent with `[Environment]::SetEnvironmentVariable("PKG_CONFIG_PATH", $env:PKG_CONFIG_PATH, "User")`.

To run the built executable, GStreamer's `bin` directory must be on `PATH` so its plugins can be located. SDL3.dll is copied next to the executable automatically as part of the build.

At compile time, you can choose the camera backend used in the officer frontend. By default it will use a backend based off gstreamer's webrtcbin, but a backend based off gstrreamer's whepclientsrc can be selected by building with the following argument:
```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DBLUESTAR_CAMERA_BACKEND=whepclientsrc
```

On Windows the NV12 shaders are also compiled to DXIL so that SDL_GPU can use its Direct3D 12 backend, which requires `dxc`. This is enabled by default and can be turned off with `-DBLUESTAR_ENABLE_DXIL=OFF`, in which case the application requires a working Vulkan driver to start.


## Camera configuration

Each camera takes a WHEP URL such as `http://192.168.137.200:8889/cam/whep`. URLs are only dialled once the text box loses focus (clicking elsewhere, or pressing Enter), so a half-typed address never starts a connection attempt. The Status column next to each camera shows what the connection is doing: `Not applied yet`, `Invalid URL`, `Connecting...`, `Connected, waiting for video...`, `Live (H265)`, or `Retrying in Ns`.

Each camera also logs a line when its picture arrives, giving the resolution, the codecs that were actually negotiated, and how long the first frame took:

```
[Camera 2] Live: 1920x1080 H265 + OPUS, first frame in 1117ms
[Camera 1] Live: 1280x720 H264, first frame in 2824ms
```

A camera that cannot be reached is retried with an exponential backoff (1s up to 15s), and the backoff resets as soon as a frame arrives.

A session that has negotiated but shown no picture yet is treated differently from one that cannot connect at all: once the transport reports connected, the camera is waiting for the sender's next keyframe, and a source with a long GOP can take several seconds. Reconnecting there restarts that wait instead of shortening it, so a connected-but-silent session is given considerably longer (25s) than an unreachable one (8s) before being dropped. The client also asks for a keyframe over RTCP while it waits.

The video and audio caps fields override what the client offers in its SDP. Leave them blank for the defaults:

- **video** — H.264 (payload 127, what the BlueStar cameras send), plus H.265, VP8, VP9 and AV1 so the server can pick whatever it has. The receive chain picks the depayloader, parser and decoder from whichever codec is negotiated, preferring hardware decoders; on Apple hardware VideoToolbox covers H.264, H.265, VP9 and AV1. Adding another codec means adding it to `kDefaultVideoCaps` and `kVideoChains` in `backend_webrtcbin.cpp`.
- **audio** — Opus, PCMU or PCMA, whichever the server has. Audio is received and discarded; it is negotiated only because some servers will not serve video to a client that offers no audio track. If the offered list does not contain the codec the server publishes, the server rejects the whole session (video included), so the default deliberately offers several.

Setting the audio caps to `none` drops the audio m-line from the offer entirely. That is the sturdiest option for a camera that has no audio, such as the BlueStar cameras.

Both backends read the same two fields. The `whepclientsrc` element takes bare codec names rather than caps, so the codec names are extracted from whatever is written in the caps field — `encoding-name=H264` becomes `H264`.

### Latency

`BLUESTAR_JITTER_LATENCY_MS` sets the jitter buffering across the receive path (`webrtcbin`'s internal jitterbuffers and the one in the video chain). The default is low, because the tether is a stable wired link.

Measured on macOS against MediaMTX, **this setting makes no observable difference to glass-to-glass latency** — 0ms, 5ms and webrtcbin's 200ms default all behave identically. The appsink runs with `sync=FALSE`, so the pipeline is not live (`gst_element_query_latency` reports `min=0ms, live=no`) and frames are rendered as they arrive rather than being scheduled against the clock. Raising this value to buy reorder tolerance on a noisier link therefore costs nothing measurable.

Set `BLUESTAR_LOG_LATENCY=1` to have each camera print the pipeline's own latency accounting once per session. That figure covers the receive path only — not the camera's encoder, the server, or the display — so it is a way to check whether a pipeline change did anything, not a glass-to-glass number.