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