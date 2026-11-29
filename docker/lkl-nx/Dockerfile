# SPDX-License-Identifier: GPL-2.0-only
#
# The devkit plus what a Linux kernel build needs on its host (flex, bison,
# bc, libelf), for LKL compiled with devkitA64 for the console (make lkl-nx,
# runtime/lkl/build.sh nx). Chromium NX installs the same packages into its
# devkit container (gx/build-nx.sh). Kept apart from docker/ounce-devkit so
# the NRO builds keep their image.
#
# BASE is the ounce-devkit image the Makefile built (its tag follows that
# Dockerfile). The Debian packages come from the snapshot bench-arm64 uses.
ARG BASE
FROM ${BASE}
ARG DEBIAN_SNAPSHOT=20261120T000000Z
RUN set -eux; \
    rm -f /etc/apt/sources.list.d/debian.sources /etc/apt/sources.list.d/bookworm-backports.list; \
    printf '%s\n' \
      "deb [check-valid-until=no] http://snapshot.debian.org/archive/debian/${DEBIAN_SNAPSHOT} bookworm main" \
      "deb [check-valid-until=no] http://snapshot.debian.org/archive/debian-security/${DEBIAN_SNAPSHOT} bookworm-security main" \
      > /etc/apt/sources.list; \
    mv /etc/apt/sources.list.d/devkitpro.list /tmp/ 2>/dev/null || true; \
    apt-get -o Acquire::Retries=5 update; \
    DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
      flex bison bc libelf-dev cpio rsync build-essential git; \
    rm -rf /var/lib/apt/lists/*
