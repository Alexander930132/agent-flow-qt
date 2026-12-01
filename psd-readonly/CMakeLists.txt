cmake_minimum_required(VERSION 3.22)
project(PsdReadOnly VERSION 0.3.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 6.5 REQUIRED COMPONENTS Core Widgets)

function(psd_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /utf-8)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endfunction()

add_library(psd_core STATIC
    src/core/acquisition.cpp
    src/core/artdaq.cpp
    src/core/simulator.cpp
    src/core/recording.cpp
)
target_include_directories(psd_core PUBLIC src)
target_link_libraries(psd_core PUBLIC Qt6::Core)
psd_warnings(psd_core)

add_library(psd_widgets STATIC
    src/app/artdialog.cpp
    src/app/artdialog.hpp
    src/app/sessionworker.cpp
    src/app/sessionworker.hpp
    src/app/mainwindow.cpp
    src/app/spotplot.cpp
    src/app/spotplot.hpp
    src/app/trendplot.cpp
)
target_link_libraries(psd_widgets PUBLIC psd_core Qt6::Widgets)
target_compile_definitions(psd_widgets PUBLIC PSD_APP_VERSION="${PROJECT_VERSION}")
psd_warnings(psd_widgets)

qt_add_executable(PsdReadOnly WIN32 src/app/main.cpp)
target_link_libraries(PsdReadOnly PRIVATE psd_widgets)
psd_warnings(PsdReadOnly)

include(CTest)
if(BUILD_TESTING)
    find_package(Qt6 6.5 REQUIRED COMPONENTS Test)
    add_executable(psd_core_tests tests/core_tests.cpp)
    target_link_libraries(psd_core_tests PRIVATE psd_core Qt6::Test)
    psd_warnings(psd_core_tests)
    add_test(NAME core COMMAND psd_core_tests)

    add_executable(psd_ui_tests tests/ui_tests.cpp)
    target_link_libraries(psd_ui_tests PRIVATE psd_widgets Qt6::Test)
    psd_warnings(psd_ui_tests)
    add_test(NAME widgets COMMAND psd_ui_tests)
    set_tests_properties(widgets PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 25)
endif()
