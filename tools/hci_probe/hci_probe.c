// hci_probe: minimal HCI_CHANNEL_USER test for the WCN3950 on gta4lwifi (6.12).
// Binds hci0 as user channel (this makes hci_qca run its setup: power on,
// load qca/*.tlv + *.bin), then sends HCI_Reset, Read_Local_Version and
// Read_BD_ADDR. With -a XX:XX:XX:XX:XX:XX or -e (reads /efs/bluetooth/bt_addr)
// it also writes the BD address with the QCA vendor command 0xFC14
// (same as btqca.c qca_set_bdaddr) and reads it back.
// No BlueZ headers needed. Build: aarch64-linux-gnu-gcc -O2 -static -o hci_probe hci_probe.c
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <unistd.h>

#define AF_BT 31
#define BTPROTO_HCI 1
#define HCI_CHANNEL_USER 1
#define HCIDEVDOWN _IOW('H', 202, int)

struct sockaddr_hci {
	sa_family_t hci_family;
	unsigned short hci_dev;
	unsigned short hci_channel;
};

static int fd = -1;

static void dump(const char *tag, const uint8_t *b, int n)
{
	printf("%s (%d):", tag, n);
	for (int i = 0; i < n; i++)
		printf(" %02x", b[i]);
	printf("\n");
}

// Send a command and wait for Command Complete / Status / Vendor event.
// Returns length of the event parameters copied to out (or -1).
static int cmd(uint16_t opcode, const uint8_t *p, uint8_t plen, uint8_t *out, int outsz)
{
	uint8_t pkt[260] = { 0x01, opcode & 0xff, opcode >> 8, plen };
	memcpy(pkt + 4, p, plen);
	if (write(fd, pkt, 4 + plen) != 4 + plen) {
		perror("write");
		return -1;
	}
	for (int tries = 0; tries < 20; tries++) {
		struct pollfd pfd = { .fd = fd, .events = POLLIN };
		if (poll(&pfd, 1, 2000) <= 0) {
			fprintf(stderr, "timeout waiting for 0x%04x\n", opcode);
			return -1;
		}
		uint8_t ev[260];
		int n = read(fd, ev, sizeof(ev));
		if (n < 3 || ev[0] != 0x04)
			continue;
		uint8_t code = ev[1], len = ev[2];
		if (code == 0x0e && len >= 3 && (ev[4] | ev[5] << 8) == opcode) {
			int l = len - 3 < outsz ? len - 3 : outsz;
			memcpy(out, ev + 6, l);
			return l;
		}
		if (code == 0x0f && len >= 4 && (ev[5] | ev[6] << 8) == opcode) {
			printf("cmd 0x%04x status 0x%02x\n", opcode, ev[3]);
			if (ev[3])
				return -1;
			continue;
		}
		if (code == 0xff) {
			dump("vendor event", ev + 3, len);
			if (opcode >> 10 == 0x3f) {
				int l = len < outsz ? len : outsz;
				memcpy(out, ev + 3, l);
				return l;
			}
			continue;
		}
		dump("other event", ev + 1, n - 1);
	}
	return -1;
}

static int parse_bdaddr(const char *s, uint8_t a[6])
{
	unsigned v[6];
	if (sscanf(s, "%x:%x:%x:%x:%x:%x", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5]) != 6)
		return -1;
	for (int i = 0; i < 6; i++)
		a[i] = v[i]; // string order (MSB first)
	return 0;
}

static void read_bdaddr(void)
{
	uint8_t r[16];
	int n = cmd(0x1009, NULL, 0, r, sizeof(r));
	if (n >= 7 && r[0] == 0)
		printf("BD_ADDR: %02X:%02X:%02X:%02X:%02X:%02X\n", r[6], r[5], r[4], r[3], r[2], r[1]);
	else
		printf("Read_BD_ADDR failed\n");
}

int main(int argc, char **argv)
{
	int dev = 0, want_set = 0;
	uint8_t addr[6];

	for (int i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "-a") && i + 1 < argc) {
			if (parse_bdaddr(argv[++i], addr)) {
				fprintf(stderr, "bad address\n");
				return 2;
			}
			want_set = 1;
		} else if (!strcmp(argv[i], "-e")) {
			char buf[64] = { 0 };
			int e = open("/efs/bluetooth/bt_addr", O_RDONLY);
			if (e < 0 || read(e, buf, sizeof(buf) - 1) <= 0 || parse_bdaddr(buf, addr)) {
				fprintf(stderr, "cannot read /efs/bluetooth/bt_addr\n");
				return 2;
			}
			close(e);
			want_set = 1;
		} else if (!strcmp(argv[i], "-d") && i + 1 < argc) {
			dev = atoi(argv[++i]);
		} else {
			fprintf(stderr, "usage: %s [-d dev] [-a XX:XX:XX:XX:XX:XX | -e]\n", argv[0]);
			return 2;
		}
	}

	fd = socket(AF_BT, SOCK_RAW | SOCK_CLOEXEC, BTPROTO_HCI);
	if (fd < 0) {
		perror("socket");
		return 1;
	}
	ioctl(fd, HCIDEVDOWN, dev); // user channel needs the device down
	struct sockaddr_hci sa = { .hci_family = AF_BT, .hci_dev = dev, .hci_channel = HCI_CHANNEL_USER };
	if (bind(fd, (struct sockaddr *)&sa, sizeof(sa)) < 0) {
		perror("bind HCI_CHANNEL_USER");
		return 1;
	}
	printf("bound hci%d user channel (hci_qca setup done)\n", dev);

	uint8_t r[64];
	if (cmd(0x0c03, NULL, 0, r, sizeof(r)) < 1 || r[0]) {
		printf("HCI_Reset failed\n");
		return 1;
	}
	printf("HCI_Reset ok\n");

	int n = cmd(0x1001, NULL, 0, r, sizeof(r));
	if (n >= 9 && r[0] == 0)
		printf("HCI ver %u rev 0x%04x LMP ver %u manuf %u subver 0x%04x\n",
		       r[1], r[2] | r[3] << 8, r[4], r[5] | r[6] << 8, r[7] | r[8] << 8);
	read_bdaddr();

	if (want_set) {
		printf("writing BD_ADDR %02X:%02X:%02X:%02X:%02X:%02X via 0xFC14\n",
		       addr[0], addr[1], addr[2], addr[3], addr[4], addr[5]);
		cmd(0xfc14, addr, 6, r, sizeof(r));
		read_bdaddr();
	}
	close(fd); // releases user channel, kernel powers the chip down
	return 0;
}
