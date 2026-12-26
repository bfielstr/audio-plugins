#!/bin/sh
# build.sh [tapr|sweepr|splitr|crunchr|voidr|lfr]: makes plugins/<name>/nt/build/<name>-sim.html, the plug-in's own code as WebAssembly in one
# page that opens in any browser.
# Needs clang with the wasm32 target and wasm-ld (Rust's toolchain and LLVM both have it).
set -e
NAME=${1:-tapr}
cd "$(dirname "$0")/../../.." # plugins/
case $NAME in tapr) SOURCE=TaprNt.cpp ;; sweepr) SOURCE=SweeprNt.cpp ;; splitr) SOURCE=SplitrNt.cpp ;; crunchr) SOURCE=CrunchrNt.cpp ;; voidr) SOURCE=VoidrNt.cpp ;; lfr) SOURCE=LfrNt.cpp ;; *) echo "tapr, sweepr, splitr, crunchr, voidr or lfr" >&2; exit 1 ;; esac
OUT=$NAME/nt/build
mkdir -p "$OUT"
LD=${WASM_LD:-$(command -v wasm-ld || find "$HOME/.rustup/toolchains" -name wasm-ld | head -1)}
SDK=$(xcrun --show-sdk-path)
clang++ --target=wasm32 -std=c++20 -O2 -ffreestanding -fno-exceptions -fno-rtti -fno-math-errno -fno-threadsafe-statics \
    -D__APPLE__ -D__MACH__ -D__arm__ -D_Float16=float -isystem "$SDK/usr/include/c++/v1" -isystem "$SDK/usr/include" \
    -DNT_PLUGIN="\"$NAME/nt/$SOURCE\"" -I../third_party/distingnt/include -I. -c tapr/nt/sim/sim.cpp -o "$OUT/sim.o"
"$LD" --no-entry --strip-all "$OUT/sim.o" -o "$OUT/sim.wasm"
python3 - "$NAME" "$OUT" <<'P'
import base64, sys
name, out = sys.argv[1:]
page = open ("tapr/nt/sim/sim.html").read ()
page = page.replace ("@NAME@", name).replace ("@WASM@", base64.b64encode (open (out + "/sim.wasm", "rb").read ()).decode ())
open (f"{out}/{name}-sim.html", "w").write (page)
P
rm "$OUT/sim.o" "$OUT/sim.wasm"
ls -l "$OUT/$NAME-sim.html"
