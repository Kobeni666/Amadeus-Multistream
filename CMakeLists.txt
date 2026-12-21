cmake_minimum_required(VERSION 3.28...3.30)

include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/common/bootstrap.cmake" NO_POLICY_SCOPE)

project(${_name} VERSION ${_version} LANGUAGES C CXX)

# amadeus needs the frontend API (docks, events) and Qt (UI). The options are kept
# for obs-plugintemplate compatibility, but turning them off is not supported.
option(ENABLE_FRONTEND_API "Use obs-frontend-api for UI functionality" ON)
option(ENABLE_QT "Use Qt functionality" ON)

if(NOT ENABLE_FRONTEND_API OR NOT ENABLE_QT)
  message(FATAL_ERROR "amadeus requires ENABLE_FRONTEND_API=ON and ENABLE_QT=ON")
endif()

include(compilerconfig)
include(defaults)
include(helpers)

add_library(${CMAKE_PROJECT_NAME} MODULE)

# libobs + obs-frontend-api: same targets on OBS 30, 31 and 32
find_package(libobs REQUIRED)
find_package(obs-frontend-api REQUIRED)
target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE OBS::libobs OBS::obs-frontend-api)

# Qt6 (the Qt shipped with OBS is used at runtime, nothing is bundled)
find_package(Qt6 REQUIRED COMPONENTS Core Widgets Network)
target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE Qt6::Core Qt6::Widgets Qt6::Network)
target_compile_options(
  ${CMAKE_PROJECT_NAME}
  PRIVATE $<$<CXX_COMPILER_ID:Clang,AppleClang>:-Wno-quoted-include-in-framework-header -Wno-comma>
)
set_target_properties(${CMAKE_PROJECT_NAME} PROPERTIES AUTOMOC ON AUTOUIC ON AUTORCC ON)

file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/BUILD_TAG" AMADEUS_BUILD_TAG LIMIT_COUNT 1)
if(NOT AMADEUS_BUILD_TAG)
  set(AMADEUS_BUILD_TAG "unknown")
endif()
target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE AMADEUS_BUILD_TAG="${AMADEUS_BUILD_TAG}")

target_compile_features(${CMAKE_PROJECT_NAME} PRIVATE cxx_std_20)
target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")

target_sources(
  ${CMAKE_PROJECT_NAME}
  PRIVATE
    src/plugin-main.cpp
    src/config/config-types.hpp
    src/config/config-serialization.hpp
    src/config/config-serialization.cpp
    src/config/config-manager.hpp
    src/config/config-manager.cpp
    src/util/obs-raii.hpp
    src/multistream/platform-presets.hpp
    src/multistream/encoder-catalog.hpp
    src/multistream/encoder-catalog.cpp
    src/multistream/stream-output.hpp
    src/multistream/stream-output.cpp
    src/multistream/output-manager.hpp
    src/multistream/output-manager.cpp
    src/ui/platform-icon.hpp
    src/ui/platform-icon.cpp
    src/ui/target-row.hpp
    src/ui/target-row.cpp
    src/ui/target-dialog.hpp
    src/ui/target-dialog.cpp
    src/ui/multistream-dock.hpp
    src/ui/multistream-dock.cpp
    src/vertical/transform-math.hpp
    src/vertical/transform-math.cpp
    src/vertical/vertical-engine.hpp
    src/vertical/vertical-engine.cpp
    src/vertical/vertical-outputs.hpp
    src/vertical/vertical-outputs.cpp
    src/vertical/vertical-integration.hpp
    src/vertical/vertical-integration.cpp
    src/ui/vertical-ui-common.hpp
    src/ui/icons.hpp
    src/ui/vertical-preview.hpp
    src/ui/vertical-preview.cpp
    src/ui/vertical-dialogs.hpp
    src/ui/vertical-dialogs.cpp
    src/ui/vertical-canvas-dock.hpp
    src/ui/vertical-canvas-dock.cpp
    src/ui/vertical-scenes-dock.hpp
    src/ui/vertical-scenes-dock.cpp
    src/ui/vertical-sources-dock.hpp
    src/ui/vertical-sources-dock.cpp
    src/ui/dock-manager.hpp
    src/ui/dock-manager.cpp
    src/ui/transitions-dock.hpp
    src/ui/transitions-dock.cpp
    src/ui/chat-url.hpp
    src/ui/chat-dock.hpp
    src/ui/chat-dock.cpp
    src/ui/main-transitions.hpp
    src/ui/main-transitions.cpp
    src/ui/main-canvas-dock.hpp
    src/ui/main-canvas-dock.cpp
    src/ui/workspace-bar.hpp
    src/ui/workspace-bar.cpp
    src/third_party/obs-browser/browser-panel.hpp
)

set_target_properties_plugin(${CMAKE_PROJECT_NAME} PROPERTIES OUTPUT_NAME ${_name})
