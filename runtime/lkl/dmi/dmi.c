// SPDX-License-Identifier: GPL-2.0
/*
 * Toontown-Rewritten-NX (unofficial): LKL's SMBIOS table (ADR 0030).
 *
 * A virtual machine's firmware names the hypervisor as the system's maker
 * (QEMU's says "QEMU"). gx is what runs the guest here, so the table says
 * so: maker "Toontown-Rewritten-NX (unofficial)", model "gx", firmware the same. It holds
 * no identifier: no serial number, an all-zero UUID (which the kernel reads
 * as "none"), no board, no chassis, no memory devices. The kernel's own
 * drivers turn it into /sys/class/dmi/id, as on any computer.
 */
#include <linux/dmi.h>
#include <linux/init.h>
#include <linux/string.h>
#include <asm/dmi.h>

#define MAKER "Toontown-Rewritten-NX (unofficial)"
#define MODEL "gx"

char lkl_smbios[LKL_SMBIOS_SIZE] __aligned(16);

/* The structure table starts here in the window (the entry point is at 0). */
#define TABLE_OFFSET 0x100

static size_t __init put_strings(char *p, const char *const *s, int n)
{
	size_t len = 0;

	for (int i = 0; i < n; i++) {
		strcpy(p + len, s[i]);
		len += strlen(s[i]) + 1;
	}
	p[len++] = 0;   /* the set's end */
	return len;
}

static void __init lkl_smbios_build(void)
{
	static const char *const bios[] = { MAKER, MODEL };
	static const char *const system[] = { MAKER, MODEL };
	u8 *ep = (u8 *)lkl_smbios, *t = (u8 *)lkl_smbios + TABLE_OFFSET, *s = t;
	u64 table = LKL_SMBIOS_BASE + TABLE_OFFSET;
	u32 len;
	u8 sum = 0;

	/* Type 0, BIOS information (SMBIOS 3.0, 24 bytes). */
	s[0] = 0;
	s[1] = 0x18;
	s[2] = 0;  s[3] = 0;           /* handle 0 */
	s[4] = 1;                      /* vendor: string 1 */
	s[5] = 2;                      /* version: string 2 */
	s[8] = 0;                      /* release date: none */
	s[0x0a] = 1 << 3;              /* characteristics not supported */
	s[0x14] = 0xff; s[0x15] = 0xff; /* no release numbers */
	s[0x16] = 0xff; s[0x17] = 0xff; /* no embedded controller */
	s += s[1];
	s += put_strings((char *)s, bios, 2);

	/* Type 1, system information (27 bytes): maker and model only; the
	 * UUID all zero, so none. */
	s[0] = 1;
	s[1] = 0x1b;
	s[2] = 1;  s[3] = 0;           /* handle 1 */
	s[4] = 1;                      /* manufacturer: string 1 */
	s[5] = 2;                      /* product name: string 2 */
	s[0x18] = 6;                   /* wake-up type: power switch */
	s += s[1];
	s += put_strings((char *)s, system, 2);

	/* Type 127, end of table. */
	s[0] = 127;
	s[1] = 4;
	s[2] = 2;  s[3] = 0;
	s += 4;
	s[0] = 0; s[1] = 0;
	s += 2;
	len = s - t;

	/* The SMBIOS 3.0 entry point (24 bytes). */
	memcpy(ep, "_SM3_", 5);
	ep[6] = 24;                    /* entry point length */
	ep[7] = 3; ep[8] = 0; ep[9] = 0; /* SMBIOS 3.0.0 */
	ep[10] = 1;                    /* entry point revision */
	for (int i = 0; i < 4; i++)    /* the table's size (at most), little-endian */
		ep[12 + i] = len >> (8 * i);
	for (int i = 0; i < 8; i++)    /* where it is */
		ep[16 + i] = table >> (8 * i);
	for (int i = 0; i < 24; i++)
		sum += ep[i];
	ep[5] = -sum;
}

static int __init lkl_dmi_init(void)
{
	lkl_smbios_build();
	dmi_setup();
	return 0;
}
/* Before dmi-id's arch_initcall, which makes /sys/class/dmi/id. */
core_initcall(lkl_dmi_init);
