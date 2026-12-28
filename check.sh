#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"

work="$PWD/build-check"
offline=0
mkdir -p "$work"
# Serialize access to the shared SDK, model and CMake trees in this checkout.
# Bash keeps descriptor 9 open for the lifetime of the build, including on failure.
exec 9<"$work"
python3 -I -c 'import fcntl; fcntl.flock(9, fcntl.LOCK_EX)'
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
    local digest name
    while read -r digest name; do
        case "$name" in
            share/*) continue ;; # Staged by CMake from the pinned grammar package.
            g2p/english.onnx) continue ;; # Exported below and verified by CMake.
        esac
        fetch "$base/$name" "$work/model/$name" "$digest"
    done < tools/mini-en-v1.sha256
    local checkpoint="$work/model/g2p/g2p_bart_en_us" model="$work/model/g2p/english.onnx"
    mkdir -p "$checkpoint"
    fetch "$base/g2p/g2p_bart_en_us/config.json" "$checkpoint/config.json" 8deb3537fb29c63cd9f20d75515ae06e4c92f1b6db0703a2d45bca95b33a53a4
    fetch "$base/g2p/g2p_bart_en_us/model.safetensors" "$checkpoint/model.safetensors" dc4a02e62d4fcb4bb4097ecf00db89b8e1a12a549a52ab6adfbba220b80a55c5
    if [[ ! -f "$model" ]]; then
        local flags=(--no-project --no-config)
        if [[ $offline == 1 ]]; then flags+=(--offline); fi
        uv run "${flags[@]}" tools/export_g2p.py "$checkpoint" "$model"
    fi
}

lint() {
    uvx --from shellcheck-py==0.12.0.1 shellcheck check.sh
    uvx --from actionlint-py==1.7.12.25 actionlint
    uv run --isolated --no-project --python 3.12 --with pyyaml==6.0.3 python -I tests/ci_workflow.py
    uvx clang-format@23.1.8 --dry-run --Werror include/*.h include/*.hpp src/*.hpp src/*.cpp tests/*.c tests/*.cpp examples/reader/*.cpp examples/reader/*.hpp
    fetch "https://github.com/google/osv-scanner/releases/download/v2.8.1/$scanner" "$work/$scanner" "$scanner_hash"
    chmod +x "$work/$scanner"
    "$work/$scanner" scan source -L conan.lock
}

configure() {
    local deps="${1:-$work/deps}"
    if (( $# )); then shift; fi
    local conan=(uvx conan@2.36.0)
    local install=(--build=missing)
    if [[ $offline == 1 ]]; then
        conan=(uvx --offline conan@2.36.0)
        install=(--no-remote --build=never)
    fi
    "${conan[@]}" profile detect --name "$work/profile" --force
    "${conan[@]}" export recipes/kitten-text-processing --no-remote
    "${conan[@]}" install . -pr:a "$work/profile" -s:a compiler.cppstd=23 --lockfile=conan.lock \
        "${install[@]}" -of "$deps" "$@"
}

wheel() (
    python3 -I tests/wheel_output.py
    local dir="$work/wheel" stage venv python
    if [[ -L "$work/dist" ]]; then echo 'Expected a local dist directory' >&2; exit 1; fi
    mkdir -p "$dir" "$work/dist"
    # Keep staging on the output filesystem for atomic publication.
    stage=$(mktemp -d "$work/dist/.stage.XXXXXXXX")
    trap 'rm -rf "$stage"' EXIT
    venv="$stage/venv"
    uv venv --managed-python --python 3.12 "$venv"
    python="$venv/bin/python"
    if [[ $(uname -s) == Darwin ]]; then
        export MACOSX_DEPLOYMENT_TARGET=14.0
        configure "$dir/deps" -s:h os.version=14.0
    else
        configure "$dir/deps"
    fi
    cmake -S . -B "$dir/build" -UKittenTextProcessing_DIR -DCMAKE_BUILD_TYPE=Release \
        -DKITTEN_CONAN=ON -DKITTEN_STAGE_MINI=ON -DKITTEN_WHEEL=ON -DBUILD_TESTING=OFF \
        -DCMAKE_TOOLCHAIN_FILE="$dir/deps/conan_toolchain.cmake" -DPython3_EXECUTABLE="$python" \
        -DORT_ROOT="$work/$sdk" -DKITTEN_MODEL_DIR="$work/model"
    cmake --build "$dir/build" --target kitten_c --parallel 4
    cmake --install "$dir/build" --prefix "$stage/project"
    uv build --no-config --wheel --python "$python" -Cwheel.platlib=true \
        --out-dir "$stage/dist" "$stage/project"
    local dist="$stage/dist"
    if [[ $(uname -s) == Linux ]]; then
        dist="$stage/repaired"
        AUDITWHEEL_LD_LIBRARY_PATH="$work/$sdk/lib" uvx --from auditwheel==6.8.2 --with patchelf==0.19.3.0 \
            auditwheel repair --plat manylinux_2_39_x86_64 --only-plat -w "$dist" "$stage/dist/"*.whl
    fi
    local wheels=("$dist/"kittencpp-*.whl)
    if [[ ${#wheels[@]} != 1 || ! -f "${wheels[0]}" ]]; then
        echo 'Expected one kittencpp wheel' >&2
        exit 1
    fi
    local file="${wheels[0]}"
    uv pip install --offline --no-deps --python "$python" "$file"
    unset LD_LIBRARY_PATH DYLD_LIBRARY_PATH DYLD_FALLBACK_LIBRARY_PATH
    "$python" -I tests/wheel.py "$work/model" "$file"
    # Python can retain the symlink in sys.prefix while the package path resolves through it.
    ln -s "$venv" "$stage/linked-venv"
    "$stage/linked-venv/bin/python" -I tests/wheel.py "$work/model" "$file"
    if [[ ${1:-} == examples ]]; then
        "$python" -I examples/read-along/generate.py
        "$python" -I tests/read_along.py "$work/read-along"
    fi
    python3 -I tools/publish_wheel.py "$file"
)

test_build() {
    local dir="$work/$1" sanitize=$2 coverage=${3:-OFF}
    # Re-resolve the package after recipe changes, even if the old version is still cached.
    cmake -S . -B "$dir" -UKittenTextProcessing_DIR -DCMAKE_BUILD_TYPE=Release -DCMAKE_EXPORT_COMPILE_COMMANDS=ON \
        -DKITTEN_CONAN=ON -DKITTEN_STAGE_MINI=ON -DKITTEN_TEST_MINI_G2P=ON -DCMAKE_TOOLCHAIN_FILE="$work/deps/conan_toolchain.cmake" \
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
        coverage; wheel examples ;;
    wheel) assets; wheel ;;
    release) assets; configure; test_build release OFF ;;
    coverage) assets; configure; coverage ;;
    offline) offline=1; assets; configure; test_build release OFF ;;
    *) echo 'Usage: ./check.sh [all|release|coverage|offline|wheel]' >&2; exit 2 ;;
esac
