cmake_minimum_required(VERSION 3.20)

project(RenderEngine LANGUAGES CXX)

if(NOT WIN32)
    message(FATAL_ERROR "RenderEngine requires Windows and DirectX 12.")
endif()

set(CMAKE_CXX_STANDARD 14)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(RENDERENGINE_ROOT "${CMAKE_CURRENT_LIST_DIR}" CACHE PATH
    "Root directory of the RenderEngine sources")
set(RENDERENGINE_EXTERNAL_ROOT
    "${RENDERENGINE_ROOT}/vcpkg_installed/x64-windows"
    CACHE PATH "Root directory of vcpkg-installed libraries")
list(PREPEND CMAKE_PREFIX_PATH "${RENDERENGINE_EXTERNAL_ROOT}")

find_package(assimp CONFIG REQUIRED)
find_package(directx-headers CONFIG REQUIRED)
find_package(directxtk12 CONFIG REQUIRED)
find_package(directxtex CONFIG REQUIRED)

set(RENDERENGINE_APPLICATION_SOURCES
    "${RENDERENGINE_ROOT}/RenderEngine/Application/App.cpp"
    "${RENDERENGINE_ROOT}/RenderEngine/Application/Main.cpp"
    "${RENDERENGINE_ROOT}/RenderEngine/Application/Window.cpp"
)

set(RENDERENGINE_APPLICATION_HEADERS
    "${RENDERENGINE_ROOT}/RenderEngine/Application/App.h"
    "${RENDERENGINE_ROOT}/RenderEngine/Application/RenderConfig.h"
    "${RENDERENGINE_ROOT}/RenderEngine/Application/Window.h"
)

set(RENDERENGINE_RENDERER_SOURCES
    "${RENDERENGINE_ROOT}/RenderEngine/Renderer/DXRenderer.cpp"
)

set(RENDERENGINE_RENDERER_HEADERS
    "${RENDERENGINE_ROOT}/RenderEngine/Renderer/DXMaterial.h"
    "${RENDERENGINE_ROOT}/RenderEngine/Renderer/DXRenderer.h"
    "${RENDERENGINE_ROOT}/RenderEngine/Renderer/PipelineKey.h"
)

set(RENDERENGINE_RESOURCE_SOURCES
    "${RENDERENGINE_ROOT}/RenderEngine/Resource/FileUtil.cpp"
    "${RENDERENGINE_ROOT}/RenderEngine/Resource/ResourceManager.cpp"
)

set(RENDERENGINE_RESOURCE_HEADERS
    "${RENDERENGINE_ROOT}/RenderEngine/Resource/FileUtil.h"
    "${RENDERENGINE_ROOT}/RenderEngine/Resource/ResourceManager.h"
)

set(RENDERENGINE_SCENE_SOURCES
    "${RENDERENGINE_ROOT}/RenderEngine/Scene/Object_win.cpp"
    "${RENDERENGINE_ROOT}/RenderEngine/Scene/Scene.cpp"
)

set(RENDERENGINE_SCENE_HEADERS
    "${RENDERENGINE_ROOT}/RenderEngine/Scene/Camera.h"
    "${RENDERENGINE_ROOT}/RenderEngine/Scene/Light.h"
    "${RENDERENGINE_ROOT}/RenderEngine/Scene/Object_win.h"
    "${RENDERENGINE_ROOT}/RenderEngine/Scene/Scene.h"
)

set(RENDERENGINE_SOURCES
    ${RENDERENGINE_APPLICATION_SOURCES}
    ${RENDERENGINE_RENDERER_SOURCES}
    ${RENDERENGINE_RESOURCE_SOURCES}
    ${RENDERENGINE_SCENE_SOURCES}
)

set(RENDERENGINE_HEADERS
    ${RENDERENGINE_APPLICATION_HEADERS}
    ${RENDERENGINE_RENDERER_HEADERS}
    ${RENDERENGINE_RESOURCE_HEADERS}
    ${RENDERENGINE_SCENE_HEADERS}
)

set(RENDERENGINE_SHADERS
    "${RENDERENGINE_ROOT}/RenderEngine/Shaders/BasicLightingPS.hlsl"
    "${RENDERENGINE_ROOT}/RenderEngine/Shaders/BasicLightingVS.hlsl"
    "${RENDERENGINE_ROOT}/RenderEngine/Shaders/SimplePS.hlsl"
    "${RENDERENGINE_ROOT}/RenderEngine/Shaders/SimpleTexPS.hlsl"
    "${RENDERENGINE_ROOT}/RenderEngine/Shaders/SimpleTexVS.hlsl"
    "${RENDERENGINE_ROOT}/RenderEngine/Shaders/SimpleVS.hlsl"
)

add_executable(RenderEngine
    ${RENDERENGINE_SOURCES}
    ${RENDERENGINE_HEADERS}
    ${RENDERENGINE_SHADERS}
)

set_source_files_properties(${RENDERENGINE_SHADERS}
    PROPERTIES HEADER_FILE_ONLY TRUE
)

target_include_directories(RenderEngine PRIVATE
    "${RENDERENGINE_ROOT}/RenderEngine"
    "${RENDERENGINE_EXTERNAL_ROOT}/include/directx"
)

target_compile_definitions(RenderEngine PRIVATE
    NOMINMAX
    WIN32_LEAN_AND_MEAN
    UNICODE
    _UNICODE
    $<$<CONFIG:Debug>:_DEBUG>
    $<$<CONFIG:Release>:NDEBUG>
)

target_compile_options(RenderEngine PRIVATE
    /W3
    /sdl
    /permissive-
)

set_target_properties(RenderEngine PROPERTIES
    WIN32_EXECUTABLE FALSE
    VS_DEBUGGER_WORKING_DIRECTORY "$<TARGET_FILE_DIR:RenderEngine>"
)

target_link_libraries(RenderEngine PRIVATE
    d3d12
    dxgi
    dxguid
    d3dcompiler
    Shlwapi
    assimp::assimp
    Microsoft::DirectX-Headers
    Microsoft::DirectXTK12
    Microsoft::DirectXTex
)

file(GLOB WINDOWS_SDK_BIN_DIRS
    "C:/Program Files (x86)/Windows Kits/10/bin/*/x64"
)

find_program(FXC_EXECUTABLE
    NAMES fxc fxc.exe
    HINTS
        "$ENV{WindowsSdkDir}/bin/$ENV{WindowsSDKVersion}/x64"
        ${WINDOWS_SDK_BIN_DIRS}
)

if(NOT FXC_EXECUTABLE)
    message(FATAL_ERROR
        "fxc.exe was not found. Install the Windows SDK or set FXC_EXECUTABLE.")
endif()

set(RENDERENGINE_SHADER_OUTPUTS)
foreach(SHADER IN LISTS RENDERENGINE_SHADERS)
    if(SHADER MATCHES "VS\\.hlsl$")
        set(SHADER_PROFILE vs_5_0)
    else()
        set(SHADER_PROFILE ps_5_0)
    endif()

    get_filename_component(SHADER_NAME "${SHADER}" NAME_WE)
    set(SHADER_OUTPUT
        "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>/${SHADER_NAME}.cso")
    add_custom_command(TARGET RenderEngine POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E make_directory
            "$<TARGET_FILE_DIR:RenderEngine>"
        COMMAND "${FXC_EXECUTABLE}"
            /nologo
            /T "${SHADER_PROFILE}"
            /E main
            /Fo "$<TARGET_FILE_DIR:RenderEngine>/${SHADER_NAME}.cso"
            "${SHADER}"
        DEPENDS "${SHADER}"
        VERBATIM
    )
    list(APPEND RENDERENGINE_SHADER_OUTPUTS "${SHADER_OUTPUT}")
endforeach()

source_group("Application" FILES
    ${RENDERENGINE_APPLICATION_SOURCES}
    ${RENDERENGINE_APPLICATION_HEADERS}
)
source_group("Renderer" FILES
    ${RENDERENGINE_RENDERER_SOURCES}
    ${RENDERENGINE_RENDERER_HEADERS}
)
source_group("Resource" FILES
    ${RENDERENGINE_RESOURCE_SOURCES}
    ${RENDERENGINE_RESOURCE_HEADERS}
)
source_group("Scene" FILES
    ${RENDERENGINE_SCENE_SOURCES}
    ${RENDERENGINE_SCENE_HEADERS}
)
source_group("Shaders" FILES ${RENDERENGINE_SHADERS})
