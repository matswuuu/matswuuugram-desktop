{
  lib,
  stdenv,
  callPackage,
  fetchFromGitHub,
  dav1d,
  libpulseaudio,
  telegram-desktop,
  rustPlatform,
  cargo,
  rustc,
  tlottie,
  wallet-engine,
  src,
  version,
}:
let
  # Parallel compile jobs, capped to keep memory use in check.
  maxJobs = 16;

  tdesktop-rust = callPackage ./tdesktop-rust.nix {
    patches = "${src}/Telegram/ThirdParty/patches";
  };

  # The revision Telegram/build/docker/centos_env/Dockerfile pins: tgcalls
  # needs a newer WebRTC than nixpkgs has.
  tg_owt = telegram-desktop.unwrapped.tg_owt.overrideAttrs (old: {
    version = "0-unstable-b0f6020";
    src = fetchFromGitHub {
      owner = "desktop-app";
      repo = "tg_owt";
      rev = "b0f60203a4348eb4062346a18276170a499f9234";
      hash = "sha256-5Br3actWZQGU/CRjB41oi7piGkJpUqspjk3Rrw73FjY=";
      fetchSubmodules = true;
    };
    propagatedBuildInputs = old.propagatedBuildInputs ++ [ dav1d ];
  });

  unwrapped = (telegram-desktop.unwrapped.override { inherit stdenv tg_owt; }).overrideAttrs (old: {
    pname = "matswuuugram-desktop-unwrapped";
    inherit version src;

    # Fork changes to the lib_ui submodule, which tracks upstream. Skipped
    # when the source tree already has them (dirty local checkout).
    postPatch = (old.postPatch or "") + ''
      libUiPatch=${./patches/lib_ui-main-menu-placement.patch}
      if ! patch -p1 -d Telegram/lib_ui -R -s -f --dry-run < "$libUiPatch" >/dev/null; then
        patch -p1 -d Telegram/lib_ui < "$libUiPatch"
      fi
    '';

    preConfigure = (old.preConfigure or "") + ''
      if [ "$NIX_BUILD_CORES" -eq 0 ] || [ "$NIX_BUILD_CORES" -gt ${toString maxJobs} ]; then
        NIX_BUILD_CORES=${toString maxJobs}
      fi
      export CARGO_BUILD_JOBS=$NIX_BUILD_CORES
    '';

    # The widget helper's Rust library is built by cargo during the CMake
    # build, so its crates are vendored for the offline sandbox.
    cargoRoot = "Telegram/ThirdParty/twidget/rust";
    cargoDeps = rustPlatform.importCargoLock {
      lockFile = "${src}/Telegram/ThirdParty/twidget/rust/Cargo.lock";
      outputHashes = {
        "regress-0.12.0" = "sha256-tqnXzcUtOcppAoUpSKPeWkfpk3wmqpn1WPqHfqAtzDI=";
      };
    };
    nativeBuildInputs = old.nativeBuildInputs ++ [
      rustPlatform.cargoSetupHook
      cargo
      rustc
    ];

    # tdesktop_rust replaces the separately packaged Rust libraries.
    buildInputs =
      lib.filter (p: p != tlottie && p != wallet-engine) old.buildInputs
      ++ [
        tdesktop-rust
        libpulseaudio
      ];

    passthru = old.passthru // {
      inherit tdesktop-rust;
    };

    meta = old.meta // {
      homepage = "https://github.com/matswuuu/matswuuugram-desktop";
      changelog = null;
      platforms = lib.platforms.linux;
    };
  });
in
telegram-desktop.override {
  pname = "matswuuugram-desktop";
  inherit unwrapped;
}
