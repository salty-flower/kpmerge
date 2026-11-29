# kpmerge targets. Included (deferred) into KeePassXC's top-level CMake scope by
# cmake/inject.cmake, so CMAKE_SOURCE_DIR / CMAKE_BINARY_DIR are KeePassXC's
# source and build dirs and keepassxc_core is a regular target here.
if(NOT TARGET keepassxc_core)
    message(FATAL_ERROR "kpmerge.cmake must be included through KeePassXC's CMake with "
                        "-DCMAKE_PROJECT_KeePassXC_INCLUDE=<repo>/kpmerge/cmake/inject.cmake "
                        "(use kpmerge/build.nu)")
endif()

set(KPMERGE_DIR "${CMAKE_CURRENT_LIST_DIR}")
set(KPMERGE_OUT "${CMAKE_BINARY_DIR}/kpmerge")

find_package(Qt6 REQUIRED COMPONENTS Core Concurrent Widgets Test)

# Merge engine: no widgets, shared by the GUI and the tests.
add_library(kpmerge_engine STATIC
    ${KPMERGE_DIR}/src/MergeSession.cpp
    ${KPMERGE_DIR}/src/MergePlan.cpp
    ${KPMERGE_DIR}/src/EntryDiff.cpp)
target_include_directories(kpmerge_engine PUBLIC
    ${KPMERGE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}/src)
target_link_libraries(kpmerge_engine PUBLIC keepassxc_core Qt6::Core)
set_target_properties(kpmerge_engine PROPERTIES AUTOMOC ON)

add_library(kpmerge_ui STATIC
    ${KPMERGE_DIR}/src/MainWindow.cpp
    ${KPMERGE_DIR}/src/UnlockPanel.cpp)
target_link_libraries(kpmerge_ui PUBLIC kpmerge_engine Qt6::Widgets Qt6::Concurrent)
set_target_properties(kpmerge_ui PROPERTIES AUTOMOC ON)

add_executable(kpmerge ${KPMERGE_DIR}/src/main.cpp)
target_link_libraries(kpmerge PRIVATE kpmerge_ui)
set_target_properties(kpmerge PROPERTIES AUTOMOC ON RUNTIME_OUTPUT_DIRECTORY ${KPMERGE_OUT})

add_executable(kpmerge_tests ${KPMERGE_DIR}/tests/TestMergePlan.cpp)
target_link_libraries(kpmerge_tests PRIVATE kpmerge_engine Qt6::Test)
set_target_properties(kpmerge_tests PROPERTIES AUTOMOC ON RUNTIME_OUTPUT_DIRECTORY ${KPMERGE_OUT})

add_executable(kpmerge_gui_tests ${KPMERGE_DIR}/tests/TestMainWindow.cpp)
target_link_libraries(kpmerge_gui_tests PRIVATE kpmerge_ui Qt6::Test)
set_target_properties(kpmerge_gui_tests PROPERTIES AUTOMOC ON RUNTIME_OUTPUT_DIRECTORY ${KPMERGE_OUT})
