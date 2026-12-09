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
 *   4. phase 2: starts a USB serial (CDC ACM) gadget with a busybox shell
 *      on it; if a PC opens it, the init stays up (debug live, no TWRP
 *      round trip). From that shell: "/init recovery" reboots to TWRP.
 *   5. otherwise reboots into recovery (TWRP) so you can pull the logs
 *
 * Build: aarch64-linux-gnu-gcc -static -Os -o init init.c
 */
#define _GNU_SOURCE
#include <sched.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/klog.h>
#include <sys/ioctl.h>
#include <sys/mount.h>
#include <sys/reboot.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>
#include <linux/reboot.h>

#define WAIT_SECONDS 25
#define SHOW_SECONDS 20
#define USB_WAIT_SECONDS 90
#define BUSYBOX "/bin/busybox"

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

static int copy_file(const char *src, const char *dst, mode_t mode);

static void save_pstore_to_cache(void)
{
	DIR *d = opendir("/sys/fs/pstore");
	struct dirent *e;

	if (!d)
		return;
	while ((e = readdir(d))) {
		char src[300], dst[300], prev[300];

		if (e->d_name[0] == '.')
			continue;
		snprintf(src, sizeof(src), "/sys/fs/pstore/%.200s", e->d_name);
		snprintf(dst, sizeof(dst), "/cache/k612/pstore_%.180s.log", e->d_name);
		snprintf(prev, sizeof(prev), "/cache/k612/pstore_%.180s.prev.log", e->d_name);
		rename(dst, prev);
		if (!copy_file(src, dst, 0644))
			say("<6>k612: save: copied %s to cache:%s", src, dst + 6);
	}
	closedir(d);
}

static void save_log_as(const char *name, int keep_prev)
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

		char path[96], prev[96];

		snprintf(path, sizeof(path), "/cache/k612/%s.log", name);
		snprintf(prev, sizeof(prev), "/cache/k612/%s.prev.log", name);
		/* keep the previous log, then write the new one */
		if (keep_prev)
			rename(path, prev);
		fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
		if (fd >= 0 && n > 0) {
			if (write(fd, buf, n) != n)
				say("<4>k612: save: short write");
			fsync(fd);
			close(fd);
			say("<6>k612: save: wrote %d bytes to cache:%s", n, path + 6);
		}
		free(buf);
	}
	if (keep_prev)
		save_pstore_to_cache();
	sync();
	umount("/cache");
}


static void save_log(void)
{
	save_log_as("boot", 1);
}

static void usb_status(const char *udc_state)
{
	char st[64];

	if (udc_state && udc_state[0] && !read_attr(udc_state, st, sizeof(st)))
		say("<5>k612: usb: udc state '%s'", st);
	dump_file("usb dwc3 mode", "/sys/kernel/debug/usb/4e00000.dwc3/mode", 2);
	dump_file("usb dwc3 link", "/sys/kernel/debug/usb/4e00000.dwc3/link_state", 2);
	list_dir("usb udc", "/sys/class/udc");
	dump_file("usb regdump", "/sys/kernel/debug/usb/4e00000.dwc3/regdump", 400);
	dump_file("usb trace", "/sys/kernel/tracing/trace", 200);
	dump_file("usb role", "/sys/class/usb_role/4e00000.dwc3-role-switch/role", 1);
}

static int write_str(const char *path, const char *val)
{
	int fd = open(path, O_WRONLY);
	ssize_t r;

	if (fd < 0) {
		say("<4>k612: usb: open %s: %s", path, strerror(errno));
		return -1;
	}
	r = write(fd, val, strlen(val));
	close(fd);
	if (r < 0) {
		say("<4>k612: usb: write '%s' to %s: %s", val, path, strerror(errno));
		return -1;
	}
	return 0;
}

static void reboot_recovery(void)
{
	sync();
	syscall(SYS_reboot, LINUX_REBOOT_MAGIC1, LINUX_REBOOT_MAGIC2,
		LINUX_REBOOT_CMD_RESTART2, "recovery");
	reboot(RB_AUTOBOOT);
}

/* configfs CDC ACM gadget on the first UDC; returns 0 if bound */
static int usb_gadget_start(char *udc_state, size_t len)
{
	const char *g = "/sys/kernel/config/usb_gadget/k612";
	char path[256], udc[64] = "";
	DIR *d;
	struct dirent *e;
	int i;

	mkdir("/sys/kernel/config", 0755);
	if (mount("configfs", "/sys/kernel/config", "configfs", 0, NULL) && errno != EBUSY)
		say("<4>k612: usb: mount configfs: %s", strerror(errno));

	/* the UDC may probe late */
	for (i = 0; i < 20 && !udc[0]; i++) {
		d = opendir("/sys/class/udc");
		if (d) {
			while ((e = readdir(d)))
				if (e->d_name[0] != '.') {
					snprintf(udc, sizeof(udc), "%.60s", e->d_name);
					break;
				}
			closedir(d);
		}
		if (!udc[0])
			sleep(1);
	}
	if (!udc[0]) {
		say("<4>k612: usb: no UDC found (dwc3 not probed?)");
		return -1;
	}
	say("<5>k612: usb: UDC %s", udc);

	mkdir(g, 0755);
	snprintf(path, sizeof(path), "%s/idVendor", g);       write_str(path, "0x1d6b");
	snprintf(path, sizeof(path), "%s/idProduct", g);      write_str(path, "0x0104");
	snprintf(path, sizeof(path), "%s/strings/0x409", g);  mkdir(path, 0755);
	snprintf(path, sizeof(path), "%s/strings/0x409/manufacturer", g); write_str(path, "jessijs");
	snprintf(path, sizeof(path), "%s/strings/0x409/product", g);      write_str(path, "gta4lwifi 6.12 k612 shell");
	snprintf(path, sizeof(path), "%s/strings/0x409/serialnumber", g); write_str(path, "k612");
	snprintf(path, sizeof(path), "%s/functions/acm.usb0", g); mkdir(path, 0755);
	snprintf(path, sizeof(path), "%s/configs/c.1", g);    mkdir(path, 0755);
	snprintf(path, sizeof(path), "%s/configs/c.1/strings/0x409", g); mkdir(path, 0755);
	snprintf(path, sizeof(path), "%s/configs/c.1/strings/0x409/configuration", g); write_str(path, "ACM");
	snprintf(path, sizeof(path), "%s/configs/c.1/acm.usb0", g);
	snprintf(udc_state, len, "%s/functions/acm.usb0", g);
	/* configfs resolves the target from the cwd, not the link dir: absolute */
	if (symlink(udc_state, path) && errno != EEXIST)
		say("<4>k612: usb: link acm: %s", strerror(errno));
	/* dwc3 tracepoints: show the endpoint command status if binding fails */
	mount("tracefs", "/sys/kernel/tracing", "tracefs", 0, NULL);
	write_str("/sys/kernel/tracing/events/dwc3/enable", "1");
	snprintf(path, sizeof(path), "%s/UDC", g);
	if (write_str(path, udc))
		return -1;
	snprintf(udc_state, len, "/sys/class/udc/%.60s/state", udc);
	say("<5>k612: usb: ACM gadget bound to %s (Windows: new COM port)", udc);
	return 0;
}

static pid_t spawn_shell(void)
{
	pid_t pid = fork();

	if (pid == 0) {
		int fd;
		struct termios t;

		setsid();
		fd = open("/dev/ttyGS0", O_RDWR);
		if (fd < 0)
			_exit(1);
		ioctl(fd, TIOCSCTTY, 0);
		if (!tcgetattr(fd, &t)) {
			cfmakeraw(&t);
			t.c_lflag |= ISIG | ICANON | ECHO | ECHOE;
			t.c_iflag |= ICRNL;
			t.c_oflag |= OPOST | ONLCR;
			tcsetattr(fd, TCSANOW, &t);
		}
		dup2(fd, 0); dup2(fd, 1); dup2(fd, 2);
		if (fd > 2)
			close(fd);
		setenv("PATH", "/bin:/sbin", 1);
		setenv("HOME", "/", 1);
		setenv("PS1", "k612# ", 1);
		printf("\r\n=== gta4lwifi 6.12 k612 shell === ('/init recovery' = reboot to TWRP)\r\n");
		execl(BUSYBOX, "sh", "-i", (char *)NULL);
		_exit(127);
	}
	return pid;
}

static void usb_shell_or_reboot(void)
{
	char state_path[128], st[64];
	int i, configured = 0;

	if (access(BUSYBOX, X_OK)) {
		say("<4>k612: usb: no busybox in ramdisk");
		return;
	}
	mkdir("/bin", 0755);
	if (fork() == 0) {
		execl(BUSYBOX, "busybox", "--install", "-s", "/bin", (char *)NULL);
		_exit(1);
	}
	wait(NULL);
	state_path[0] = 0;
	if (usb_gadget_start(state_path, sizeof(state_path))) {
		usb_status(NULL);
		save_log_as("usb", 0);
		return;
	}
	usb_status(state_path);
	save_log_as("usb", 0);

	say("<5>k612: usb: waiting %ds for a PC to open the port...", USB_WAIT_SECONDS);
	for (i = 0; i < USB_WAIT_SECONDS; i++) {
		if (!read_attr(state_path, st, sizeof(st)) && !strcmp(st, "configured")) {
			configured = 1;
			break;
		}
		if (i % 15 == 14) {
			usb_status(state_path);
			save_log_as("usb", 0);
		}
		sleep(1);
	}
	if (!configured) {
		say("<4>k612: usb: never configured by a host (state '%s')", st);
		save_log_as("usb", 0);
		return;
	}
	say("<5>k612: usb: host connected, shell on ttyGS0; staying up");
	usb_status(state_path);
	save_log_as("usb", 0);
	for (;;) {
		pid_t pid = spawn_shell(), w;

		do {
			w = wait(NULL);
		} while (w != pid && w != -1);
		sleep(1);
	}
}

#define ANDROID_INIT "/init.android"

static int copy_file(const char *src, const char *dst, mode_t mode)
{
	int in = open(src, O_RDONLY), out;
	char buf[8192];
	ssize_t n;

	if (in < 0)
		return -1;
	out = open(dst, O_WRONLY | O_CREAT | O_TRUNC, mode);
	if (out < 0) {
		close(in);
		return -1;
	}
	while ((n = read(in, buf, sizeof(buf))) > 0) {
		ssize_t off = 0;

		while (off < n) {
			ssize_t w = write(out, buf + off, n - off);

			if (w <= 0) {
				close(in);
				close(out);
				return -1;
			}
			off += w;
		}
	}
	close(in);
	close(out);
	return n < 0 ? -1 : 0;
}

/*
 * Move the helper child into its own tmpfs chroot so Android's FreeRamdisk()
 * removing /proc, /sys, /dev and /bin on rootfs cannot detach our mounts or
 * delete busybox.
 */
static void setup_child_chroot(void)
{
	const char *root = "/.k612_root";

	mkdir(root, 0755);
	if (mount("tmpfs", root, "tmpfs", 0, "size=16M")) {
		say("<4>k612: child: mount tmpfs failed: %s", strerror(errno));
		return;
	}
	mkdir("/.k612_root/bin", 0755);
	mkdir("/.k612_root/dev", 0755);
	mkdir("/.k612_root/proc", 0755);
	mkdir("/.k612_root/sys", 0755);
	mkdir("/.k612_root/cache", 0755);
	copy_file(BUSYBOX, "/.k612_root/bin/busybox", 0755);
	copy_file("/init", "/.k612_root/init", 0755);

	if (chdir(root) || chroot(".")) {
		say("<4>k612: child: chroot failed: %s", strerror(errno));
		return;
	}
	mount("devtmpfs", "/dev", "devtmpfs", 0, NULL);
	mount("proc", "/proc", "proc", 0, NULL);
	mount("sysfs", "/sys", "sysfs", 0, NULL);
	mount("debugfs", "/sys/kernel/debug", "debugfs", 0, NULL);
	mkdir("/sys/fs/pstore", 0755);
	mount("pstore", "/sys/fs/pstore", "pstore", 0, NULL);

	if (fork() == 0) {
		execl(BUSYBOX, "busybox", "--install", "-s", "/bin", (char *)NULL);
		_exit(1);
	}
	wait(NULL);
}

static int cmdline_has(const char *flag)
{
	char buf[2048];
	const char *p;
	size_t flen = strlen(flag);

	if (read_attr("/proc/cmdline", buf, sizeof(buf)))
		return 0;
	for (p = buf; (p = strstr(p, flag)) != NULL; p += flen) {
		int left = (p == buf || p[-1] == ' ');
		int right = (p[flen] == 0 || p[flen] == ' ' || p[flen] == '\n');

		if (left && right)
			return 1;
	}
	return 0;
}

/*
 * Android mode (ramdisk has /init.android = the ROM's first-stage init):
 * when "k612.adb" is on the kernel cmdline, leave the UDC free for Android's
 * adbd (/config/usb_gadget/g1); otherwise keep the ACM USB shell alive in a
 * tmpfs chroot child, then unmount /sys and /proc and exec /init.android.
 */
static void android_chainload(void)
{
	char state_path[128], st[64], ready = 0;
	int pfd[2], i;
	pid_t pid;

	if (cmdline_has("k612.adb")) {
		say("<5>k612: android: %s found (k612.adb: leaving UDC free for adbd)", ANDROID_INIT);
		goto handoff;
	}

	say("<5>k612: android: %s found, chain-loading it with a USB shell kept alive", ANDROID_INIT);
	mkdir("/bin", 0755);
	if (fork() == 0) {
		execl(BUSYBOX, "busybox", "--install", "-s", "/bin", (char *)NULL);
		_exit(1);
	}
	wait(NULL);
	state_path[0] = 0;
	usb_gadget_start(state_path, sizeof(state_path));

	/* give the host a few seconds to enumerate the COM port before exec */
	for (i = 0; i < 10 && state_path[0]; i++) {
		if (!read_attr(state_path, st, sizeof(st)) && !strcmp(st, "configured"))
			break;
		sleep(1);
	}

	if (pipe(pfd)) {
		pfd[0] = pfd[1] = -1;
	}
	pid = fork();
	if (pid == 0) {
		if (pfd[0] >= 0)
			close(pfd[0]);
		/*
		 * Own mount namespace + tmpfs chroot: Android's first stage
		 * mounts /dev, /proc, /sys and runs FreeRamdisk() on rootfs.
		 */
		if (unshare(CLONE_NEWNS) == 0)
			mount(NULL, "/", NULL, MS_REC | MS_PRIVATE, NULL);
		setup_child_chroot();
		if (pfd[1] >= 0) {
			if (write(pfd[1], "1", 1) < 0) { /* best effort */ }
			close(pfd[1]);
		}

		/* helper: shell on the port once a PC opens it, plus periodic logs */
		if (fork() == 0) {
			for (;;) {
				if (state_path[0] && !read_attr(state_path, st, sizeof(st)) &&
				    !strcmp(st, "configured")) {
					pid_t sh = spawn_shell(), w;

					do {
						w = wait(NULL);
					} while (w != sh && w != -1);
				}
				sleep(2);
			}
		}
		sleep(5);
		save_log_as("android", 0);
		for (i = 0; i < 40; i++) {
			sleep(15);
			save_log_as("android", 0);
		}
		_exit(0);
	}
	if (pfd[1] >= 0)
		close(pfd[1]);
	if (pfd[0] >= 0) {
		if (read(pfd[0], &ready, 1) < 0) { /* best effort */ }
		close(pfd[0]);
	}

handoff:
	say("<5>k612: android: unmounting /sys and /proc, then exec %s", ANDROID_INIT);
	if (kmsg >= 0)
		close(kmsg);

	/*
	 * Android's FirstStageMain calls mount("sysfs", "/sys", ...) and
	 * mount("proc", "/proc", ...) and aborts with EBUSY if already mounted.
	 */
	umount2("/sys/kernel/tracing", MNT_DETACH);
	umount2("/sys/kernel/config", MNT_DETACH);
	umount2("/sys/kernel/debug", MNT_DETACH);
	umount2("/sys/fs/pstore", MNT_DETACH);
	umount2("/sys", MNT_DETACH);
	umount2("/proc", MNT_DETACH);

	execl(ANDROID_INIT, "init", (char *)NULL);
	kmsg = open("/dev/kmsg", O_WRONLY | O_CLOEXEC);
	say("<3>k612: android: exec %s failed: %s", ANDROID_INIT, strerror(errno));
}

int main(int argc, char **argv)
{
	char buf[256];
	int i;

	/* run from the shell: "/init recovery" */
	if (getpid() != 1) {
		if (argc > 1 && !strcmp(argv[1], "recovery"))
			reboot_recovery();
		fprintf(stderr, "usage: /init recovery\n");
		return 1;
	}

	mount("devtmpfs", "/dev", "devtmpfs", 0, NULL);
	mount("proc", "/proc", "proc", 0, NULL);
	mount("sysfs", "/sys", "sysfs", 0, NULL);
	mount("debugfs", "/sys/kernel/debug", "debugfs", 0, NULL);
	mkdir("/sys/fs/pstore", 0755);
	mount("pstore", "/sys/fs/pstore", "pstore", 0, NULL);

	kmsg = open("/dev/kmsg", O_WRONLY | O_CLOEXEC);
	say("<5>k612: ===== gta4lwifi 6.12 phase-1 probe init =====");

	if (!access(ANDROID_INIT, X_OK)) {
		/* Android mode: short settle, report, then hand over */
		sleep(5);
		dump_file("deferred", "/sys/kernel/debug/devices_deferred", 60);
		save_log();
		android_chainload();
		/* exec failed: fall through to the normal probe flow */
	}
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

	usb_shell_or_reboot();

	say("<5>k612: ===== report done, rebooting to recovery in %ds =====", SHOW_SECONDS);
	say("<5>k612: (photo of this screen helps; if it does not reach TWRP, hold Vol Up + Power)");
	sleep(SHOW_SECONDS);
	reboot_recovery();
	for (;;)
		pause();
	return 0;
}
