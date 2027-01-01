cmake_minimum_required(VERSION 4.2.0)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

project(vulkan_render)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# ===== Build type configuration =====
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Debug CACHE STRING "Build type" FORCE)
endif()
set(CMAKE_CONFIGURATION_TYPES "Debug;Release" CACHE STRING "Configurations" FORCE)

if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
    # Debug/Release compiler flags
    set(CMAKE_CXX_FLAGS_DEBUG   "-g -O0 "                 CACHE STRING "Flags for Debug"   FORCE)
    set(CMAKE_CXX_FLAGS_RELEASE "-O2 -DNDEBUG"                     CACHE STRING "Flags for Release" FORCE)
    set(CMAKE_C_FLAGS_DEBUG     "-g -O0 "                 CACHE STRING "C Flags Debug"     FORCE)
    set(CMAKE_C_FLAGS_RELEASE   "-O2 -DNDEBUG"                     CACHE STRING "C Flags Release"   FORCE)
endif()

find_package(Vulkan REQUIRED)
find_package(glfw3 REQUIRED)
find_package(KTX REQUIRED)
find_package(glm OPTIONAL)
find_program(SLANGC_COMPILER slangc REQUIRED)

# ==== link third-party ====
set(IMGUI_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third-party/imgui")

file(GLOB_RECURSE SRC_LIST 
    "${PROJECT_SOURCE_DIR}/src/*.cpp"
    "${PROJECT_SOURCE_DIR}/src/*.cc"
    "${PROJECT_SOURCE_DIR}/src/*.c" 
    "${PROJECT_SOURCE_DIR}/res/version.rc"
)

add_executable(
    main
    ${SRC_LIST}
    ${IMGUI_DIR}/imgui.cpp
    ${IMGUI_DIR}/imgui_draw.cpp
    ${IMGUI_DIR}/imgui_tables.cpp
    ${IMGUI_DIR}/imgui_widgets.cpp
    ${IMGUI_DIR}/backends/imgui_impl_glfw.cpp
    ${IMGUI_DIR}/backends/imgui_impl_vulkan.cpp
    src/scene/primitive_batching.cpp
    src/scene/primitive_batching.hpp
)
# KTX::ktx propagates -D_DEBUG in Debug builds, which triggers spirv_reflect.c's
# _CRTDBG_MAP_ALLOC mapping (calloc -> _calloc_dbg). MinGW's UCRT has no such
# symbols, so undefine _DEBUG for this file only.
set_source_files_properties(src/extern/spirv_reflect.c PROPERTIES COMPILE_OPTIONS "-U_DEBUG")
# tiny_gltf_v3.c is compiled as its own translation unit; the filesystem feature
# must be enabled there for tg3_parse_file (and external .bin buffers) to work.
set_source_files_properties(src/extern/tiny_gltf_v3.c PROPERTIES COMPILE_DEFINITIONS "TINYGLTF3_ENABLE_FS")

function(add_slang_shaders TARGET SOURCE OUT)

    get_filename_component(SOURCE_ABS "${SOURCE}" ABSOLUTE)
    get_filename_component(OUT_ABS "${OUT}" ABSOLUTE)
    set(DEPFILE "${CMAKE_CURRENT_BINARY_DIR}/${TARGET}.d")

    add_custom_command(OUTPUT ${OUT_ABS}
        COMMAND ${SLANGC_COMPILER} -std 2026 ${SOURCE_ABS} -target spirv -profile spirv_1_4
                -emit-spirv-directly -fvk-use-entrypoint-name
                -I ${CMAKE_CURRENT_SOURCE_DIR}/shaders/modules
                -depfile "${DEPFILE}" -o ${OUT_ABS}
        DEPENDS ${SOURCE_ABS} ${SLANGC_COMPILER}
        DEPFILE "${DEPFILE}"
        COMMENT "Compiling Slang shader ${SOURCE}"
        VERBATIM)
    add_custom_target(${TARGET} ALL DEPENDS ${OUT_ABS})
    add_dependencies(main ${TARGET})
endfunction()

# Each pipeline family owns its shader directory; app::Config points at the SPIR-V.
add_slang_shaders(CompileRasterShaders  shaders/raster/shader.slang    shaders/raster/slang.spv)
add_slang_shaders(CompileSkyboxShaders  shaders/scene/skybox.slang     shaders/scene/skybox.spv)
add_slang_shaders(CompileComputeShaders shaders/compute/compute.slang  shaders/compute/compute.spv)
add_slang_shaders(CompileIblShaders     shaders/compute/ibl.slang      shaders/compute/ibl.spv)
add_slang_shaders(CompileTonemapShaders shaders/post_process/tonemap.slang shaders/post_process/tonemap.spv)
add_slang_shaders(CompileUiShaders shaders/ui/overlay.slang shaders/ui/overlay.spv)

target_compile_definitions(main 
    PUBLIC SPIRV_REFLECT_USE_SYSTEM_SPIRV_H
    PRIVATE VULKAN_HPP_HANDLE_ERROR_OUT_OF_DATE_AS_SUCCESS 
    PRIVATE GLM_FORCE_DEPTH_ZERO_TO_ONE
)

set_target_properties(main PROPERTIES 
    RUNTIME_OUTPUT_DIRECTORY ${PROJECT_SOURCE_DIR}/bin
)
if(WIN32)
    set_target_properties(main PROPERTIES WIN32_EXECUTABLE TRUE)
endif()

target_link_libraries(
    main
    PRIVATE
    Vulkan::Vulkan
    KTX::ktx
    glfw
)

target_include_directories(
    main
    PRIVATE
    ${PROJECT_SOURCE_DIR}/src
    ${Vulkan_INCLUDE_DIRS}
    ${GLFW3_INCLUDE_DIRS}
    ${GLM_INCLUDE_DIRS}
    ${IMGUI_DIR}
    ${IMGUI_DIR}/backends
)

# ===== Self-contained bin/: app-local runtime DLLs =====
# The UCRT64-built exe must not resolve libstdc++/libgcc/libwinpthread (or
# glfw3) from a foreign toolchain earlier on PATH (mingw64 builds are
# MSVCRT-based and cause STATUS_ENTRYPOINT_NOT_FOUND at load).
get_filename_component(MINGW_BIN_DIR "${CMAKE_CXX_COMPILER}" DIRECTORY)
foreach(dll
        libstdc++-6.dll
        libgcc_s_seh-1.dll
        libwinpthread-1.dll
        glfw3.dll)
    if(EXISTS "${MINGW_BIN_DIR}/${dll}")
        add_custom_command(TARGET main POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "${MINGW_BIN_DIR}/${dll}" $<TARGET_FILE_DIR:main>
            COMMENT "Copying runtime DLL: ${dll}")
    endif()
endforeach()

