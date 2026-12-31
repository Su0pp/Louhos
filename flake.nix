{
  description = "Louhos, a Minecraft: Java Edition launcher";

  inputs.nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";

  outputs =
    { self, nixpkgs }:
    let
      system = "x86_64-linux";
      pkgs = nixpkgs.legacyPackages.${system};
      louhos = pkgs.callPackage ./nix/package.nix { };
    in
    {
      packages.${system} = {
        inherit louhos;
        default = louhos;
      };
      overlays.default = final: _: { louhos = final.callPackage ./nix/package.nix { }; };
      # Builds it and runs its tests: nix flake check
      checks.${system}.tests = louhos.override { withTests = true; };
      devShells.${system}.default = pkgs.mkShell {
        inputsFrom = [ louhos ];
        # What the package's wrapper sets, for ./build/louhos
        inherit (louhos.gameEnvironment) LOUHOS_JAVA_PATHS LOUHOS_LIBRARY_PATH LOUHOS_FONTS;
      };
      formatter.${system} = pkgs.nixfmt;
    };
}
