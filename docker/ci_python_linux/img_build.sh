#!/usr/bin/env bash

set -ex

cd $(dirname "$0")
BASEDIR=$(pwd -P)
GITDIR=$(git rev-parse --show-toplevel)

if [[ "${QBDI_ARCH}" = "X86_64" ]]; then
    DOCKER_IMG="quay.io/pypa/manylinux2014_x86_64"
    DOCKER_PLATFORM="linux/amd64"
elif [[ "${QBDI_ARCH}" = "X86" ]]; then
    DOCKER_IMG="quay.io/pypa/manylinux2014_i686"
    DOCKER_PLATFORM="linux/386"
elif [[ "${QBDI_ARCH}" = "AARCH64" ]]; then
    DOCKER_IMG="quay.io/pypa/manylinux2014_aarch64"
    DOCKER_PLATFORM="linux/arm64"
else
    echo "Unknown QBDI_ARCH : ${QBDI_ARCH}"
    exit 1
fi


# the i686 (32-bit) image fails all networking syscalls (socket() -> ENOSYS)
# under Docker's default seccomp profile on some CI runners (legacy
# socketcall() multiplexer not allowlisted for 32-bit binaries). Only relax
# seccomp when explicitly requested by CI, never on a local/dev machine by
# default. The default buildx instance's daemon refuses the security.insecure
# entitlement, so a dedicated builder with that entitlement pre-authorized is
# created instead. "docker build" ignores "docker buildx use" and always
# targets the default builder, so "docker buildx build" is used explicitly to
# actually route the build to that dedicated builder. The builder is created
# once and left running (like the default builder) so its layer cache is
# reused by later calls (whl_build.sh invokes this script again) instead of
# redoing the whole network-dependent install from scratch every time.
if [[ "${QBDI_ARCH}" = "X86" ]] && [[ -n "${QBDI_CI_X86_SECCOMP_UNCONFINED}" ]]; then
    BUILDER_NAME="qbdi_insecure_x86"
    if ! docker buildx inspect "${BUILDER_NAME}" >/dev/null 2>&1; then
        docker buildx create --name "${BUILDER_NAME}" --driver docker-container \
            --buildkitd-flags '--allow-insecure-entitlement security.insecure'
    fi
    docker buildx use "${BUILDER_NAME}"

    DOCKERFILE=$(mktemp)
    {
        echo '# syntax=docker/dockerfile:1.4-labs'
        sed -E 's/^RUN yum update/RUN --security=insecure yum update/' "${BASEDIR}/Dockerfile"
    } > "${DOCKERFILE}"

    docker buildx build "${BASEDIR}" -t pyqbdi_build:base_${QBDI_ARCH} \
            --platform="${DOCKER_PLATFORM}" \
            --allow security.insecure --load \
            --build-arg DOCKER_IMG="${DOCKER_IMG}" \
            --build-arg USER_ID="$(id -u)" \
            -f "${DOCKERFILE}"
else
    docker build "${BASEDIR}" -t pyqbdi_build:base_${QBDI_ARCH} \
            --platform="${DOCKER_PLATFORM}" \
            --build-arg DOCKER_IMG="${DOCKER_IMG}" \
            --build-arg USER_ID="$(id -u)" \
            -f "${BASEDIR}/Dockerfile"
fi

