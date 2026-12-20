{ pkgs ? import <nixpkgs> {} }:

with pkgs;

stdenv.mkDerivation {
  pname = "flintos";
  version = "unstable";
  src = ./.;

  nativeBuildInputs = [
    scons
    pkg-config
    python3
    uv
  ];

  buildInputs = [
    gcc-arm-embedded
    cryptopp
    libusb1
  ];

  dontConfigure = true;

  buildPhase = ''
    export UV_CACHE_DIR="$TMPDIR/uv-cache"
    export UV_PROJECT_ENVIRONMENT="$TMPDIR/uv-venv"
    scons -j''${NIX_BUILD_CORES:-1} usb_charging=0 compile_commands=0
  '';

  checkPhase = ''
    export UV_CACHE_DIR="$TMPDIR/uv-cache"
    export UV_PROJECT_ENVIRONMENT="$TMPDIR/uv-venv"
    scons -j''${NIX_BUILD_CORES:-1} usb_charging=0 compile_commands=0 check
  '';

  doCheck = true;

  installPhase = ''
    mkdir -p "$out"
    install -m0644 build/hp39gii/Bootloader/FlintOS-hp39gii-OSLoader.sb "$out/FlintOS-hp39gii-OSLoader.sb"
    install -m0644 build/hp39gii/System/FlintOS-hp39gii.sys "$out/FlintOS-hp39gii.sys"
  '';
}
