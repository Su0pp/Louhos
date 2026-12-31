{
  lib,
  stdenv,
  addDriverRunpath,
  cmake,
  ninja,
  pkg-config,
  qt6,
  libarchive,
  libsecret,
  nerd-fonts,

  # What Minecraft and its mods open while running
  alsa-lib,
  flite,
  gamemode,
  hwdata,
  libdecor,
  libGL,
  libjack2,
  libpulseaudio,
  libusb1,
  libx11,
  libxcursor,
  libxext,
  libxi,
  libxkbcommon,
  libxrandr,
  libxxf86vm,
  pciutils,
  pipewire,
  udev,
  vulkan-loader,
  wayland,
  xrandr,

  jdk8,
  jdk17,
  jdk21,
  jdk25,
  # Minecraft picks from these by the version it asks for
  jdks ? [
    jdk25
    jdk21
    jdk17
    jdk8
  ],
  extraLibraries ? [ ],
  extraPrograms ? [ ],
  withTests ? false,
}:

let
  libraries = [
    (lib.getLib stdenv.cc.cc)
    alsa-lib
    flite
    gamemode.lib
    libdecor
    libGL
    libjack2
    libpulseaudio
    libusb1
    libx11
    libxcursor
    libxext
    libxi
    libxkbcommon
    libxrandr
    libxxf86vm
    pipewire
    udev
    vulkan-loader
    wayland
  ]
  ++ extraLibraries;
  programs = [
    pciutils
    xrandr # Minecraft 1.12 and older
  ]
  ++ extraPrograms;
  iconFont = "${nerd-fonts.jetbrains-mono}/share/fonts/truetype/NerdFonts/JetBrainsMono";
  env = {
    LOUHOS_JAVA_PATHS = lib.makeSearchPath "bin/java" jdks;
    LOUHOS_LIBRARY_PATH = "${addDriverRunpath.driverLink}/lib:${lib.makeLibraryPath libraries}";
    LOUHOS_PCI_IDS = "${hwdata}/share/hwdata/pci.ids";
    LOUHOS_FONTS = "${iconFont}/JetBrainsMonoNerdFont-Regular.ttf:${iconFont}/JetBrainsMonoNerdFont-Medium.ttf";
  };
in
stdenv.mkDerivation {
  pname = "louhos";
  version = builtins.head (
    builtins.match ".*project\\(louhos VERSION ([0-9.]+).*" (builtins.readFile ../CMakeLists.txt)
  );

  src = lib.fileset.toSource {
    root = ../.;
    fileset = lib.fileset.unions [
      ../CMakeLists.txt
      ../data
      ../qml
      ../src
      ../tests
    ];
  };

  strictDeps = true;
  nativeBuildInputs = [
    cmake
    ninja
    pkg-config
    qt6.wrapQtAppsHook
  ];
  buildInputs = [
    libarchive
    libsecret
    qt6.qtbase
    qt6.qtdeclarative
    qt6.qtimageformats # pictures of mods
    qt6.qtsvg
    qt6.qtwayland
  ];

  cmakeFlags = [ (lib.cmakeBool "LOUHOS_TESTS" withTests) ];
  doCheck = withTests;
  preCheck = ''
    export HOME=$TMPDIR QT_QPA_PLATFORM=offscreen
    export QT_PLUGIN_PATH=${qt6.qtbase}/${qt6.qtbase.qtPluginPrefix}
  '';

  # The libraries are for the game only: Louhos passes them on, and doesn't use them itself.
  qtWrapperArgs = [
    "--set"
    "LOUHOS_JAVA_PATHS"
    env.LOUHOS_JAVA_PATHS
    "--set"
    "LOUHOS_LIBRARY_PATH"
    env.LOUHOS_LIBRARY_PATH
    "--set"
    "LOUHOS_PCI_IDS"
    env.LOUHOS_PCI_IDS
    "--set"
    "LOUHOS_FONTS"
    env.LOUHOS_FONTS
    "--suffix"
    "PATH"
    ":"
    (lib.makeBinPath programs)
  ];

  # Better now than while playing
  doInstallCheck = true;
  installCheckPhase = ''
    for f in ${lib.replaceStrings [ ":" ] [ " " ] "${env.LOUHOS_JAVA_PATHS}:${env.LOUHOS_FONTS}:${env.LOUHOS_PCI_IDS}"}; do
      test -e "$f" || { echo "$f is missing"; exit 1; }
    done
    $out/bin/louhos --version
  '';

  passthru.gameEnvironment = env;

  meta = {
    description = "Minecraft: Java Edition launcher in Tokyo Night colours";
    homepage = "https://github.com/Su0pp/Louhos";
    license = lib.licenses.gpl3Plus;
    mainProgram = "louhos";
    platforms = [ "x86_64-linux" ];
  };
}
