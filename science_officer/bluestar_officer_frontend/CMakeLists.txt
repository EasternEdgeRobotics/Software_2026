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

find_program(GLSLC glslc REQUIRED)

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

add_custom_target(shaders DEPENDS ${SHADER_HEADERS})

add_executable(
  bluestar_officer_frontend
  src/main.cpp
  src/Camera.cpp
  src/GpuShared.cpp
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

install(
  TARGETS bluestar_officer_frontend
  RUNTIME DESTINATION bin
)