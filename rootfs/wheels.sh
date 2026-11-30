# SPDX-License-Identifier: GPL-2.0-only
# shellcheck shell=bash
#
# Wheels for the guest's Python (rootfs/build.sh, rootfs/lock.sh), in
# docker/bench-arm64: its python3.12 is the same python-build-standalone
# release as the image's, on aarch64 Linux, so pip picks the wheels the
# guest needs (cp312, manylinux aarch64, glibc 2.36).
#
# Only pwinput has no wheel on PyPI (a source distribution, pure Python).
# It is built here from its hash-checked sdist with a hash-checked
# setuptools and no build isolation, at SOURCE_DATE_EPOCH, so the wheel's
# bytes are the same every time; its hash is in rootfs/requirements.lock
# like every other wheel's, and pip checks it at install.

HOST_PY=${HOST_PY:-/opt/python3.12/bin/python3.12}

# build_pwinput <build lock> <download dir> <output dir>
build_pwinput() {
	local lock=$1 dl=$2 out=$3 venv
	venv=$(mktemp -d)
	mkdir -p "$dl/build" "$out"
	"$HOST_PY" -m pip download -q --require-hashes --no-deps --no-binary=pwinput \
		--only-binary=setuptools -d "$dl/build" -r "$lock"
	"$HOST_PY" -m venv "$venv"
	"$venv/bin/python" -m pip install -q --no-index --find-links "$dl/build" \
		--require-hashes --no-deps --only-binary=setuptools \
		-r <(grep -i '^setuptools==' "$lock")
	# No compiled files in the wheel, the same time on every file in it.
	PYTHONDONTWRITEBYTECODE=1 "$venv/bin/python" -m pip wheel -q --no-deps --no-build-isolation \
		--no-index --no-binary=pwinput -w "$out" "$dl/build"/pwinput-*.tar.gz
	rm -rf "$venv"
}
