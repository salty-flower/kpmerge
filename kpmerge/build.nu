#!/usr/bin/env nu
# Configure and build kpmerge against KeePassXC's own core library.
# Run inside the dev shell (`nix develop`), which provides $KEEPASSXC_SRC, cmake, ninja and ccache.

def main [
    --build-dir: path = "build/kpmerge" # CMake build directory, relative to the repo root
    --debug # Debug build (KeePassXC then compiles with -Werror)
] {
    let src = $env.KEEPASSXC_SRC? | default ""
    if $src == "" {
        error make {msg: "KEEPASSXC_SRC is not set; run inside `nix develop` or point it at a KeePassXC 2.8.0 source tree"}
    }
    let repo = $env.FILE_PWD | path dirname
    let build_dir = $repo | path join $build_dir
    let build_type = if $debug { "Debug" } else { "RelWithDebInfo" }

    (^cmake -S $src -B $build_dir -G Ninja
        $"-DCMAKE_BUILD_TYPE=($build_type)"
        $"-DCMAKE_PROJECT_KeePassXC_INCLUDE=($repo)/kpmerge/cmake/inject.cmake"
        -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
        -DWITH_CCACHE=ON
        -DWITH_TESTS=OFF
        -DKPXC_MINIMAL=ON
        -DKPXC_FEATURE_DOCS=OFF
        -DKPXC_FEATURE_NETWORK=OFF
        -DKPXC_FEATURE_UPDATES=OFF)
    ^cmake --build $build_dir --target kpmerge kpmerge_tests kpmerge_gui_tests
    print $"built: ($build_dir)/kpmerge/kpmerge"
}
