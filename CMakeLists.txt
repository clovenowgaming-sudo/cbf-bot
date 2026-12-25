cmake_minimum_required(VERSION 3.21)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if ("${CMAKE_SYSTEM_NAME}" STREQUAL "iOS" OR IOS)
    set(CMAKE_OSX_ARCHITECTURES "arm64")
else()
    set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64")
endif()
set(CMAKE_CXX_VISIBILITY_PRESET hidden)

project(CBFBot VERSION 1.0.0)

add_library(${PROJECT_NAME} SHARED src/main.cpp src/Bot.cpp src/BotPopup.cpp src/TransferPopup.cpp src/Renderer.cpp src/ExtraPopups.cpp src/TpsBypass.cpp src/MacroList.cpp src/Extras.cpp src/Counter.cpp src/CBCount.cpp src/IntroCard.cpp src/Sessions.cpp)
target_include_directories(${PROJECT_NAME} PRIVATE libs/include)

if (NOT DEFINED ENV{GEODE_SDK})
    message(FATAL_ERROR "Unable to find Geode SDK! Please define GEODE_SDK environment variable to point to Geode")
endif()

add_subdirectory($ENV{GEODE_SDK} ${CMAKE_CURRENT_BINARY_DIR}/geode)

setup_geode_mod(${PROJECT_NAME})

# real FFmpeg (n7.1.1, LGPL) linked into the mod; rebuild with scripts/build_ffmpeg.sh
if (ANDROID)
    if (ANDROID_ABI STREQUAL "arm64-v8a")
        set(FF ${CMAKE_CURRENT_SOURCE_DIR}/libs/ffmpeg/arm64)
    else()
        set(FF ${CMAKE_CURRENT_SOURCE_DIR}/libs/ffmpeg/arm)
    endif()
    target_include_directories(${PROJECT_NAME} PRIVATE ${FF}/include)
    target_link_libraries(${PROJECT_NAME} ${FF}/lib/libavformat.a ${FF}/lib/libavcodec.a
        ${FF}/lib/libswscale.a ${FF}/lib/libavutil.a mediandk android log)
    target_link_options(${PROJECT_NAME} PRIVATE -Wl,-Bsymbolic)
endif()
