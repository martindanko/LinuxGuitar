#!/usr/bin/env bash
# Downloads third-party dependencies (Dear ImGui, GLM, NeuralAmpModelerCore). Only needs to run once.
# The same versions are pinned in packaging/arch/PKGBUILD (with checksums): change both together.
set -euo pipefail
cd "$(dirname "$0")/.."
IMGUI_TAG="v1.92.9b"
if [ ! -f third_party/imgui/imgui.h ]; then
    echo ">> Downloading Dear ImGui ${IMGUI_TAG} ..."
    rm -rf third_party/imgui
    git clone --depth 1 --branch "${IMGUI_TAG}" https://github.com/ocornut/imgui.git third_party/imgui
    rm -rf third_party/imgui/.git
else
    echo ">> Dear ImGui already present, skipping"
fi
GLM_TAG="1.0.1"
if [ ! -f third_party/glm/glm/glm.hpp ]; then
    echo ">> Downloading GLM ${GLM_TAG} ..."
    tmp="$(mktemp -d)"
    git clone --depth 1 --branch "${GLM_TAG}" https://github.com/g-truc/glm.git "${tmp}/glm"
    rm -rf third_party/glm
    mkdir -p third_party/glm
    cp -r "${tmp}/glm/glm" "${tmp}/glm/copying.txt" third_party/glm/  # headers only
    rm -rf "${tmp}"
else
    echo ">> GLM already present, skipping"
fi
# NeuralAmpModelerCore (MIT) with the two dependencies it needs here: Eigen (MPL 2.0, headers) and nlohmann/json (MIT).
# Pinned to the commit Guitar Studio was tested and benchmarked with.
NAM_COMMIT="d3189ed482ded880c128bf312941266c4fa5ceec"
if [ ! -f third_party/nam/NAM/dsp.h ] || [ ! -f third_party/nam/Dependencies/eigen/Eigen/Core ]; then
    echo ">> Downloading NeuralAmpModelerCore ${NAM_COMMIT:0:7} (with Eigen) ..."
    rm -rf third_party/nam
    git init -q third_party/nam
    git -C third_party/nam remote add origin https://github.com/sdatkinson/NeuralAmpModelerCore.git
    git -C third_party/nam fetch -q --depth 1 origin "${NAM_COMMIT}"
    git -C third_party/nam checkout -q FETCH_HEAD
    git -C third_party/nam submodule update -q --init --depth 1 Dependencies/eigen
    rm -rf third_party/nam/.git third_party/nam/Dependencies/eigen/.git
else
    echo ">> NeuralAmpModelerCore already present, skipping"
fi
