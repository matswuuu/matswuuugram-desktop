# Every Rust library tdesktop links, built into one libtdesktop_rust.a the way
# Telegram/build/docker/centos_env/Dockerfile does: separate staticlibs would
# each carry a copy of the Rust standard library and clash at link time.
{
  lib,
  stdenv,
  fetchFromGitHub,
  runCommand,
  rustPlatform,
  cargo,
  rustc,
  wallet-engine,
  patches,
}:
let
  fetch =
    owner: repo: rev: hash:
    fetchFromGitHub { inherit owner repo rev hash; };

  tlottie = fetch "dkaraush" "tlottie" "92df98dc209bc39b1e567ec74a8c86a0af5239de" "sha256-WtYyyf7AL+jtYY368X26PTnKSBUSZ9+IZjod/T5Oceg=";
  # Sparse: the repository carries hundreds of megabytes of models.
  tinyasr = fetchFromGitHub {
    owner = "dkaraush";
    repo = "tinyasr";
    rev = "bd8e59900de75a18ce1dc0041d6afb703a53c117";
    sparseCheckout = [
      "include"
      "src"
    ];
    hash = "sha256-xQwPn89BkFULJxH/kDTpXe3YSpYrksHdUilQkP0StYc=";
  };
  tinylid = fetch "dkaraush" "tinylid" "dc720ee2289ff0cbf5959a888294be1b928ac072" "sha256-TkcjSxOD2fCSXPLwhI7aHKNgEakmUAm6DGlMpLxSuRQ=";
  tmath = fetch "desktop-app" "tmath" "07d318749f99f6fb876d94191fb816595eb32eb3" "sha256-Ce1x3Xhawp0h5wSi3GDwrxDMD7jMCIXygvD5XwFSOKs=";
  tmarkdown = fetch "desktop-app" "tmarkdown" "dd7cf4866be733acc1e22becc257143f4720c198" "sha256-CUKGiB0XCuGtEI50Ebmkr4aIX1GH+FdC8PpeunYGxU4=";
in
stdenv.mkDerivation {
  pname = "tdesktop-rust";
  version = "0-unstable";

  src = runCommand "tdesktop-rust-src" { } ''
    mkdir -p $out/tinyasr $out/tdesktop_rust/src
    cp -r ${tlottie} $out/tlottie
    cp -r ${tinylid} $out/tinylid
    cp -r ${tmath} $out/tmath
    cp -r ${tmarkdown} $out/tmarkdown
    cp -r ${wallet-engine.src} $out/wallet-engine
    # tinyasr's models are hundreds of megabytes the library doesn't need.
    cp -r ${tinyasr}/{Cargo.toml,include,src} $out/tinyasr/
    chmod -R u+w $out
    patch -d $out/wallet-engine -p1 < ${patches}/wallet-engine.patch
    cp ${patches}/tdesktop_rust/{Cargo.toml,Cargo.lock} $out/tdesktop_rust/
    printf 'pub use ::tlottie;\npub use ::wallet_engine;\npub use ::tinyasr;\npub use ::tinylid;\npub use ::tmath_c;\npub use ::tmarkdown_c;\n' \
      > $out/tdesktop_rust/src/lib.rs
  '';

  cargoRoot = "tdesktop_rust";
  cargoDeps = rustPlatform.importCargoLock {
    lockFile = "${patches}/tdesktop_rust/Cargo.lock";
  };

  nativeBuildInputs = [
    rustPlatform.cargoSetupHook
    cargo
    rustc
  ];

  buildPhase = ''
    runHook preBuild
    cargo rustc --locked --offline --lib --release \
      --manifest-path tdesktop_rust/Cargo.toml --target-dir target \
      --crate-type staticlib --crate-type cdylib
    runHook postBuild
  '';

  installPhase = ''
    runHook preInstall
    lib=$(find target -path '*/release/libtdesktop_rust.a' | head -1)
    mkdir -p $out/lib $out/include/{tlottie,tinyasr,tinylid,tmath,tmarkdown}
    cp "$lib" $out/lib/
    cp tlottie/include/tlottie.h $out/include/tlottie/
    cp tinyasr/include/tinyasr.h $out/include/tinyasr/
    cp tinylid/include/tinylid.h $out/include/tinylid/
    cp tmath/include/tmath.h $out/include/tmath/
    cp -R tmath/replay/. $out/include/tmath/
    cp tmarkdown/include/tmarkdown.h $out/include/tmarkdown/
    so="$PWD/$(dirname "$lib")/libtdesktop_rust${stdenv.hostPlatform.extensions.sharedLibrary}"
    (cd tdesktop_rust && CARGO_NET_OFFLINE=true ${lib.getExe wallet-engine.bindgen-cpp} \
      --library --out-dir $out/include/wallet_engine "$so")
    runHook postInstall
  '';
}
