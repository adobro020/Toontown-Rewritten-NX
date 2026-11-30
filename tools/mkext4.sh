#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-only
#
# A directory as an ext4 image that is the same bytes every time (the
# guest's root, rootfs/build.sh). The method is runtime/build-bench.sh's
# (Phase 3), plus a size computed from the files themselves:
#
#   tools/mkext4.sh <dir> <image> <label> <uuid> <hash seed> <time> [files list]
#
# - every file, the image's superblock and every inode get <time>;
# - fixed UUID and directory hash seed; no backup superblocks (mke2fs stamps
#   them with the real time and debugfs only sets the primary);
# - no journal: the image is only ever mounted read-only;
# - the size follows the files' apparent sizes, not the blocks the build
#   machine's file system happened to use.
# [files list] gets "<sha256> <size> <path>" per file, for comparing builds.
set -euo pipefail

dir=$1 image=$2 label=$3 uuid=$4 seed=$5 t=$6 list=${7:-}

# Blocks of 4 KB: each file's data rounded up, a block per directory and per
# long symbolic link; then a quarter more and 16 MB for inodes, the bitmaps
# and the group descriptors.
blocks=$(find "$dir" -printf '%y %s\n' | awk '
	$1 == "f" { b += int(($2 + 4095) / 4096) }
	$1 == "d" { b += 1 }
	$1 == "l" && $2 > 59 { b += 1 }
	END { print b }')
size_kb=$(( (blocks * 4 * 5 / 4 + 16384 + 1023) / 1024 * 1024 ))
count=$(find "$dir" | wc -l)

find "$dir" -exec touch -h -d "@$t" {} +
rm -f "$image"
E2FSPROGS_FAKE_TIME=$t mke2fs -q -t ext4 -b 4096 -L "$label" -U "$uuid" \
	-O sparse_super2,^has_journal -N $((count + count / 4 + 64)) \
	-E root_owner=0:0,hash_seed="$seed",num_backup_sb=0,lazy_itable_init=0 \
	-d "$dir" "$image" "${size_kb}k"
# mke2fs 1.47.0 stamps the inodes it makes, and the superblock, with the real
# time whatever E2FSPROGS_FAKE_TIME says: set them afterwards (and debugfs's
# own close with its fake clock).
script=$(mktemp)
{
	for f in wtime mtime mkfs_time lastcheck; do echo "ssv $f $t"; done
	for ((i = 1; i <= count + 16; i++)); do
		for f in atime ctime mtime crtime; do echo "sif <$i> $f $t"; done
	done
} >"$script"
E2FSPROGS_FAKE_TIME=$t debugfs -w -f "$script" "$image" >/dev/null 2>&1
rm -f "$script"
e2fsck -fn "$image" >/dev/null
if [ -n "$list" ]; then
	(cd "$dir" && find . -type f -printf '%P\n' | LC_ALL=C sort | while read -r f; do
		printf '%s %s %s\n' "$(sha256sum "$f" | cut -d' ' -f1)" "$(stat -c %s "$f")" "/$f"
	done) >"$list"
fi
