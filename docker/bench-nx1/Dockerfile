# SPDX-License-Identifier: GPL-2.0-only
#
# The bench plus qemu-user, for the nx1-like mode (make test-nx1like, ADR
# 0032): gx-bench runs under `qemu-aarch64 -cpu cortex-a57`, the Switch 1's
# CPU, so any instruction an A57 does not have (LSE atomics, ARMv8.1 and
# later, SVE) stops the run where it is executed: in gx, in the guest's
# Python, in Box64 or in the code Box64's recompiler writes. The bench
# itself runs natively on Apple silicon, an ARMv8.5 CPU, and cannot tell.
#
# BASE is the bench-arm64 image the Makefile built (its tag follows that
# Dockerfile); apt reads the snapshot that image is set to.
ARG BASE
FROM ${BASE}
RUN set -eux; \
    apt-get -o Acquire::Retries=5 update; \
    DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends qemu-user; \
    rm -rf /var/lib/apt/lists/*; \
    qemu-aarch64 -cpu help | grep -qw cortex-a57
