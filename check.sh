#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"

work="$PWD/build-check"
offline=0
mkdir -p "$work"
case "$(uname -s)-$(uname -m)" in
    Darwin-arm64)
        sdk=onnxruntime-osx-arm64-1.32.0
        sdk_hash=8ddca23f532b9d4fbb279ba9b08dab6c0ac94fdc9aec2eb44a1db7049216c043
        scanner=osv-scanner_darwin_arm64
        scanner_hash=93c32a5854767fe0d99a5065ee082d9d9f62a20499b3dae2d0d7d21e62d84fe5
        ;;
    Linux-x86_64)
        sdk=onnxruntime-linux-x64-1.32.0
        sdk_hash=bb169b7e374731730d2ae406fb39de7be4b315f413a9132efe896261c31bb503
        scanner=osv-scanner_linux_amd64
        scanner_hash=57f5f728d1d2e5fe74c38e9e900d3ce707316b206360cfc3a798eb997d183b1f
        ;;
    *) echo 'Supported hosts: Linux x86_64 and macOS arm64' >&2; exit 1 ;;
esac

fetch() {
    local url=$1 file=$2 hash=$3
    if [[ ! -f "$file" ]]; then
        if [[ $offline == 1 ]]; then
            echo "Missing cached asset: $file" >&2
            exit 1
        fi
        curl --proto '=https' --fail --location --silent --show-error --retry 3 "$url" -o "$file.part"
        mv "$file.part" "$file"
    fi
    printf '%s  %s\n' "$hash" "$file" | shasum -a 256 -c -
}

assets() {
    fetch "https://github.com/microsoft/onnxruntime/releases/download/v1.32.0/$sdk.tgz" "$work/$sdk.tgz" "$sdk_hash"
    tar -xzf "$work/$sdk.tgz" -C "$work"
    local base=https://huggingface.co/KittenML/kitten-tts-2-mini/resolve/8e89ae2a718ee4bb893c67d67657e520e6112faf
    mkdir -p "$work/model/g2p"
    fetch "$base/kitten_tts_2_mini.onnx" "$work/model/kitten_tts_2_mini.onnx" fa821c1cdd8f7fbfdbd5d1cae0a767673871d62696b85af7db059a9bd26b42d2
    fetch "$base/voices_en.npz" "$work/model/voices_en.npz" 5c18573d075f53f6f218c2056dfc84ad10e976e81e23d55e5a7a6adc6e9135a4
    fetch "$base/vocab.json" "$work/model/vocab.json" b007200ac2a7973ac25c509f8346815076b9d9f33758cb0bfe4de99e2f58f851
    fetch "$base/g2p/cmu_misaki_us.json" "$work/model/g2p/cmu_misaki_us.json" ae564e1a76df3501058a5ec99d135d016759c9475042fb6c3811374daee1ef04
    local checkpoint="$work/model/g2p/g2p_bart_en_us" model="$work/model/g2p/english.onnx"
    local digest=9f5853fe778b7e13db8b5b2b06ac4378e052c0f82c75075430e782a2227c64d1
    mkdir -p "$checkpoint"
    fetch "$base/g2p/g2p_bart_en_us/config.json" "$checkpoint/config.json" 8deb3537fb29c63cd9f20d75515ae06e4c92f1b6db0703a2d45bca95b33a53a4
    fetch "$base/g2p/g2p_bart_en_us/model.safetensors" "$checkpoint/model.safetensors" dc4a02e62d4fcb4bb4097ecf00db89b8e1a12a549a52ab6adfbba220b80a55c5
    if [[ ! -f "$model" ]]; then
        local flags=(--no-project --no-config)
        if [[ $offline == 1 ]]; then flags+=(--offline); fi
        uv run "${flags[@]}" tools/export_g2p.py "$checkpoint" "$model"
    fi
    printf '%s  %s\n' "$digest" "$model" | shasum -a 256 -c -
}

lint() {
    uvx --from shellcheck-py==0.12.0.1 shellcheck check.sh
    uvx --from actionlint-py==1.7.12.25 actionlint
    uvx clang-format@23.1.8 --dry-run --Werror include/*.h include/*.hpp src/*.hpp src/*.cpp tests/*.c tests/*.cpp examples/reader/*.cpp examples/reader/*.hpp
    fetch "https://github.com/google/osv-scanner/releases/download/v2.8.1/$scanner" "$work/$scanner" "$scanner_hash"
    chmod +x "$work/$scanner"
    "$work/$scanner" scan source -L conan.lock
}

configure() {
    local conan=(uvx conan@2.36.0)
    local install=(--build=missing)
    if [[ $offline == 1 ]]; then
        conan=(uvx --offline conan@2.36.0)
        install=(--no-remote --build=never)
    fi
    "${conan[@]}" profile detect --name "$work/profile" --force
    "${conan[@]}" export recipes/kitten-text-processing --no-remote
    "${conan[@]}" install . -pr:a "$work/profile" -s:a compiler.cppstd=23 --lockfile=conan.lock \
        "${install[@]}" -of "$work/deps"
}

test_build() {
    local dir="$work/$1" sanitize=$2 coverage=${3:-OFF}
    # Re-resolve the package after recipe changes, even if the old version is still cached.
    cmake -S . -B "$dir" -UKittenTextProcessing_DIR -DCMAKE_BUILD_TYPE=Release -DCMAKE_EXPORT_COMPILE_COMMANDS=ON \
        -DKITTEN_CONAN=ON -DKITTEN_TEST_MINI_G2P=ON -DCMAKE_TOOLCHAIN_FILE="$work/deps/conan_toolchain.cmake" \
        -DORT_ROOT="$work/$sdk" -DKITTEN_MODEL_DIR="$work/model" \
        -DKITTEN_STRICT=ON -DKITTEN_SANITIZE="$sanitize" -DKITTEN_COVERAGE="$coverage"
    cmake --build "$dir" --parallel 4
    if [[ "$sanitize" == ON && $(uname -s) == Linux ]]; then
        export ASAN_OPTIONS=detect_leaks=1
    fi
    ctest --test-dir "$dir" --output-on-failure --no-tests=error --timeout 180
}

coverage() {
    local dir="$work/coverage" compiler cov profdata
    mkdir -p "$dir"
    rm -f "$dir"/*.profraw "$dir/lcov.info"
    LLVM_PROFILE_FILE="$dir/%m-%p.profraw" test_build coverage OFF ON
    # Raw profiles are version-specific. Use the Clang selected by CMake.
    IFS= read -r compiler < "$dir/coverage-compiler.txt"
    if [[ $(uname -s) == Darwin ]]; then
        cov=$("$compiler" -print-prog-name=llvm-cov)
        profdata=$("$compiler" -print-prog-name=llvm-profdata)
    else
        local version
        version=$("$compiler" -dumpversion)
        cov=$(command -v "llvm-cov-${version%%.*}" || command -v llvm-cov)
        profdata=$(command -v "llvm-profdata-${version%%.*}" || command -v llvm-profdata)
    fi
    "$profdata" merge -sparse "$dir"/*.profraw -o "$dir/merged.profdata"
    # Include the C wrapper as well as the statically linked C++ engine.
    local shared="$dir/libkitten_c.so"
    if [[ $(uname -s) == Darwin ]]; then shared="$dir/libkitten_c.dylib"; fi
    local args=("$dir/kittencpp" -object "$dir/kitten_test" -object "$dir/frontend_test"
                -object "$shared" -instr-profile="$dir/merged.profdata" -sources "$PWD/src" "$PWD/include")
    "$cov" report "${args[@]}"
    "$cov" export -format=lcov "${args[@]}" > "$dir/lcov.info"
    grep -q '^DA:' "$dir/lcov.info"
}

case "${1:-all}" in
    all) lint; assets; configure; test_build release OFF
        uvx clang-tidy@23.1.8 --quiet -p "$work/release" src/*.cpp tests/*.c tests/*.cpp examples/reader/playback.cpp
        test_build sanitize ON
        coverage ;;
    release) assets; configure; test_build release OFF ;;
    coverage) assets; configure; coverage ;;
    offline) offline=1; assets; configure; test_build release OFF ;;
    *) echo 'Usage: ./check.sh [all|release|coverage|offline]' >&2; exit 2 ;;
esac
