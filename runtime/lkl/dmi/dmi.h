/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Toontown-Rewritten-NX (unofficial): LKL's SMBIOS table (ADR 0030). LKL has no firmware,
 * so it has no table for the kernel to find. arch/lkl/kernel/dmi.c builds
 * one in a 64 KB window of its own memory, and the kernel's non-EFI scan
 * (drivers/firmware/dmi_scan.c), which looks for an entry point in the
 * 64 KB from SMBIOS_ENTRY_POINT_SCAN_START, is pointed at it: every address
 * in that range is the same offset into the window.
 */
#ifndef _ASM_LKL_DMI_H
#define _ASM_LKL_DMI_H

#include <linux/slab.h>

#define LKL_SMBIOS_BASE 0xF0000UL
#define LKL_SMBIOS_SIZE 0x10000UL

extern char lkl_smbios[LKL_SMBIOS_SIZE];

static inline void __iomem *lkl_smbios_map(unsigned long addr, unsigned long len)
{
	if (addr < LKL_SMBIOS_BASE || addr - LKL_SMBIOS_BASE + len > LKL_SMBIOS_SIZE)
		return NULL;
	return (void __iomem *)(lkl_smbios + (addr - LKL_SMBIOS_BASE));
}

#define dmi_early_remap(x, l)	lkl_smbios_map(x, l)
#define dmi_early_unmap(x, l)	do { } while (0)
#define dmi_remap(x, l)		lkl_smbios_map(x, l)
#define dmi_unmap(x)		do { } while (0)
#define dmi_alloc(l)		kzalloc(l, GFP_KERNEL)

#endif
