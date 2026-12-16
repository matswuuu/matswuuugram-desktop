{
  description = "matswuuugram-desktop, a Telegram Desktop fork";

  inputs = {
    self.submodules = true;
    nixpkgs.url = "github:nixos/nixpkgs/nixos-unstable";
  };

  outputs =
    { self, nixpkgs }:
    let
      inherit (nixpkgs) lib;

      systems = [
        "x86_64-linux"
        "aarch64-linux"
      ];

      version =
        let
          lines = lib.splitString "\n" (builtins.readFile ./Telegram/build/version);
          line = lib.findFirst (lib.hasPrefix "AppVersionStr ") null lines;
        in
        "${lib.last (lib.splitString " " line)}-${self.shortRev or self.dirtyShortRev or "dirty"}";

      package =
        pkgs:
        pkgs.callPackage ./nix/package.nix {
          src = self;
          inherit version;
        };
    in
    {
      overlays.default = final: prev: {
        matswuuugram-desktop = package final;
      };

      packages = lib.genAttrs systems (
        system:
        let
          matswuuugram-desktop = package nixpkgs.legacyPackages.${system};
        in
        {
          inherit matswuuugram-desktop;
          default = matswuuugram-desktop;
        }
      );

      # Incremental development builds: `nix develop`, then CMake as usual.
      devShells = lib.genAttrs systems (
        system:
        let
          pkgs = nixpkgs.legacyPackages.${system};
          unwrapped = (package pkgs).unwrapped;
        in
        {
          default = pkgs.mkShell {
            inputsFrom = [ unwrapped ];
            packages = [
              pkgs.ccache
              pkgs.gdb
              pkgs.mold
            ];
            QT_PLUGIN_PATH = lib.makeSearchPath pkgs.qt6.qtbase.qtPluginPrefix (
              with pkgs;
              [
                qt6.qtbase
                qt6.qtimageformats
                qt6.qtsvg
                qt6.qtwayland
                kdePackages.kimageformats
              ] 
            );
            TDESKTOP_NIX_CMAKE_FLAGS = lib.concatStringsSep " " unwrapped.cmakeFlags;
          };
        }
      );
    };
}
