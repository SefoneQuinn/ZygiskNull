#!/usr/bin/env bash
# Builds the arm64 flashable zip.
#   bash build.sh
# Output: out/ZygiskNull-v<version>-arm64-flashable.zip
# Overrides: NDK, ANDROID_JAR, D8_JAR, ZN_TOOLS (cache directory).

set -euo pipefail

API=26
NDK_VER=r27c
cd "$(dirname "${BASH_SOURCE[0]}")"
ROOT="$PWD"
OUT="$ROOT/out"
STAGE="$OUT/stage"
TOOLS="${ZN_TOOLS:-$HOME/.zygisknull-build}"
VERSION="$(sed -n 's/^version=v\{0,1\}\([0-9][0-9.]*\).*/\1/p' module.prop | head -1)"
VERSION="${VERSION:-dev}"
ZIP_OUT="$OUT/ZygiskNull-v$VERSION-arm64-flashable.zip"

say()  { printf '\n=== %s\n' "$*"; }
info() { printf '    %s\n' "$*"; }
die()  { printf '\nERROR: %s\n' "$*" >&2; exit 1; }
have() { command -v "$1" >/dev/null 2>&1; }

IS_TERMUX=0
if [ -n "${TERMUX_VERSION:-}" ] || [ -d /data/data/com.termux/files/usr ]; then IS_TERMUX=1; fi
ARCH="$(uname -m)"

download() { # download <dest> <url> [<url> ...]  -> tries each url until one works
    local dest="$1"; shift
    local u
    mkdir -p "$(dirname "$dest")"
    for u in "$@"; do
        info "downloading $u"
        if have curl; then
            curl -fL --retry 3 --connect-timeout 20 -o "$dest.part" "$u" && { mv "$dest.part" "$dest"; return 0; }
        elif have wget; then
            wget -q --show-progress -O "$dest.part" "$u" && { mv "$dest.part" "$dest"; return 0; }
        else
            die "need curl or wget"
        fi
        rm -f "$dest.part"
    done
    return 1
}

# sanity
say "Checking tools"
MISSING=""
for t in java javac jar unzip; do have "$t" || MISSING="$MISSING $t"; done
if [ -n "$MISSING" ]; then
    echo "Missing:$MISSING"
    if [ "$IS_TERMUX" = 1 ]; then
        echo "Install:  pkg install openjdk-17 unzip zip curl clang"
    else
        echo "Install:  sudo apt update && sudo apt install -y openjdk-17-jdk-headless unzip zip curl"
    fi
    exit 1
fi
have zip || info "note: 'zip' not found, will fall back to 'jar' for packing"
info "host: $(uname -s) $ARCH   termux=$IS_TERMUX   version=$VERSION"

# Magisk needs Unix line endings.
for f in module.prop customize.sh uninstall.sh config.xml META-INF/com/google/android/update-binary META-INF/com/google/android/updater-script; do
    if grep -q $'\r' "$f" 2>/dev/null; then info "fixing CRLF in $f"; sed -i 's/\r$//' "$f"; fi
done

case "$ROOT" in /mnt/[a-z]/*) info "Windows drive ($ROOT): copy into ~/ if the build fails";; esac

# toolchain
say "Locating C/C++ toolchain"
CC=""; CXX=""; STRIP=""; NM=""; NDK_MODE=0

pick_ndk_toolchain() { # pick_ndk_toolchain <ndk dir>
    local ndk="$1" host bin
    for host in linux-x86_64 linux-aarch64 darwin-x86_64; do
        bin="$ndk/toolchains/llvm/prebuilt/$host/bin"
        if [ -x "$bin/aarch64-linux-android${API}-clang" ]; then
            CC="$bin/aarch64-linux-android${API}-clang"
            CXX="$bin/aarch64-linux-android${API}-clang++"
            STRIP="$bin/llvm-strip"; NM="$bin/llvm-nm"; NDK_MODE=1
            return 0
        fi
    done
    return 1
}

if [ -n "${NDK:-}" ]; then
    [ -d "$NDK" ] || die "NDK=$NDK does not exist"
    pick_ndk_toolchain "$NDK" || die "no usable aarch64 clang in $NDK/toolchains/llvm/prebuilt/*/bin (wrong host build of the NDK? the Google download only runs on x86_64 Linux)"
elif [ "$IS_TERMUX" = 0 ] && [ "$(uname -s)" = Linux ] && [ "$ARCH" = x86_64 ]; then
    NDK_DIR="$TOOLS/android-ndk-$NDK_VER"
    if ! pick_ndk_toolchain "$NDK_DIR" 2>/dev/null; then
        info "NDK $NDK_VER not found, downloading (~600 MB, one time only)"
        download "$TOOLS/ndk.zip" "https://dl.google.com/android/repository/android-ndk-$NDK_VER-linux.zip" \
            || die "could not download the NDK. Check your internet connection, or download it manually and run:  NDK=/path/to/android-ndk-$NDK_VER bash build.sh"
        unzip -q -o "$TOOLS/ndk.zip" -d "$TOOLS" || die "NDK unzip failed (disk full?)"
        rm -f "$TOOLS/ndk.zip"
        pick_ndk_toolchain "$NDK_DIR" || die "NDK unpacked but clang not found in $NDK_DIR"
    fi
elif [ "$IS_TERMUX" = 1 ]; then
    have clang && have clang++ || die "Termux needs clang:  pkg install clang"
    CC=clang; CXX=clang++
    have llvm-strip && STRIP=llvm-strip || { have strip && STRIP=strip; } || true
    have llvm-nm && NM=llvm-nm || { have nm && NM=nm; } || true
    info "using Termux's own clang (targets Android directly; API level is whatever Termux uses)"
else
    die "this machine ($(uname -s)/$ARCH) can't run Google's NDK. Set NDK=/path/to/an/ndk that runs here, or build on WSL/Linux x86_64."
fi
info "CC  = $CC"
info "CXX = $CXX"
[ -n "$STRIP" ] || info "(no strip tool found, binaries will just be bigger)"

strip_it() { [ -n "$STRIP" ] && "$STRIP" --strip-all "$1" 2>/dev/null || true; }

# android.jar and d8
say "Locating android.jar and d8"
mkdir -p "$TOOLS"

jar_ok() { # a real android.jar must contain the framework classes we compile against
    local listing
    [ -f "$1" ] || return 1
    listing="$(unzip -Z1 "$1" 2>/dev/null || true)"   # captured, not piped: grep -q + pipefail = SIGPIPE false negatives
    case "$listing" in *android/hardware/camera2/CameraManager.class*) return 0;; esac
    return 1
}

find_android_jar() {
    local j
    if [ -n "${ANDROID_JAR:-}" ]; then
        if jar_ok "$ANDROID_JAR"; then return 0; fi
        info "ignoring ANDROID_JAR=$ANDROID_JAR (missing or not a real android.jar)"
        ANDROID_JAR=""
    fi
    for sdk in "${ANDROID_HOME:-}" "${ANDROID_SDK_ROOT:-}"; do
        [ -n "$sdk" ] || continue
        j="$(ls -d "$sdk"/platforms/android-*/android.jar 2>/dev/null | sort -V | tail -1 || true)"
        if [ -n "$j" ] && jar_ok "$j"; then ANDROID_JAR="$j"; return 0; fi
    done
    if jar_ok "$TOOLS/android.jar"; then ANDROID_JAR="$TOOLS/android.jar"; return 0; fi
    rm -f "$TOOLS/android.jar"
    local z
    for z in platform-35_r01 platform-33_r02 platform-34_r03 platform-34_r02; do
        if download "$TOOLS/$z.zip" "https://dl.google.com/android/repository/$z.zip"; then
            rm -rf "$TOOLS/_aj"; mkdir -p "$TOOLS/_aj"
            if unzip -q -j -o "$TOOLS/$z.zip" '*/android.jar' -d "$TOOLS/_aj" && jar_ok "$TOOLS/_aj/android.jar"; then
                mv "$TOOLS/_aj/android.jar" "$TOOLS/android.jar"; rm -rf "$TOOLS/_aj" "$TOOLS/$z.zip"
                ANDROID_JAR="$TOOLS/android.jar"; return 0
            fi
            rm -rf "$TOOLS/_aj" "$TOOLS/$z.zip"
        fi
    done
    return 1
}
find_android_jar || die "could not get android.jar. Put one at $TOOLS/android.jar (from any Android SDK: platforms/android-34/android.jar) or set ANDROID_JAR=/path"
info "android.jar = $ANDROID_JAR"

find_d8() {
    local j v
    if [ -n "${D8_JAR:-}" ] && [ -f "$D8_JAR" ]; then return 0; fi
    for sdk in "${ANDROID_HOME:-}" "${ANDROID_SDK_ROOT:-}"; do
        [ -n "$sdk" ] || continue
        j="$(ls -d "$sdk"/build-tools/*/lib/d8.jar 2>/dev/null | sort -V | tail -1 || true)"
        if [ -n "$j" ]; then D8_JAR="$j"; return 0; fi
    done
    if [ -f "$TOOLS/r8.jar" ]; then D8_JAR="$TOOLS/r8.jar"; return 0; fi
    for v in 8.5.35 8.3.37 8.2.47 8.1.72; do
        if download "$TOOLS/r8.jar" "https://dl.google.com/dl/android/maven2/com/android/tools/r8/$v/r8-$v.jar"; then
            D8_JAR="$TOOLS/r8.jar"; return 0
        fi
    done
    return 1
}
find_d8 || die "could not get d8. Download r8-*.jar from https://maven.google.com (com.android.tools:r8) to $TOOLS/r8.jar or set D8_JAR=/path"
info "d8 jar     = $D8_JAR"

# build
rm -rf "$OUT"
mkdir -p "$STAGE/zygisk" "$STAGE/META-INF/com/google/android" "$OUT/classes" "$OUT/dexout"

say "1/3  zygisknull.dex (Java -> dex)"
JAVA_SRCS=()
while IFS= read -r f; do JAVA_SRCS+=("$f"); done < <(find src/dex/src -name '*.java' | sort)
[ "${#JAVA_SRCS[@]}" -gt 0 ] || die "no Java sources found in src/dex/src"
javac -encoding UTF-8 -nowarn -Xlint:-options -source 8 -target 8 \
    -bootclasspath "$ANDROID_JAR" -d "$OUT/classes" "${JAVA_SRCS[@]}" \
    || die "Java compile failed (see messages above)"
( cd "$OUT/classes" && jar cf "$OUT/classes.jar" . )
java -cp "$D8_JAR" com.android.tools.r8.D8 --release --min-api "$API" \
    --lib "$ANDROID_JAR" --output "$OUT/dexout" "$OUT/classes.jar" \
    || die "d8 failed (see messages above)"
[ -f "$OUT/dexout/classes.dex" ] || die "d8 produced no classes.dex"
cp "$OUT/dexout/classes.dex" "$STAGE/zygisknull.dex"
[ "$(head -c 3 "$STAGE/zygisknull.dex")" = "dex" ] || die "zygisknull.dex does not look like a dex file"
info "zygisknull.dex  $(wc -c < "$STAGE/zygisknull.dex") bytes"

say "2/3  zygisk/arm64-v8a.so (C++ module)"
SO="$STAGE/zygisk/arm64-v8a.so"
CXXFLAGS=(-shared -fPIC -std=c++17 -O2 -fvisibility=hidden -fno-rtti
          -ffunction-sections -fdata-sections -Wall -Wno-unused-parameter -I src/native)
LDFLAGS=(-Wl,--version-script=src/native/zygisk.map -Wl,--exclude-libs,ALL
         -Wl,--hash-style=both -Wl,--gc-sections -Wl,-z,max-page-size=16384 -llog -ldl)
CPP_SRCS=(src/native/*.cpp)
if ! "$CXX" "${CXXFLAGS[@]}" "${CPP_SRCS[@]}" -o "$SO" -static-libstdc++ "${LDFLAGS[@]}"; then
    info "retrying without -static-libstdc++"
    "$CXX" "${CXXFLAGS[@]}" "${CPP_SRCS[@]}" -o "$SO" "${LDFLAGS[@]}" \
        || die "C++ build failed"
fi
strip_it "$SO"
if grep -aq 'libc++_shared.so' "$SO"; then
    die "libc++_shared.so dependency: build with the NDK on Linux or WSL"
fi
if [ -n "$NM" ]; then
    SYMS="$("$NM" -D --defined-only "$SO" 2>/dev/null || true)"
    if [ -n "$SYMS" ]; then
        case "$SYMS" in *zygisk_module_entry*) info "exports OK (zygisk_module_entry present)";;
            *) die "zygisk_module_entry is not exported from the .so, Zygisk would refuse to load it";; esac
    fi
fi
info "arm64-v8a.so  $(wc -c < "$SO") bytes"

say "3/3  Packing flashable zip"
cp module.prop customize.sh uninstall.sh config.xml "$STAGE/"
cp META-INF/com/google/android/update-binary META-INF/com/google/android/updater-script "$STAGE/META-INF/com/google/android/"
chmod 755 "$STAGE/META-INF/com/google/android/update-binary" "$STAGE/uninstall.sh"
chmod 644 "$STAGE/zygisknull.dex" "$SO" "$STAGE/module.prop" "$STAGE/customize.sh" "$STAGE/config.xml"
rm -f "$ZIP_OUT"
if have zip; then
    ( cd "$STAGE" && zip -r9Xq "$ZIP_OUT" . )
else
    jar --create --no-manifest --file "$ZIP_OUT" -C "$STAGE" .
fi
[ -f "$ZIP_OUT" ] || die "packing failed"
( unzip -l "$ZIP_OUT" | sed 's/^/    /' )

say "DONE"
info "$ZIP_OUT  ($(wc -c < "$ZIP_OUT") bytes)"

# Also drop a copy somewhere easy to pick up from the phone.
COPIED=""
if [ "$IS_TERMUX" = 1 ] && [ -d "$HOME/storage/downloads" ]; then
    cp "$ZIP_OUT" "$HOME/storage/downloads/" && COPIED="$HOME/storage/downloads/"
elif grep -qi microsoft /proc/version 2>/dev/null && have cmd.exe && have wslpath; then
    WINHOME="$(wslpath "$(cmd.exe /c 'echo %USERPROFILE%' 2>/dev/null | tr -d '\r')" 2>/dev/null || true)"
    if [ -n "$WINHOME" ] && [ -d "$WINHOME/Downloads" ]; then
        cp "$ZIP_OUT" "$WINHOME/Downloads/" && COPIED="$WINHOME/Downloads/"
    fi
fi
[ -n "$COPIED" ] && info "also copied to $COPIED"
info "Flash and reboot."
