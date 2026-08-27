cmake_minimum_required(VERSION 3.25)

project(bluestar_officer_frontend LANGUAGES CXX)

if(CMAKE_COMPILER_IS_GNUCXX OR CMAKE_CXX_COMPILER_ID MATCHES "Clang")
  add_compile_options(-Wall -Wextra -Wpedantic)
endif()

find_package(PkgConfig REQUIRED)
find_package(CURL REQUIRED)

pkg_check_modules(
  GST
  REQUIRED
  IMPORTED_TARGET
  gstreamer-1.0
  gstreamer-app-1.0
  gstreamer-webrtc-1.0
  gstreamer-sdp-1.0
  gstreamer-video-1.0
)

pkg_check_modules(
  TIFF
  REQUIRED
  IMPORTED_TARGET
  libtiff-4
)

set(BLUESTAR_CAMERA_BACKEND "webrtcbin"
  CACHE STRING "Camera backend: whepclientsrc or webrtcbin"
)

set_property(
  CACHE BLUESTAR_CAMERA_BACKEND
  PROPERTY STRINGS
    whepclientsrc
    webrtcbin
)

set(
  CAMERA_BACKEND_SOURCES
  src/streaming/CameraStreamFactory.cpp
)

set(CAMERA_BACKEND_DEFINES)

if(BLUESTAR_CAMERA_BACKEND STREQUAL "whepclientsrc")
  list(
    APPEND CAMERA_BACKEND_SOURCES
    src/streaming/backend_whepclientsrc.cpp
  )

  list(
    APPEND CAMERA_BACKEND_DEFINES
    BLUESTAR_CAMERA_BACKEND_WHEPCLIENTSRC=1
  )
elseif(BLUESTAR_CAMERA_BACKEND STREQUAL "webrtcbin")
  list(
    APPEND CAMERA_BACKEND_SOURCES
    src/streaming/backend_webrtcbin.cpp
  )

  list(
    APPEND CAMERA_BACKEND_DEFINES
    BLUESTAR_CAMERA_BACKEND_WEBRTCBIN=1
  )
else()
  message(
    FATAL_ERROR
    "Invalid BLUESTAR_CAMERA_BACKEND: ${BLUESTAR_CAMERA_BACKEND}. "
    "Expected 'whepclientsrc' or 'webrtcbin'."
  )
endif()

message(STATUS "BlueStar camera backend: ${BLUESTAR_CAMERA_BACKEND}")

add_subdirectory(include/sdl EXCLUDE_FROM_ALL)

if(TARGET SDL3::SDL3)
  set(BLUESTAR_SDL3_TARGET SDL3::SDL3)
elseif(TARGET SDL3::SDL3-shared)
  set(BLUESTAR_SDL3_TARGET SDL3::SDL3-shared)
elseif(TARGET SDL3::SDL3-static)
  set(BLUESTAR_SDL3_TARGET SDL3::SDL3-static)
else()
  message(FATAL_ERROR "SDL3 submodule was added, but no usable SDL3 target exists.")
endif()

add_subdirectory(include/json)

set(
  IMGUI_SOURCES
  include/imgui/imgui.cpp
  include/imgui/imgui_draw.cpp
  include/imgui/imgui_widgets.cpp
  include/imgui/imgui_tables.cpp
  include/imgui/backends/imgui_impl_sdl3.cpp
  include/imgui/backends/imgui_impl_sdlgpu3.cpp
)

find_program(GLSLC glslc)

if(NOT GLSLC)
  message(FATAL_ERROR
    "glslc not found. It ships with the Vulkan SDK (https://vulkan.lunarg.com), "
    "or as the 'shaderc' package on Linux and 'shaderc' via Homebrew on macOS."
  )
endif()

# SDL_GPU's D3D12 backend consumes DXIL, not SPIR-V, so Windows needs a second
# copy of the NV12 shaders. Off by default elsewhere; the Vulkan and Metal
# backends are unaffected either way.
option(BLUESTAR_ENABLE_DXIL
  "Compile HLSL shaders to DXIL for the SDL_GPU D3D12 backend"
  ${WIN32}
)

# Runtime palette editor, toggled with F10. Starts hidden, so leaving this on
# costs nothing at runtime; turn it off for a build you want stripped of dev
# tooling entirely.
option(BLUESTAR_THEME_EDITOR
  "Include the runtime theme editor (F10)"
  ON
)

if(BLUESTAR_ENABLE_DXIL)
  find_program(DXC dxc)

  if(NOT DXC)
    message(FATAL_ERROR
      "dxc not found, but BLUESTAR_ENABLE_DXIL is ON. dxc.exe ships with the "
      "Vulkan SDK and with the Windows SDK. Configure with "
      "-DBLUESTAR_ENABLE_DXIL=OFF to build without D3D12 support (the app will "
      "then require a working Vulkan driver on Windows)."
    )
  endif()
endif()

set(SHADER_OUT_DIR ${CMAKE_CURRENT_BINARY_DIR}/shaders)
file(MAKE_DIRECTORY ${SHADER_OUT_DIR})

function(compile_shader STAGE SRC OUT_HEADER VAR_NAME)
  set(SPV ${SHADER_OUT_DIR}/${VAR_NAME}.spv)

  add_custom_command(
    OUTPUT ${SPV}
    COMMAND ${GLSLC} -fshader-stage=${STAGE} ${SRC} -o ${SPV}
    DEPENDS ${SRC}
    COMMENT "Compiling ${SRC} to SPIR-V"
  )

  add_custom_command(
    OUTPUT ${SHADER_OUT_DIR}/${OUT_HEADER}
    COMMAND ${CMAKE_COMMAND}
      -DINPUT=${SPV}
      -DOUTPUT=${SHADER_OUT_DIR}/${OUT_HEADER}
      -DVAR_NAME=${VAR_NAME}
      -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_file.cmake
    DEPENDS ${SPV}
    COMMENT "Embedding ${SPV}"
  )

  list(APPEND SHADER_HEADERS ${SHADER_OUT_DIR}/${OUT_HEADER})
  set(SHADER_HEADERS ${SHADER_HEADERS} PARENT_SCOPE)
endfunction()

compile_shader(vertex   ${CMAKE_CURRENT_SOURCE_DIR}/shaders/nv12.vert
               nv12_vert_spv.h nv12_vert_spv)
compile_shader(fragment ${CMAKE_CURRENT_SOURCE_DIR}/shaders/nv12.frag
               nv12_frag_spv.h nv12_frag_spv)

# HLSL -> DXIL, embedded the same way as the SPIR-V blobs above.
function(compile_hlsl PROFILE SRC OUT_HEADER VAR_NAME)
  set(DXIL ${SHADER_OUT_DIR}/${VAR_NAME}.dxil)

  add_custom_command(
    OUTPUT ${DXIL}
    COMMAND ${DXC} -T ${PROFILE} -E main -Fo ${DXIL} ${SRC}
    DEPENDS ${SRC}
    COMMENT "Compiling ${SRC} to DXIL"
  )

  add_custom_command(
    OUTPUT ${SHADER_OUT_DIR}/${OUT_HEADER}
    COMMAND ${CMAKE_COMMAND}
      -DINPUT=${DXIL}
      -DOUTPUT=${SHADER_OUT_DIR}/${OUT_HEADER}
      -DVAR_NAME=${VAR_NAME}
      -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_file.cmake
    DEPENDS ${DXIL}
    COMMENT "Embedding ${DXIL}"
  )

  list(APPEND SHADER_HEADERS ${SHADER_OUT_DIR}/${OUT_HEADER})
  set(SHADER_HEADERS ${SHADER_HEADERS} PARENT_SCOPE)
endfunction()

if(BLUESTAR_ENABLE_DXIL)
  compile_hlsl(vs_6_0 ${CMAKE_CURRENT_SOURCE_DIR}/shaders/nv12.vert.hlsl
               nv12_vert_dxil.h nv12_vert_dxil)
  compile_hlsl(ps_6_0 ${CMAKE_CURRENT_SOURCE_DIR}/shaders/nv12.frag.hlsl
               nv12_frag_dxil.h nv12_frag_dxil)
endif()

add_custom_target(shaders DEPENDS ${SHADER_HEADERS})

add_executable(
  bluestar_officer_frontend
  src/main.cpp
  src/Camera.cpp
  src/GpuShared.cpp
  src/Theme.cpp
  ${CAMERA_BACKEND_SOURCES}
  ${IMGUI_SOURCES}
)

add_dependencies(bluestar_officer_frontend shaders)

target_include_directories(
  bluestar_officer_frontend
  PRIVATE
    include/imgui
    include/imgui/backends
    include/bluestar_officer_frontend
    include/stb
    ${CMAKE_CURRENT_BINARY_DIR}/shaders
)

target_compile_definitions(
  bluestar_officer_frontend
  PRIVATE
    ${CAMERA_BACKEND_DEFINES}
    GST_USE_UNSTABLE_API
    $<$<BOOL:${BLUESTAR_ENABLE_DXIL}>:BLUESTAR_HAVE_DXIL=1>
    $<$<BOOL:${BLUESTAR_THEME_EDITOR}>:BLUESTAR_THEME_EDITOR=1>
)

target_compile_options(
  bluestar_officer_frontend
  PRIVATE
    ${GST_CFLAGS_OTHER}
    ${TIFF_CFLAGS_OTHER}
)

target_link_libraries(
  bluestar_officer_frontend
  PRIVATE
    ${BLUESTAR_SDL3_TARGET}
    nlohmann_json::nlohmann_json
    PkgConfig::GST
    PkgConfig::TIFF
    CURL::libcurl
)

set_target_properties(
  bluestar_officer_frontend
  PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED YES
    CXX_EXTENSIONS NO
)

# Windows looks for DLLs next to the .exe, so copy the ones CMake knows about
# (SDL3, plus any other imported shared targets). GStreamer is found through
# pkg-config rather than as a CMake target, so its DLLs are not covered here --
# add its bin directory to PATH instead, which its plugin loader needs anyway.
if(WIN32)
  add_custom_command(
    TARGET bluestar_officer_frontend POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
      $<TARGET_RUNTIME_DLLS:bluestar_officer_frontend>
      $<TARGET_FILE_DIR:bluestar_officer_frontend>
    COMMAND_EXPAND_LISTS
  )
endif()

install(
  TARGETS bluestar_officer_frontend
  RUNTIME DESTINATION bin
)