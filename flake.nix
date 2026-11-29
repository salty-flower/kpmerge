{
  description = "kpmerge: review-and-pick KeePassXC database merge, built on KeePassXC's own merge engine";

  inputs.nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";

  outputs =
    { self, nixpkgs }:
    let
      systems = [
        "x86_64-linux"
        "aarch64-linux"
      ];
      forAllSystems = f: nixpkgs.lib.genAttrs systems (system: f nixpkgs.legacyPackages.${system});
    in
    {
      devShells = forAllSystems (pkgs: {
        default = pkgs.mkShell {
          # Every build input KeePassXC itself needs (Qt6, Botan, zlib, minizip, PCSC, ...).
          inputsFrom = [ pkgs.keepassxc ];
          packages = [
            pkgs.cmake
            pkgs.ninja
            pkgs.ccache
            pkgs.nushell # runs kpmerge/build.nu
            pkgs.keepassxc # keepassxc-cli, used by the cross-check test
            pkgs.kdePackages.qtwayland
            # Native look under Plasma: KDE platform theme + Breeze style.
            pkgs.kdePackages.plasma-integration
            pkgs.kdePackages.breeze
          ];
          # Patched KeePassXC source matching the nixpkgs keepassxc build (includes the Botan 3.14 fix).
          KEEPASSXC_SRC = pkgs.srcOnly pkgs.keepassxc;
          shellHook = ''
            export QT_PLUGIN_PATH="${pkgs.kdePackages.plasma-integration}/${pkgs.kdePackages.qtbase.qtPluginPrefix}:${pkgs.kdePackages.breeze}/${pkgs.kdePackages.qtbase.qtPluginPrefix}:${pkgs.kdePackages.qtwayland}/${pkgs.kdePackages.qtbase.qtPluginPrefix}:${pkgs.kdePackages.qtbase}/${pkgs.kdePackages.qtbase.qtPluginPrefix}''${QT_PLUGIN_PATH:+:$QT_PLUGIN_PATH}"
          '';
        };
      });
    };
}
