# Hook loaded by KeePassXC's own project() call through
#   -DCMAKE_PROJECT_KeePassXC_INCLUDE=<this file>
#
# KeePassXC's CMake assumes it is the top-level project (it uses CMAKE_SOURCE_DIR
# throughout), so kpmerge cannot simply add_subdirectory() it. Instead KeePassXC
# stays top-level and this hook defers including kpmerge.cmake until KeePassXC's
# top-level CMakeLists.txt has finished, when the keepassxc_core target exists.
# (CMake forbids add_subdirectory() in deferred calls; include() is allowed.)
cmake_minimum_required(VERSION 3.19)

get_filename_component(_kpmerge_script "${CMAKE_CURRENT_LIST_DIR}/../kpmerge.cmake" ABSOLUTE)
# EVAL bakes the path into the deferred call instead of re-reading a variable later.
cmake_language(EVAL CODE
    "cmake_language(DEFER DIRECTORY [[${CMAKE_SOURCE_DIR}]] CALL include [[${_kpmerge_script}]])")
unset(_kpmerge_script)
