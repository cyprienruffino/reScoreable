{
  description = "reScoreable: a music score editor for the reMarkable Paper Pro Move";

  inputs.remarkable-sdk.url = "git+https://github.com/cyprienruffino/cyps-remarkable-tools";

  outputs = { remarkable-sdk, ... }:
    let
      nixpkgs = remarkable-sdk.inputs.nixpkgs;
      systems = [ "x86_64-linux" "aarch64-linux" ];
      forAllSystems = f: nixpkgs.lib.genAttrs systems (system: f nixpkgs.legacyPackages.${system} system);
    in
    {
      devShells = forAllSystems (pkgs: system: {
        # The SDK's shell, plus Qt SVG. The tablet build compiles against
        # these Qt headers (6.10, like the tablet's Qt) and links against
        # the tablet's own Qt libraries (scripts/fetch-sysroot.sh).
        default = pkgs.mkShell {
          inputsFrom = [ remarkable-sdk.devShells.${system}.default ];
          packages = [ pkgs.qt6.qtsvg ];
          QT_HEADERS = "${pkgs.qt6.qtbase}/include";
          QT_SVG_HEADERS = "${pkgs.qt6.qtsvg}/include";
          inherit (remarkable-sdk.devShells.${system}.default)
            RM_TOOLCHAIN_FILE NIX_DONT_SET_RPATH_aarch64_unknown_linux_gnu NIX_NO_SELF_RPATH
            RCC_EXECUTABLE QT_PLUGIN_PATH QML2_IMPORT_PATH;
          shellHook = remarkable-sdk.devShells.${system}.default.shellHook or "";
        };
      });
    };
}
