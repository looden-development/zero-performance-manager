#
# SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
#
# SPDX-License-Identifier: MIT
#

cmake_minimum_required(VERSION 3.31)

project(zero-performance-manager VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POLICY_VERSION_MINIMUM 3.5)

include(CTest)
option(ZPM_TELEMETRY_ONLY "Build the telemetry library and tests without the GUI" OFF)

add_library(zpm_telemetry STATIC
    src/model/telemetry.cpp
    src/model/energy.cpp
    src/platform/linux_telemetry.cpp
    src/platform/mock_telemetry.cpp
)
target_include_directories(zpm_telemetry PUBLIC src/model src/platform)

if(BUILD_TESTING AND NOT CMAKE_CROSSCOMPILING)
    add_test(NAME launcher_icon COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/validate-launcher-icon.cmake)
    add_test(NAME reject_wrong_launcher_icon COMMAND ${CMAKE_COMMAND}
        -DICON=${CMAKE_CURRENT_SOURCE_DIR}/assets/images/zero-performance-manager_80.png
        -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/validate-launcher-icon.cmake)
    set_tests_properties(reject_wrong_launcher_icon PROPERTIES WILL_FAIL TRUE)
    add_executable(zpm_energy_test tests/energy_test.cpp)
    target_link_libraries(zpm_energy_test PRIVATE zpm_telemetry)
    add_test(NAME energy_model COMMAND zpm_energy_test)
    add_executable(zpm_telemetry_tests
        tests/telemetry_test.cpp
        src/view/screens/monitor_presentation.cpp
    )
    target_include_directories(zpm_telemetry_tests PRIVATE src/view/screens)
    target_link_libraries(zpm_telemetry_tests PRIVATE zpm_telemetry)
    foreach(test_case IN ITEMS parsing missing_sensors history memory mock cpu_colors history_aggregation history_gaps temperature thermal_zones battery_gauge charge_time)
        add_test(NAME ${test_case}
                 COMMAND zpm_telemetry_tests ${test_case} "${CMAKE_CURRENT_BINARY_DIR}")
    endforeach()
endif()

if(ZPM_TELEMETRY_ONLY)
    return()
endif()

# CMake configure options

# USE_DESKTOP: whether to build desktop emulator, useful when you want preview with LVGL simulator
# For instance, '-DUSE_DESKTOP=OFF' suggest building for CM0
set(USE_DESKTOP ON CACHE BOOL "Build the desktop emulator target with LVGL SDL support")
set(APP_NAME "${PROJECT_NAME}" CACHE STRING "Application name used for installed asset lookup")
set(APP_ASSETS_ROOT "" CACHE PATH "Optional runtime assets root. Expected subdirectories include fonts/")
set(APP_CONFIG_FILE "" CACHE FILEPATH "Application config file; defaults to the repository file on desktop and /etc/zero-performance-manager.conf on device")
set(APP_KEY_INPUT_DEVICE "" CACHE STRING "Optional Linux evdev keyboard/keypad device path, e.g. /dev/input/event0")
set(APP_FRAMEBUFFER_DEVICE "/dev/fb0" CACHE STRING "Linux framebuffer device path used by embedded builds")
set(APP_DRM_DEVICE "/dev/dri/card0" CACHE STRING "Linux DRM device path used when APP_USE_DRM=ON")
set(APP_DRM_CONNECTOR_ID "-1" CACHE STRING "DRM connector id used when APP_USE_DRM=ON; -1 auto-selects")
set(APP_USE_DRM OFF CACHE BOOL "Enable LVGL Linux DRM/KMS backend for embedded Linux builds")
set(CM0_ALLOW_FETCH_DEPS ON CACHE BOOL "Allow downloading missing CM0 BSP/dependencies during cross builds")
# Export compile commands
# Used for IDE IntelliSense
set(CMAKE_EXPORT_COMPILE_COMMANDS ON CACHE BOOL "Export compile_commands.json" FORCE)

if(NOT APP_CONFIG_FILE)
    if(USE_DESKTOP)
        set(APP_CONFIG_FILE "${CMAKE_CURRENT_SOURCE_DIR}/config/zero-performance-manager.conf")
    else()
        set(APP_CONFIG_FILE "/etc/zero-performance-manager.conf")
    endif()
endif()


include(FetchContent)


# lvgl - main ui framework
set(CONFIG_LV_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(CONFIG_LV_BUILD_DEMOS    OFF CACHE BOOL "" FORCE)
set(LV_BUILD_CONF_PATH "${PROJECT_SOURCE_DIR}/src/config/lv_conf.h" CACHE PATH "" FORCE)

# Manually download LVGL dependencies
FetchContent_Declare(
    lvgl
    GIT_REPOSITORY https://github.com/lvgl/lvgl.git
    GIT_TAG        v9.5.0
    GIT_SHALLOW    TRUE
)
FetchContent_GetProperties(lvgl)
if(NOT lvgl_POPULATED)
    if(POLICY CMP0169)
        cmake_policy(PUSH)
        cmake_policy(SET CMP0169 OLD)
    endif()
    FetchContent_Populate(lvgl)
    if(POLICY CMP0169)
        cmake_policy(POP)
    endif()
endif()
add_subdirectory("${lvgl_SOURCE_DIR}" "${lvgl_BINARY_DIR}" EXCLUDE_FROM_ALL)
set(LVGL_SOURCE_DIR "${lvgl_SOURCE_DIR}")
get_filename_component(LVGL_INCLUDE_PARENT "${LVGL_SOURCE_DIR}" DIRECTORY)

# other misc dependencies
# desktop builds
if(USE_DESKTOP)
    message(STATUS "Configuring DESKTOP build")

    # =========================
    # PNG
    # =========================
    find_package(PNG REQUIRED)

    # =========================
    # JPEG (platform abstraction handled by package manager)
    # =========================
    find_package(JPEG REQUIRED)

    if(TARGET libjpeg-turbo::libjpeg-turbo)
        set(JPEG_TARGET libjpeg-turbo::libjpeg-turbo)
    elseif(TARGET JPEG::JPEG)
        set(JPEG_TARGET JPEG::JPEG)
    else()
        message(FATAL_ERROR "No JPEG provider found")
    endif()

    # =========================
    # Freetype
    # =========================

    find_package(Freetype REQUIRED)
    # =========================
    # SDL2
    # =========================
    find_package(SDL2 CONFIG REQUIRED)

    # =========================
    # fmt
    # =========================
    find_package(fmt CONFIG REQUIRED)

    # =========================
    # ZLIB
    # =========================
    find_package(ZLIB REQUIRED)

    # =========================
    # Link safely
    # =========================
    set(LVGL_DESKTOP_DEPS
        ZLIB::ZLIB
        PNG::PNG
        ${JPEG_TARGET}
        Freetype::Freetype
        SDL2::SDL2
    )

    foreach(dep IN LISTS LVGL_DESKTOP_DEPS)
        if(TARGET ${dep})
            target_link_libraries(lvgl PUBLIC ${dep})
        endif()
    endforeach()

    if(SDL2_FOUND AND NOT TARGET SDL2::SDL2)
        target_include_directories(lvgl PUBLIC ${SDL2_INCLUDE_DIRS})
        target_link_libraries(lvgl PUBLIC ${SDL2_LIBRARIES})
    endif()

    target_compile_definitions(lvgl PUBLIC USE_DESKTOP=1)
    
    if(MSVC)
        target_compile_options(lvgl PUBLIC /utf-8)
    endif()

# Cross builds
# This search individual dependencies from the BSP folder
# and add to the target
# this may not be the good way...
else()
    message(STATUS "Configuring CM0/aarch64 Linux build")

    if(NOT CM0_SDK_ROOT OR NOT EXISTS "${CM0_SDK_ROOT}")
        message(FATAL_ERROR
            "CM0 SDK sysroot not found or invalid.\n"
            "The cp0 toolchain should download the BSP before project() runs, "
            "or configure with -DCM0_SDK_ROOT=<path_to_sdk_sysroot>."
        )
    endif()

    if(CMAKE_SYSROOT)
        set(CM0_SYSROOT "${CMAKE_SYSROOT}")
    else()
        set(CM0_SYSROOT "${CM0_SDK_ROOT}")
    endif()
    if(NOT CM0_MULTIARCH)
        set(CM0_MULTIARCH "aarch64-linux-gnu")
    endif()
    message(STATUS "Using CM0 SDK root: ${CM0_SDK_ROOT}")
    message(STATUS "Using CM0 dependency root: ${CM0_SYSROOT}")

    set(CM0_INCLUDE_HINTS
        "${CM0_SYSROOT}/usr/include/${CM0_MULTIARCH}"
        "${CM0_SYSROOT}/usr/include"
        "${CM0_SYSROOT}/usr/local/include"
        "${CM0_SYSROOT}/include/${CM0_MULTIARCH}"
        "${CM0_SYSROOT}/include"
    )
    set(CM0_LIBRARY_HINTS
        "${CM0_SYSROOT}/usr/lib/${CM0_MULTIARCH}"
        "${CM0_SYSROOT}/usr/lib"
        "${CM0_SYSROOT}/usr/local/lib/${CM0_MULTIARCH}"
        "${CM0_SYSROOT}/usr/local/lib"
        "${CM0_SYSROOT}/lib/${CM0_MULTIARCH}"
        "${CM0_SYSROOT}/lib"
    )

    function(cm0_find_header out_var header_name)
        find_path(${out_var}
            NAMES ${header_name}
            HINTS ${ARGN}
            NO_DEFAULT_PATH
        )
        set(${out_var} "${${out_var}}" PARENT_SCOPE)
    endfunction()

    function(cm0_find_library out_var)
        find_library(${out_var}
            NAMES ${ARGN}
            HINTS ${CM0_LIBRARY_HINTS}
            NO_DEFAULT_PATH
        )
        set(${out_var} "${${out_var}}" PARENT_SCOPE)
    endfunction()

    function(cm0_add_imported_library target_name library_path include_dirs)
        if(NOT TARGET ${target_name})
            add_library(${target_name} UNKNOWN IMPORTED)
            set_target_properties(${target_name} PROPERTIES
                IMPORTED_LOCATION "${library_path}"
                INTERFACE_INCLUDE_DIRECTORIES "${include_dirs}"
            )
        endif()
    endfunction()

    # Display backend, DRM is optional. All lookups stay inside the BSP sysroot.
    if(APP_USE_DRM)
        cm0_find_header(DRM_XF86_INCLUDE_DIR xf86drm.h
            "${CM0_SYSROOT}/usr/include"
            "${CM0_SYSROOT}/usr/include/libdrm"
        )
        cm0_find_header(DRM_XF86_MODE_INCLUDE_DIR xf86drmMode.h
            "${CM0_SYSROOT}/usr/include"
            "${CM0_SYSROOT}/usr/include/libdrm"
        )
        cm0_find_header(DRM_MODE_INCLUDE_DIR drm.h
            "${CM0_SYSROOT}/usr/include/drm"
            "${CM0_SYSROOT}/usr/include/libdrm"
            "${CM0_SYSROOT}/usr/include"
        )
        cm0_find_library(DRM_LIBRARY drm drm.so.2)

        if(NOT DRM_XF86_INCLUDE_DIR
           OR NOT DRM_XF86_MODE_INCLUDE_DIR
           OR NOT DRM_MODE_INCLUDE_DIR
           OR NOT DRM_LIBRARY)
            message(FATAL_ERROR
                "APP_USE_DRM=ON but libdrm headers/library were not found in BSP sysroot.\n"
                "Provide them in ${CM0_SYSROOT} or disable with -DAPP_USE_DRM=OFF."
            )
        endif()
        cm0_add_imported_library(CM0::DRM "${DRM_LIBRARY}"
            "${DRM_XF86_INCLUDE_DIR};${DRM_XF86_MODE_INCLUDE_DIR};${DRM_MODE_INCLUDE_DIR}"
        )
        message(STATUS "CM0 DRM display support enabled")
    endif()

    cm0_find_header(FREETYPE_INCLUDE_DIR ft2build.h
        "${CM0_SYSROOT}/usr/include/freetype2"
        "${CM0_SYSROOT}/usr/include"
    )
    cm0_find_library(FREETYPE_LIBRARY freetype)
    if(NOT FREETYPE_INCLUDE_DIR OR NOT FREETYPE_LIBRARY)
        message(FATAL_ERROR "Missing Freetype header/library in BSP sysroot: ${CM0_SYSROOT}")
    endif()
    cm0_add_imported_library(CM0::Freetype "${FREETYPE_LIBRARY}" "${FREETYPE_INCLUDE_DIR}")

    cm0_find_header(PNG_INCLUDE_DIR png.h
        "${CM0_SYSROOT}/usr/include/libpng16"
        "${CM0_SYSROOT}/usr/include/libpng"
        "${CM0_SYSROOT}/usr/include"
    )
    cm0_find_library(PNG_LIBRARY png16 png)
    if(NOT PNG_INCLUDE_DIR OR NOT PNG_LIBRARY)
        message(FATAL_ERROR "Missing PNG header/library in BSP sysroot: ${CM0_SYSROOT}")
    endif()
    cm0_add_imported_library(CM0::PNG "${PNG_LIBRARY}" "${PNG_INCLUDE_DIR}")

    cm0_find_header(JPEG_INCLUDE_DIR jpeglib.h
        "${CM0_SYSROOT}/usr/include"
    )
    cm0_find_library(JPEG_LIBRARY jpeg)
    if(NOT JPEG_INCLUDE_DIR OR NOT JPEG_LIBRARY)
        message(FATAL_ERROR "Missing JPEG header/library in BSP sysroot: ${CM0_SYSROOT}")
    endif()
    cm0_add_imported_library(CM0::JPEG "${JPEG_LIBRARY}" "${JPEG_INCLUDE_DIR}")

    cm0_find_header(ZLIB_INCLUDE_DIR zlib.h
        "${CM0_SYSROOT}/usr/include"
    )
    cm0_find_library(ZLIB_LIBRARY z)
    if(NOT ZLIB_INCLUDE_DIR OR NOT ZLIB_LIBRARY)
        message(FATAL_ERROR "Missing ZLIB header/library in BSP sysroot: ${CM0_SYSROOT}")
    endif()
    cm0_add_imported_library(ZLIB::ZLIB "${ZLIB_LIBRARY}" "${ZLIB_INCLUDE_DIR}")

    set(CM0_MULTIARCH_INCLUDE_DIRS)
    foreach(CM0_INCLUDE_DIR IN ITEMS
            "${CM0_SYSROOT}/usr/include/${CM0_MULTIARCH}"
            "${CM0_SYSROOT}/include/${CM0_MULTIARCH}")
        if(EXISTS "${CM0_INCLUDE_DIR}/bits/timesize.h" OR EXISTS "${CM0_INCLUDE_DIR}/bits/wordsize.h")
            list(APPEND CM0_MULTIARCH_INCLUDE_DIRS "${CM0_INCLUDE_DIR}")
            message(STATUS "Found multiarch include: ${CM0_INCLUDE_DIR}")
        endif()
    endforeach()
    list(REMOVE_DUPLICATES CM0_MULTIARCH_INCLUDE_DIRS)

    cm0_find_header(FMT_INCLUDE_DIR fmt/format.h
        "${CM0_SYSROOT}/usr/include"
    )
    cm0_find_library(FMT_LIBRARY fmt libfmt.so.10 libfmt.so.10.1.0)
    if(FMT_INCLUDE_DIR AND FMT_LIBRARY)
        cm0_add_imported_library(fmt::fmt "${FMT_LIBRARY}" "${FMT_INCLUDE_DIR}")
    elseif(CM0_ALLOW_FETCH_DEPS)
        message(STATUS "Missing fmt in BSP sysroot, fetching from GitHub because CM0_ALLOW_FETCH_DEPS=ON")
        FetchContent_Declare(
            fmt
            GIT_REPOSITORY https://github.com/fmtlib/fmt.git
            GIT_TAG        10.1.1
            GIT_SHALLOW    TRUE
        )
        set(FMT_INSTALL OFF CACHE BOOL "Disable fmt install rules for app packages" FORCE)
        set(FMT_TEST OFF CACHE BOOL "Disable fmt tests" FORCE)
        set(FMT_DOC OFF CACHE BOOL "Disable fmt docs" FORCE)
        FetchContent_MakeAvailable(fmt)
        if(TARGET fmt)
            target_include_directories(fmt SYSTEM BEFORE PRIVATE ${CM0_MULTIARCH_INCLUDE_DIRS})
        endif()
        if(TARGET fmt AND NOT TARGET fmt::fmt)
            add_library(fmt::fmt ALIAS fmt)
        endif()
    else()
        message(FATAL_ERROR
            "Missing fmt header/library in BSP sysroot: ${CM0_SYSROOT}\n"
            "Install/copy fmt into the BSP, or reconfigure with -DCM0_ALLOW_FETCH_DEPS=ON."
        )
    endif()

    set_target_properties(CM0::PNG PROPERTIES INTERFACE_LINK_LIBRARIES ZLIB::ZLIB)
    set_target_properties(CM0::Freetype PROPERTIES INTERFACE_LINK_LIBRARIES "CM0::PNG;ZLIB::ZLIB")

    cm0_find_library(PTHREAD_LIBRARY pthread libpthread.so.0 libpthread.a)
    cm0_find_library(M_LIBRARY m libm.so libm.so.6 libm.a)
    if(NOT PTHREAD_LIBRARY)
        message(FATAL_ERROR "Missing pthread library in BSP sysroot: ${CM0_SYSROOT}")
    endif()
    if(NOT M_LIBRARY)
        message(FATAL_ERROR "Missing math library in BSP sysroot: ${CM0_SYSROOT}")
    endif()

    set(PLATFORM_INCLUDE_DIR ${CM0_MULTIARCH_INCLUDE_DIRS})
    set(PLATFORM_LIBS ${PTHREAD_LIBRARY} ${M_LIBRARY})

    set(LVGL_INCLUDE_DIR
        ${FREETYPE_INCLUDE_DIR}
        ${PNG_INCLUDE_DIR}
        ${JPEG_INCLUDE_DIR}
        ${ZLIB_INCLUDE_DIR}
    )
    set(LVGL_LIBS
        CM0::Freetype
        CM0::PNG
        CM0::JPEG
        ZLIB::ZLIB
    )
    if(APP_USE_DRM)
        list(APPEND LVGL_INCLUDE_DIR
            ${DRM_XF86_INCLUDE_DIR}
            ${DRM_XF86_MODE_INCLUDE_DIR}
            ${DRM_MODE_INCLUDE_DIR}
        )
        list(APPEND LVGL_LIBS CM0::DRM)
    endif()

    list(REMOVE_DUPLICATES PLATFORM_INCLUDE_DIR)
    list(REMOVE_DUPLICATES PLATFORM_LIBS)
    list(REMOVE_DUPLICATES LVGL_INCLUDE_DIR)
    list(REMOVE_DUPLICATES LVGL_LIBS)

    target_compile_definitions(lvgl
        PUBLIC
            USE_DESKTOP=0
            APP_USE_DRM=$<BOOL:${APP_USE_DRM}>
    )

    # fix: issue of compiling lvgl on gcc >= 15.0
    if (CMAKE_C_COMPILER_ID STREQUAL "GNU")
        # GCC version is available in CMAKE_C_COMPILER_VERSION
        if (CMAKE_C_COMPILER_VERSION VERSION_GREATER_EQUAL 15.0)
            target_compile_options(lvgl PRIVATE -Wno-stringop-overflow)
        endif()
    endif()

    target_include_directories(lvgl
        PUBLIC
            ${LVGL_INCLUDE_DIR}
            ${PLATFORM_INCLUDE_DIR}
    )

    target_link_libraries(lvgl
        PUBLIC
            ${LVGL_LIBS}
            ${PLATFORM_LIBS}
    )

endif()



# ====================================================
# Platform sources
# ====================================================
# Create application platform sources and static library
add_library(zpm_cpu_profiles STATIC src/cpufreq/profiles.cpp)
target_include_directories(zpm_cpu_profiles PUBLIC src/cpufreq)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_library(zpm_videomem STATIC src/videomem/config.cpp src/videomem/update.cpp)
    target_include_directories(zpm_videomem PUBLIC src/videomem)
    add_executable(zpm-videomem src/videomem/main.cpp)
    target_link_libraries(zpm-videomem PRIVATE zpm_videomem)
    if(BUILD_TESTING AND NOT CMAKE_CROSSCOMPILING)
        add_executable(zpm_videomem_test tests/videomem_test.cpp)
        target_link_libraries(zpm_videomem_test PRIVATE zpm_videomem)
        target_link_options(zpm_videomem_test PRIVATE -Wl,--wrap=fsync,--wrap=syncfs,--wrap=renameat,--wrap=write)
        foreach(suite IN ITEMS arguments syntax platform transaction failures lock)
            add_test(NAME videomem_${suite} COMMAND zpm_videomem_test ${suite})
        endforeach()
    endif()
    add_library(zpm_boot_store STATIC src/boot/boot_store.cpp)
    target_include_directories(zpm_boot_store PUBLIC src/boot)
    target_link_libraries(zpm_boot_store PUBLIC zpm_cpu_profiles)
endif()
if(USE_DESKTOP)
    target_sources(zpm_cpu_profiles PRIVATE src/cpufreq/mock_policy.cpp)
else()
    target_sources(zpm_cpu_profiles PRIVATE src/cpufreq/linux_policy.cpp)
    add_executable(zpm-boot-config src/boot/config_main.cpp)
    add_executable(zpm-boot-start src/boot/startup_main.cpp)
    target_link_libraries(zpm-boot-config PRIVATE zpm_boot_store)
    target_link_libraries(zpm-boot-start PRIVATE zpm_boot_store)
    add_executable(zpm-cpu-profile src/helper/cpu_profile_main.cpp src/cpufreq/recovery_gate.cpp)
    target_link_libraries(zpm-cpu-profile PRIVATE zpm_cpu_profiles)
endif()

add_library(${PROJECT_NAME}_platform STATIC
    src/platform/linux_input.cpp
    src/platform/screenshot_service.cpp
)

if(NOT USE_DESKTOP)
    # Keep the unchanged helper's validators, but discard its writer and transaction
    # entry points from the GUI. The helper retains its own original build flags.
    add_library(zpm_video_validation STATIC src/videomem/config.cpp src/videomem/update.cpp)
    target_include_directories(zpm_video_validation PUBLIC src/videomem)
    target_compile_options(zpm_video_validation PRIVATE -ffunction-sections -fdata-sections)
    target_link_options(zpm_video_validation INTERFACE LINKER:--gc-sections)
    target_sources(${PROJECT_NAME}_platform PRIVATE src/platform/polkit_authorization.cpp src/platform/device_video.cpp)
    target_link_libraries(${PROJECT_NAME}_platform PUBLIC zpm_boot_store PRIVATE zpm_video_validation)
endif()

target_include_directories(${PROJECT_NAME}_platform
    PUBLIC
        ${LVGL_INCLUDE_DIR}
        "${CMAKE_CURRENT_SOURCE_DIR}/src/platform"
)

target_compile_definitions(${PROJECT_NAME}_platform
    PUBLIC
        APP_KEY_INPUT_DEVICE="${APP_KEY_INPUT_DEVICE}"
        APP_FRAMEBUFFER_DEVICE="${APP_FRAMEBUFFER_DEVICE}"
        APP_DRM_DEVICE="${APP_DRM_DEVICE}"
        APP_DRM_CONNECTOR_ID=${APP_DRM_CONNECTOR_ID}
)

target_link_libraries(${PROJECT_NAME}_platform
    PUBLIC
        zpm_cpu_profiles
        lvgl
)

# ====================================================
# Model sources
# ====================================================
add_library(${PROJECT_NAME}_model STATIC
    src/model/base_model.cpp
)

target_include_directories(${PROJECT_NAME}_model
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/src/model"
)

target_link_libraries(${PROJECT_NAME}_model PUBLIC zpm_telemetry)

# ====================================================
# View sources
# ====================================================
file(GLOB_RECURSE REACTIVE_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/reactive/*.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/reactive/*.cpp"
)

add_library(${PROJECT_NAME}_reactive
    STATIC
    ${REACTIVE_SOURCES}
)

target_include_directories(${PROJECT_NAME}_reactive
    PUBLIC
        ${LVGL_INCLUDE_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}/src/reactive
        ${CMAKE_CURRENT_SOURCE_DIR}/src/view
)

target_link_libraries(${PROJECT_NAME}_reactive
    PUBLIC
        lvgl
)

file(GLOB_RECURSE UI_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/view/*.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/view/*.cpp"  
)

add_library(${PROJECT_NAME}_view
    STATIC
    ${UI_SOURCES}
)

target_include_directories(${PROJECT_NAME}_view
    PUBLIC
        ${LVGL_INCLUDE_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}/src/view
        ${CMAKE_CURRENT_SOURCE_DIR}/src/view/screens
        ${CMAKE_CURRENT_SOURCE_DIR}/src/view/widgets
        ${CMAKE_CURRENT_SOURCE_DIR}/src/app
        ${CMAKE_CURRENT_SOURCE_DIR}/src/reactive
        ${CMAKE_CURRENT_SOURCE_DIR}/src/viewmodel
        ${CMAKE_CURRENT_SOURCE_DIR}/src/model
        ${CMAKE_CURRENT_SOURCE_DIR}/src/platform
)

target_link_libraries(${PROJECT_NAME}_view
    PUBLIC
        lvgl
        ${PROJECT_NAME}_reactive
        ${PROJECT_NAME}_platform
    PRIVATE
        fmt::fmt
)

# ====================================================
# ViewModel sources
# ====================================================
file(GLOB_RECURSE VIEWMODEL_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/viewmodel/*.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/viewmodel/*.cpp"
)

add_library(${PROJECT_NAME}_viewmodel
    STATIC
    ${VIEWMODEL_SOURCES}
)

target_include_directories(${PROJECT_NAME}_viewmodel
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/src/viewmodel/"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/model"
        ${LVGL_INCLUDE_DIR}
)

target_link_libraries(${PROJECT_NAME}_viewmodel
    PUBLIC
        lvgl
        ${PROJECT_NAME}_reactive
        ${PROJECT_NAME}_model
        ${PROJECT_NAME}_platform
)


# ====================================================
#   Core sources
# - Application lifecycle management
# - UI screen management
# - UI asset management
# - Reactive framework based on lvgl observer mode
# - Logger based on fmt
# ====================================================
file(GLOB_RECURSE APP_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/app/*.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/app/*.cpp"
)

file(GLOB_RECURSE LOGGER_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/logger/*.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/logger/*.cpp"
)

add_library(logger STATIC
    ${LOGGER_SOURCES}
)

target_include_directories(logger PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src/logger
    ${PLATFORM_INCLUDE_DIR}
)

target_link_libraries(logger
    PUBLIC
        fmt::fmt
    PRIVATE
        ${PLATFORM_LIBS}
)

add_library(${PROJECT_NAME}_core STATIC
    ${APP_SOURCES}
)

target_include_directories(${PROJECT_NAME}_core
    PUBLIC
        ${LVGL_INCLUDE_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}/src/app
        ${CMAKE_CURRENT_SOURCE_DIR}/src/logger
        ${CMAKE_CURRENT_SOURCE_DIR}/src/view/screens
        ${CMAKE_CURRENT_SOURCE_DIR}/src/view/widgets
        ${CMAKE_CURRENT_SOURCE_DIR}/src/viewmodel
        ${CMAKE_CURRENT_SOURCE_DIR}/src/model
        ${CMAKE_CURRENT_SOURCE_DIR}/src/platform
)

target_compile_definitions(${PROJECT_NAME}_core
    PUBLIC
        APP_NAME="${APP_NAME}"
        APP_CONFIG_FILE="${APP_CONFIG_FILE}"
        APP_CMAKE_ASSETS_ROOT="${APP_ASSETS_ROOT}"
        APP_SOURCE_ASSETS_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/assets"
        APP_FRAMEBUFFER_DEVICE="${APP_FRAMEBUFFER_DEVICE}"
        APP_DRM_DEVICE="${APP_DRM_DEVICE}"
        APP_DRM_CONNECTOR_ID=${APP_DRM_CONNECTOR_ID}
)

target_link_libraries(${PROJECT_NAME}_core
    PUBLIC
        lvgl
        logger
        ${PROJECT_NAME}_view
        ${PROJECT_NAME}_viewmodel
        ${PROJECT_NAME}_platform
)

if(USE_DESKTOP)
    target_link_libraries(${PROJECT_NAME}_core
        PRIVATE
            PNG::PNG
    )
    if(TARGET SDL2::SDL2)
        target_link_libraries(${PROJECT_NAME}_core PRIVATE SDL2::SDL2)
    else()
        target_include_directories(${PROJECT_NAME}_core PRIVATE ${SDL2_INCLUDE_DIRS})
        target_link_libraries(${PROJECT_NAME}_core PRIVATE ${SDL2_LIBRARIES})
    endif()
endif()

# ====================================================
# main
# ====================================================
add_executable(${PROJECT_NAME}
    src/main.cpp
)

target_link_libraries(${PROJECT_NAME}
    PRIVATE
        ${PROJECT_NAME}_platform
        ${PROJECT_NAME}_core
        ${PROJECT_NAME}_model
        ${PROJECT_NAME}_view
        ${PROJECT_NAME}_viewmodel
)

if(USE_DESKTOP AND BUILD_TESTING AND NOT CMAKE_CROSSCOMPILING)
    add_executable(zpm_video_ui_test tests/video_ui_test.cpp)
    target_link_libraries(zpm_video_ui_test PRIVATE ${PROJECT_NAME}_core)
    add_test(NAME videomem_ui COMMAND zpm_video_ui_test)
    add_test(NAME videomem_keys COMMAND zpm_keyboard_mapping_test video)
    set_tests_properties(videomem_ui videomem_keys PROPERTIES TIMEOUT 18
        ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_RENDER_DRIVER=software")
    add_executable(zpm_energy_page_test tests/energy_page_test.cpp)
    target_link_libraries(zpm_energy_page_test PRIVATE ${PROJECT_NAME}_core)
    add_test(NAME energy_page COMMAND zpm_energy_page_test)
    set_tests_properties(energy_page PROPERTIES ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_RENDER_DRIVER=software")
    add_executable(zpm_battery_page_test tests/battery_page_test.cpp)
    target_link_libraries(zpm_battery_page_test PRIVATE ${PROJECT_NAME}_core)
    add_test(NAME battery_page COMMAND zpm_battery_page_test)
    set_tests_properties(battery_page PROPERTIES ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_RENDER_DRIVER=software")
    add_executable(zpm_boot_ui_test tests/boot_ui_test.cpp)
    target_link_libraries(zpm_boot_ui_test PRIVATE ${PROJECT_NAME}_core)
    add_test(NAME boot_tuning_ui COMMAND zpm_boot_ui_test)
    set_tests_properties(boot_tuning_ui PROPERTIES ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_RENDER_DRIVER=software")
    add_executable(zpm_authorization_test tests/authorization_test.cpp)
    target_link_libraries(zpm_authorization_test PRIVATE ${PROJECT_NAME}_core)
    add_test(NAME profile_authorization_ui COMMAND zpm_authorization_test)
    set_tests_properties(profile_authorization_ui PROPERTIES
        ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_RENDER_DRIVER=software")
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        find_program(ZPM_NODE_EXECUTABLE node)
        if(ZPM_NODE_EXECUTABLE)
            add_test(NAME boot_polkit_rule COMMAND ${ZPM_NODE_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tests/boot_polkit_test.js
                ${CMAKE_CURRENT_SOURCE_DIR}/boot-integration/00-zero-performance-boot.rules)
            add_test(NAME videomem_polkit_rule COMMAND ${ZPM_NODE_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tests/polkit_rule_test.js
                ${CMAKE_CURRENT_SOURCE_DIR}/authorization/00-zero-performance-videomem.rules videomem)
            add_test(NAME profile_polkit_rule COMMAND ${ZPM_NODE_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tests/polkit_rule_test.js
                ${CMAKE_CURRENT_SOURCE_DIR}/authorization/00-zero-performance.rules)
        endif()
        add_executable(zpm_boot_store_test tests/boot_store_test.cpp)
        target_link_libraries(zpm_boot_store_test PRIVATE zpm_boot_store)
        target_link_options(zpm_boot_store_test PRIVATE LINKER:--wrap=fsync)
        add_test(NAME boot_store_and_startup COMMAND zpm_boot_store_test)
        add_executable(zpm_gate_test tests/recovery_gate_test.cpp src/cpufreq/recovery_gate.cpp)
        target_link_libraries(zpm_gate_test PRIVATE zpm_cpu_profiles)
        add_test(NAME profile_recovery_gate COMMAND zpm_gate_test)
        add_executable(zpm_child_test tests/profile_child_test.cpp src/platform/polkit_authorization.cpp src/platform/device_video.cpp)
        target_link_libraries(zpm_child_test PRIVATE ${PROJECT_NAME}_platform zpm_boot_store zpm_videomem)
        target_link_options(zpm_child_test PRIVATE -Wl,--wrap=lstat -Wl,--wrap=access -Wl,--wrap=posix_spawn)
        add_test(NAME profile_child_lifecycle COMMAND zpm_child_test)
        set_tests_properties(profile_child_lifecycle PROPERTIES TIMEOUT 10)
    endif()
    add_executable(zpm_tuning_simulation_test tests/tuning_simulation_test.cpp)
    target_link_libraries(zpm_tuning_simulation_test PRIVATE ${PROJECT_NAME}_viewmodel)
    add_test(NAME tuning_desktop_isolation COMMAND zpm_tuning_simulation_test)
    add_executable(zpm_profile_tests tests/cpu_profiles_test.cpp)
    target_link_libraries(zpm_profile_tests PRIVATE zpm_cpu_profiles)
    foreach(scenario IN ITEMS transitions capabilities failures arguments async_limits constraints)
        add_test(NAME cpu_profiles_${scenario} COMMAND zpm_profile_tests ${scenario})
    endforeach()
    add_executable(zpm_monitor_render_test tests/monitor_render_test.cpp)
    target_link_libraries(zpm_monitor_render_test PRIVATE ${PROJECT_NAME}_core)
    add_test(NAME monitor_render COMMAND zpm_monitor_render_test)
    add_executable(zpm_keyboard_mapping_test tests/keyboard_mapping_test.cpp)
    target_link_libraries(zpm_keyboard_mapping_test PRIVATE ${PROJECT_NAME}_core)
    add_test(NAME keyboard_mapping COMMAND zpm_keyboard_mapping_test)
    add_test(NAME keyboard_boot_grid COMMAND zpm_keyboard_mapping_test boot-grid)
    add_test(NAME keyboard_modals COMMAND zpm_keyboard_mapping_test modals)
    add_test(NAME esc_countdown COMMAND zpm_keyboard_mapping_test countdown)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        add_executable(zpm_evdev_test tests/evdev_test.cpp)
        target_link_libraries(zpm_evdev_test PRIVATE ${PROJECT_NAME}_platform)
        add_test(NAME evdev_keyboard COMMAND zpm_evdev_test)
        add_executable(zpm_evdev_ownership_test tests/evdev_ownership_test.cpp)
        target_link_libraries(zpm_evdev_ownership_test PRIVATE ${PROJECT_NAME}_platform)
        target_link_options(zpm_evdev_ownership_test PRIVATE "LINKER:--wrap=ioctl")
        add_test(NAME evdev_session_ownership COMMAND zpm_evdev_ownership_test)
        add_test(NAME evdev_esc_release_gate COMMAND zpm_keyboard_mapping_test evdev-esc)
        set_tests_properties(evdev_esc_release_gate PROPERTIES TIMEOUT 25
            ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_RENDER_DRIVER=software")
    endif()
    add_test(NAME tuning_policy_refresh COMMAND zpm_tuning_simulation_test external)
    set_tests_properties(keyboard_mapping keyboard_boot_grid keyboard_modals esc_countdown PROPERTIES TIMEOUT 18)
    set_tests_properties(monitor_render keyboard_mapping keyboard_boot_grid keyboard_modals esc_countdown PROPERTIES
        ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_RENDER_DRIVER=software"
    )
endif()

# Package deb
if(NOT USE_DESKTOP)
    include(cmake/cm0-package.cmake)
endif()
