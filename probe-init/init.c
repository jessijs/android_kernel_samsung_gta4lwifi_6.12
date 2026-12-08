// SPDX-License-Identifier: GPL-2.0-only
/*
 * gta4lwifi phase-1 "probe init".
 *
 * A tiny static /init for the 6.12 bring-up boot image. It does NOT start
 * Android (no /data, no vendor, nothing that could ask for a wipe). It:
 *   1. mounts proc/sys/dev/debugfs/pstore
 *   2. waits for devices to probe, then prints a report to the kernel log
 *      (visible on screen via fbcon and saved in ramoops)
 *   3. saves the full dmesg + report to the "cache" partition
 *      (/cache/k612/boot.log) if the eMMC came up
 *   4. reboots into recovery (TWRP) so you can pull the logs
 *
 * Build: aarch64-linux-gnu-gcc -static -Os -o init init.c
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/klog.h>
#include <sys/mount.h>
#include <sys/reboot.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <linux/reboot.h>

#define WAIT_SECONDS 25
#define SHOW_SECONDS 20

static int kmsg = -1;

static void say(const char *fmt, ...)
{
	char buf[1024];
	int n;
	va_list ap;

	va_start(ap, fmt);
	n = vsnprintf(buf, sizeof(buf) - 2, fmt, ap);
	va_end(ap);
	if (n < 0)
		return;
	if (n > (int)sizeof(buf) - 2)
		n = sizeof(buf) - 2;
	if (n == 0 || buf[n - 1] != '\n')
		buf[n++] = '\n';
	if (kmsg >= 0)
		if (write(kmsg, buf, n) < 0) { /* nothing to do */ }
}

/* print a small text file line by line to the kernel log */
static void dump_file(const char *tag, const char *path, int max_lines)
{
	char line[512];
	FILE *f = fopen(path, "r");
	int n = 0;

	if (!f) {
		say("<6>k612: %s: (cannot open %s: %s)", tag, path, strerror(errno));
		return;
	}
	while (fgets(line, sizeof(line), f) && n++ < max_lines) {
		line[strcspn(line, "\n")] = 0;
		say("<6>k612: %s: %s", tag, line);
	}
	if (n == 0)
		say("<6>k612: %s: (empty)", tag);
	fclose(f);
}

static int read_attr(const char *path, char *out, size_t len)
{
	int fd = open(path, O_RDONLY);
	ssize_t r;

	out[0] = 0;
	if (fd < 0)
		return -1;
	r = read(fd, out, len - 1);
	close(fd);
	if (r <= 0)
		return -1;
	out[r] = 0;
	out[strcspn(out, "\n")] = 0;
	return 0;
}

/* find a block device by PARTNAME, return "/dev/<name>" */
static int find_part(const char *partname, char *dev, size_t len)
{
	DIR *d = opendir("/sys/class/block");
	struct dirent *e;
	char path[300], l[256];
	int found = -1;

	if (!d)
		return -1;
	while (found && (e = readdir(d))) {
		FILE *f;

		if (e->d_name[0] == '.')
			continue;
		snprintf(path, sizeof(path), "/sys/class/block/%.200s/uevent", e->d_name);
		f = fopen(path, "r");
		if (!f)
			continue;
		while (fgets(l, sizeof(l), f)) {
			l[strcspn(l, "\n")] = 0;
			if (!strncmp(l, "PARTNAME=", 9) && !strcmp(l + 9, partname)) {
				snprintf(dev, len, "/dev/%.50s", e->d_name);
				found = 0;
				break;
			}
		}
		fclose(f);
	}
	closedir(d);
	return found;
}

static void list_dir(const char *tag, const char *dir)
{
	DIR *d = opendir(dir);
	struct dirent *e;

	if (!d)
		return;
	while ((e = readdir(d)))
		if (e->d_name[0] != '.')
			say("<6>k612: %s: %s", tag, e->d_name);
	closedir(d);
}

static void report_blocks(void)
{
	DIR *d = opendir("/sys/class/block");
	struct dirent *e;
	int count = 0;

	if (!d) {
		say("<4>k612: block: /sys/class/block missing");
		return;
	}
	while ((e = readdir(d))) {
		if (e->d_name[0] == '.')
			continue;
		if (!strncmp(e->d_name, "mmcblk0", 7) && strlen(e->d_name) <= 9)
			say("<6>k612: block: %s", e->d_name);
		count++;
	}
	closedir(d);
	say("<6>k612: block: %d block devices total", count);
}

static void save_log(void)
{
	char dev[64];
	int len, fd;
	char *buf;

	if (find_part("cache", dev, sizeof(dev))) {
		say("<4>k612: save: 'cache' partition not found (eMMC not up?) - log only in ramoops");
		return;
	}
	mkdir("/cache", 0755);
	if (mount(dev, "/cache", "ext4", MS_NOATIME | MS_NODEV | MS_NOSUID, "")) {
		say("<4>k612: save: mount %s on /cache failed: %s", dev, strerror(errno));
		return;
	}
	mkdir("/cache/k612", 0755);

	len = klogctl(10 /* SYSLOG_ACTION_SIZE_BUFFER */, NULL, 0);
	if (len < 4096)
		len = 1 << 20;
	buf = malloc(len);
	if (buf) {
		int n = klogctl(3 /* SYSLOG_ACTION_READ_ALL */, buf, len);

		/* keep the previous log, then write the new one */
		rename("/cache/k612/boot.log", "/cache/k612/boot.prev.log");
		fd = open("/cache/k612/boot.log", O_WRONLY | O_CREAT | O_TRUNC, 0644);
		if (fd >= 0 && n > 0) {
			if (write(fd, buf, n) != n)
				say("<4>k612: save: short write");
			fsync(fd);
			close(fd);
			say("<6>k612: save: wrote %d bytes to cache:/k612/boot.log", n);
		}
		free(buf);
	}
	sync();
	umount("/cache");
}

int main(void)
{
	char buf[256];
	int i;

	mount("devtmpfs", "/dev", "devtmpfs", 0, NULL);
	mount("proc", "/proc", "proc", 0, NULL);
	mount("sysfs", "/sys", "sysfs", 0, NULL);
	mount("debugfs", "/sys/kernel/debug", "debugfs", 0, NULL);
	mkdir("/sys/fs/pstore", 0755);
	mount("pstore", "/sys/fs/pstore", "pstore", 0, NULL);

	kmsg = open("/dev/kmsg", O_WRONLY | O_CLOEXEC);
	say("<5>k612: ===== gta4lwifi 6.12 phase-1 probe init =====");
	for (i = WAIT_SECONDS; i > 0; i -= 5) {
		say("<5>k612: waiting for drivers to probe... %ds", i);
		sleep(5);
	}

	if (!read_attr("/proc/version", buf, sizeof(buf)))
		say("<5>k612: kernel: %s", buf);
	dump_file("cmdline", "/proc/cmdline", 4);
	dump_file("soc", "/sys/devices/soc0/soc_id", 1);
	dump_file("cpus", "/sys/devices/system/cpu/online", 1);
	dump_file("cpufreq0", "/sys/devices/system/cpu/cpufreq/policy0/scaling_cur_freq", 1);
	dump_file("cpufreq4", "/sys/devices/system/cpu/cpufreq/policy4/scaling_cur_freq", 1);
	dump_file("mem", "/proc/meminfo", 2);
	report_blocks();
	dump_file("deferred", "/sys/kernel/debug/devices_deferred", 60);
	list_dir("pstore (previous boot)", "/sys/fs/pstore");

	save_log();

	say("<5>k612: ===== report done, rebooting to recovery in %ds =====", SHOW_SECONDS);
	say("<5>k612: (photo of this screen helps; if it does not reach TWRP, hold Vol Up + Power)");
	sleep(SHOW_SECONDS);
	sync();
	syscall(SYS_reboot, LINUX_REBOOT_MAGIC1, LINUX_REBOOT_MAGIC2,
		LINUX_REBOOT_CMD_RESTART2, "recovery");
	/* fallback */
	reboot(RB_AUTOBOOT);
	for (;;)
		pause();
	return 0;
}
