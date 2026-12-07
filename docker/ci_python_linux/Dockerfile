ARG DOCKER_IMG="quay.io/pypa/manylinux2014"

FROM $DOCKER_IMG

ENV USER="docker" \
    HOME="/home/docker" \
    PREFIX="/usr" \
    QBDI_PLATFORM="linux" \
    PYTHON_OPT="/opt/python" \
    CLICOLOR_FORCE=1 \
    CCACHE_VERSION="4.11.3" \
    CCACHE_HASH="28a407314f03a7bd7a008038dbaffa83448bc670e2fc119609b1d99fb33bb600"

ARG USER_ID=1000

# create a user
RUN echo "$USER:x:$USER_ID:$USER_ID::$HOME:/bin/bash" >> /etc/passwd && \
    echo "$USER:x:$USER_ID:" >> /etc/group && \
    mkdir -p "$HOME" && chown "$USER_ID:$USER_ID" "$HOME"

# Get latest package list, upgrade packages, install required packages
# and cleanup to keep container as small as possible
RUN yum update -y && \
    yum install -y \
        bash \
        wget \
        ca-certificates && \
    (yum install -y ccache || true) && \
    yum clean all

RUN /opt/python/cp311-cp311/bin/pip install ninja==1.10.0.post2

ENV PATH=$PATH:/opt/python/cp311-cp311/bin/ \
    CCACHE_URL="https://github.com/ccache/ccache/releases/download/v${CCACHE_VERSION}/ccache-${CCACHE_VERSION}.tar.gz" \
    CCACHE_ARCHIVE="ccache-${CCACHE_VERSION}.tar.gz" 

RUN if ! which ccache >/dev/null 2>&1; then \
        set -ex; \
        cd /tmp; \
        wget "${CCACHE_URL}" -O "${CCACHE_ARCHIVE}"; \
        (echo "${CCACHE_HASH} ${CCACHE_ARCHIVE}" | sha256sum -c -) || exit 1; \
        tar xf "${CCACHE_ARCHIVE}"; \
        cd "/tmp/ccache-${CCACHE_VERSION}"; \
        mkdir build && cd build; \
        cmake .. -G Ninja -DCMAKE_BUILD_TYPE=Release -DZSTD_FROM_INTERNET=ON; \
        ninja install; \
        cd /; \
        rm -rf "/tmp/ccache-${CCACHE_VERSION}" "/tmp/${CCACHE_ARCHIVE}"; \
    fi

WORKDIR $HOME

USER $USER

