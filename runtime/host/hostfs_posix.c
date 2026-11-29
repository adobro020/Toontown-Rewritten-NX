// SPDX-License-Identifier: GPL-2.0-only
//
// TTR NX2 (unofficial) - the host's half of hostfs on the PC bench.
//
// The kernel's half of hostfs (UML's fs/hostfs, built into LKL by
// runtime/lkl/build.sh) calls the program through lkl_hostfs_ops. On the
// console those calls are hostfs_nx.c's, on Horizon's file API. Here they are
// the kernel's own userspace half, fs/hostfs/hostfs_user.c from the pinned
// LKL tree (copied to build/lkl-bench/ by the LKL build), compiled against
// glibc. Its function names are those of LKL's wrappers in lkl.o, so they are
// renamed on the way in.
#define _GNU_SOURCE
#define stat_file hu_stat_file
#define access_file hu_access_file
#define open_file hu_open_file
#define open_dir hu_open_dir
#define seek_dir hu_seek_dir
#define read_dir hu_read_dir
#define close_file hu_close_file
#define replace_file hu_replace_file
#define close_dir hu_close_dir
#define read_file hu_read_file
#define write_file hu_write_file
#define lseek_file hu_lseek_file
#define fsync_file hu_fsync_file
#define file_create hu_file_create
#define set_attr hu_set_attr
#define make_symlink hu_make_symlink
#define unlink_file hu_unlink_file
#define do_mkdir hu_do_mkdir
#define hostfs_do_rmdir hu_do_rmdir
#define do_mknod hu_do_mknod
#define link_file hu_link_file
#define hostfs_do_readlink hu_do_readlink
#define rename_file hu_rename_file
#define rename2_file hu_rename2_file
#define do_statfs hu_do_statfs
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/sysmacros.h>

// What hostfs_user.c takes from UML's os layer (arch/um/os-Linux), here from
// glibc.
static unsigned int os_major(unsigned long long dev) { return major(dev); }
static unsigned int os_minor(unsigned long long dev) { return minor(dev); }
static unsigned long long os_makedev(unsigned int maj, unsigned int min) { return makedev(maj, min); }
static void panic(const char *fmt, ...) __attribute__((noreturn, format(printf, 1, 2)));
static void panic(const char *fmt, ...)
{
	va_list ap;

	va_start(ap, fmt);
	vfprintf(stderr, fmt, ap);
	va_end(ap);
	abort();
}
#include "hostfs_user.c"

// As in runtime/lkl/hostfs/hostfs_lkl.c, the kernel's side of the table.
struct lkl_hostfs_ops {
	int (*stat_file)(const char *path, struct hostfs_stat *p, int fd);
	int (*access_file)(char *path, int r, int w, int x);
	int (*open_file)(char *path, int r, int w, int append);
	void *(*open_dir)(char *path, int *err_out);
	void (*seek_dir)(void *stream, unsigned long long pos);
	char *(*read_dir)(void *stream, unsigned long long *pos_out, unsigned long long *ino_out,
			  int *len_out, unsigned int *type_out);
	void (*close_file)(void *stream);
	int (*replace_file)(int oldfd, int fd);
	void (*close_dir)(void *stream);
	int (*read_file)(int fd, unsigned long long *offset, char *buf, int len);
	int (*write_file)(int fd, unsigned long long *offset, const char *buf, int len);
	int (*lseek_file)(int fd, long long offset, int whence);
	int (*fsync_file)(int fd, int datasync);
	int (*file_create)(char *name, int mode);
	int (*set_attr)(const char *file, struct hostfs_iattr *attrs, int fd);
	int (*make_symlink)(const char *from, const char *to);
	int (*unlink_file)(const char *file);
	int (*do_mkdir)(const char *file, int mode);
	int (*do_rmdir)(const char *file);
	int (*do_readlink)(char *file, char *buf, int size);
	int (*rename_file)(char *from, char *to);
	int (*rename2_file)(char *from, char *to, unsigned int flags);
	int (*do_statfs)(char *root, long *bsize_out, long long *blocks_out, long long *bfree_out,
			 long long *bavail_out, long long *files_out, long long *ffree_out,
			 void *fsid_out, int fsid_size, long *namelen_out);
} lkl_hostfs_ops;

int hostfs_posix_init(void);
int hostfs_posix_init(void)
{
	lkl_hostfs_ops = (struct lkl_hostfs_ops){
		.stat_file = hu_stat_file,
		.access_file = hu_access_file,
		.open_file = hu_open_file,
		.open_dir = hu_open_dir,
		.seek_dir = hu_seek_dir,
		.read_dir = hu_read_dir,
		.close_file = hu_close_file,
		.replace_file = hu_replace_file,
		.close_dir = hu_close_dir,
		.read_file = hu_read_file,
		.write_file = hu_write_file,
		.lseek_file = hu_lseek_file,
		.fsync_file = hu_fsync_file,
		.file_create = hu_file_create,
		.set_attr = hu_set_attr,
		.make_symlink = hu_make_symlink,
		.unlink_file = hu_unlink_file,
		.do_mkdir = hu_do_mkdir,
		.do_rmdir = hu_do_rmdir,
		.do_readlink = hu_do_readlink,
		.rename_file = hu_rename_file,
		.rename2_file = hu_rename2_file,
		.do_statfs = hu_do_statfs,
	};
	return 0;
}
