{
  description = "kpmerge: review a KeePassXC database merge item by item, built on KeePassXC's own merge engine";

  inputs.nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";

  outputs =
    { self, nixpkgs }:
    let
      # nixpkgs builds KeePassXC for these; Intel macOS is not supported there.
      systems = [
        "x86_64-linux"
        "aarch64-linux"
        "aarch64-darwin"
      ];
      forAllSystems = f: nixpkgs.lib.genAttrs systems (system: f nixpkgs.legacyPackages.${system});

      # Patched KeePassXC 2.8.0 source matching the nixpkgs keepassxc build.
      keepassxcSrc = pkgs: pkgs.srcOnly pkgs.keepassxc;

      # Linux only: Wayland, and the KDE platform theme + Breeze style for a native look on Plasma.
      linuxQtPlugins =
        pkgs:
        pkgs.lib.optionals pkgs.stdenv.hostPlatform.isLinux [
          pkgs.kdePackages.qtwayland
          pkgs.kdePackages.plasma-integration
          pkgs.kdePackages.breeze
        ];

      kpmerge =
        pkgs:
        pkgs.stdenv.mkDerivation {
          pname = "kpmerge";
          version = "0.1.0";

          # KeePassXC's source tree is the top-level CMake project; kpmerge joins it through
          # the CMAKE_PROJECT_KeePassXC_INCLUDE hook (see kpmerge/cmake/inject.cmake).
          src = keepassxcSrc pkgs;
          inherit (pkgs.keepassxc) buildInputs;
          nativeBuildInputs = [
            pkgs.cmake
            pkgs.ninja
            pkgs.pkg-config
            pkgs.kdePackages.qttools
            pkgs.kdePackages.wrapQtAppsHook
          ];

          cmakeFlags = [
            "-DCMAKE_PROJECT_KeePassXC_INCLUDE=${./kpmerge}/cmake/inject.cmake"
            "-DKEEPASSXC_BUILD_TYPE=Release"
            "-DWITH_TESTS=OFF"
            "-DWITH_GUI_TESTS=OFF"
            "-DWITH_APP_BUNDLE=OFF"
            "-DKPXC_MINIMAL=ON"
            "-DKPXC_FEATURE_DOCS=OFF"
            "-DKPXC_FEATURE_NETWORK=OFF"
            "-DKPXC_FEATURE_UPDATES=OFF"
          ];
          # Build kpmerge and its tests only, not the KeePassXC application.
          ninjaFlags = [
            "kpmerge"
            "kpmerge_tests"
            "kpmerge_gui_tests"
          ];

          doCheck = true;
          # keepassxc-cli makes the cross-check test run against the real CLI instead of skipping.
          nativeCheckInputs = [ pkgs.keepassxc ];
          checkPhase = ''
            runHook preCheck
            export HOME=$(mktemp -d)
            export QT_QPA_PLATFORM=offscreen
            export FONTCONFIG_FILE=${pkgs.makeFontsConf { fontDirectories = [ pkgs.dejavu_fonts ]; }}
            ./kpmerge/kpmerge_tests
            ./kpmerge/kpmerge_gui_tests
            runHook postCheck
          '';

          installPhase = ''
            runHook preInstall
            install -Dm755 kpmerge/kpmerge $out/bin/kpmerge
            install -Dm644 ${./kpmerge/share/kpmerge.desktop} $out/share/applications/kpmerge.desktop
            runHook postInstall
          '';

          qtWrapperArgs = pkgs.lib.optionals pkgs.stdenv.hostPlatform.isLinux [
            "--prefix QT_PLUGIN_PATH : ${pkgs.lib.makeSearchPath pkgs.kdePackages.qtbase.qtPluginPrefix (linuxQtPlugins pkgs)}"
          ];

          meta = {
            description = "Review a KeePassXC database merge item by item before writing it";
            homepage = "https://github.com/salty-flower/kpmerge";
            license = pkgs.lib.licenses.gpl3Plus;
            mainProgram = "kpmerge";
            platforms = systems;
          };
        };
    in
    {
      packages = forAllSystems (pkgs: {
        kpmerge = kpmerge pkgs;
        default = kpmerge pkgs;
      });

      devShells = forAllSystems (pkgs: {
        default = pkgs.mkShell {
          # Every build input KeePassXC itself needs (Qt 6, Botan, zlib, minizip, PCSC, ...).
          inputsFrom = [ pkgs.keepassxc ];
          packages = [
            pkgs.cmake
            pkgs.ninja
            pkgs.ccache
            pkgs.nushell # runs kpmerge/build.nu
            pkgs.keepassxc # keepassxc-cli, used by the cross-check test
          ]
          ++ linuxQtPlugins pkgs;
          KEEPASSXC_SRC = keepassxcSrc pkgs;
          shellHook = pkgs.lib.optionalString pkgs.stdenv.hostPlatform.isLinux ''
            export QT_PLUGIN_PATH="${pkgs.lib.makeSearchPath pkgs.kdePackages.qtbase.qtPluginPrefix (linuxQtPlugins pkgs ++ [ pkgs.kdePackages.qtbase ])}''${QT_PLUGIN_PATH:+:$QT_PLUGIN_PATH}"
          '';
        };
      });
    };
}
