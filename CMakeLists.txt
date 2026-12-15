cmake_minimum_required(VERSION 3.21)

project(textsuggest
    VERSION 5.0.0
    DESCRIPTION "Universal autocomplete for Wayland (KDE Plasma) and X11"
    LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

option(TEXTSUGGEST_BUILD_TESTS "Build the test suite" ON)

find_package(Qt6 6.4 REQUIRED COMPONENTS Core Gui Widgets Network)

# GNUInstallDirs first, so -DCMAKE_INSTALL_DATADIR=... moves the path the binary looks in too.
include(GNUInstallDirs)
set(TEXTSUGGEST_DATA_INSTALL_DIR "${CMAKE_INSTALL_FULL_DATADIR}/textsuggest")

# Shared, GUI-free core: matching, data files, expansions and the desktop backend.
add_library(tscore STATIC
    src/core/data.cpp
    src/core/expansion.cpp
    src/core/fuzzy.cpp
    src/core/lexicon.cpp
    src/core/mathexpr.cpp
    src/core/process.cpp
    src/core/suggester.cpp
    src/platform/desktop.cpp
)
target_include_directories(tscore PUBLIC src)
target_link_libraries(tscore PUBLIC Qt6::Core)
target_compile_definitions(tscore PUBLIC
    TEXTSUGGEST_DATA_DIR="${TEXTSUGGEST_DATA_INSTALL_DIR}")
target_compile_options(tscore PRIVATE -Wall -Wextra -Wpedantic)

add_executable(textsuggest
    src/main.cpp
    src/app/cli.cpp
    src/app/daemon.cpp
    src/app/launcher.cpp
    src/app/setup.cpp
    src/ui/popup.cpp
)
target_link_libraries(textsuggest PRIVATE tscore Qt6::Widgets Qt6::Network)
target_compile_definitions(textsuggest PRIVATE
    TEXTSUGGEST_VERSION="${PROJECT_VERSION}")
target_compile_options(textsuggest PRIVATE -Wall -Wextra -Wpedantic)

install(TARGETS textsuggest RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(DIRECTORY data/dictionaries DESTINATION ${CMAKE_INSTALL_DATADIR}/textsuggest)
install(FILES packaging/textsuggest.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
# Access to /dev/uinput for the active session (ydotool), and the module loaded at boot.
install(FILES packaging/70-textsuggest-uinput.rules DESTINATION ${CMAKE_INSTALL_PREFIX}/lib/udev/rules.d)
install(FILES packaging/textsuggest-uinput.conf DESTINATION ${CMAKE_INSTALL_PREFIX}/lib/modules-load.d)
install(FILES LICENSE DESTINATION ${CMAKE_INSTALL_DOCDIR})

if(TEXTSUGGEST_BUILD_TESTS)
    find_package(Qt6 6.4 REQUIRED COMPONENTS Test)
    enable_testing()

    add_executable(tst_core tests/tst_core.cpp src/app/cli.cpp)
    target_link_libraries(tst_core PRIVATE tscore Qt6::Test Qt6::Widgets)
    target_compile_definitions(tst_core PRIVATE TEXTSUGGEST_TEST_DATA_DIR="${CMAKE_SOURCE_DIR}/data"
        TEXTSUGGEST_VERSION="${PROJECT_VERSION}")

    add_executable(tst_ui tests/tst_ui.cpp)
    target_sources(tst_ui PRIVATE src/app/launcher.cpp src/ui/popup.cpp
                                  src/app/setup.cpp src/app/daemon.cpp src/app/cli.cpp)
    target_link_libraries(tst_ui PRIVATE tscore Qt6::Test Qt6::Widgets Qt6::Network)
    target_compile_definitions(tst_ui PRIVATE TEXTSUGGEST_VERSION="${PROJECT_VERSION}")
    target_compile_definitions(tst_ui PRIVATE TEXTSUGGEST_TEST_DATA_DIR="${CMAKE_SOURCE_DIR}/data")

    add_executable(signal_race tests/signal_race.cpp)
    target_link_libraries(signal_race PRIVATE tscore)

    add_test(NAME core COMMAND tst_core)
    add_test(NAME signal_race COMMAND signal_race)
    add_test(NAME ui COMMAND tst_ui)
    set_tests_properties(core ui PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_test(NAME daemon
        COMMAND bash ${CMAKE_SOURCE_DIR}/tests/daemon_lifecycle.sh
                $<TARGET_FILE:textsuggest> ${CMAKE_SOURCE_DIR}/data)
    set_tests_properties(daemon PROPERTIES TIMEOUT 90)
endif()
