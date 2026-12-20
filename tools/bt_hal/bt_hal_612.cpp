// bt-hal-612: minimal AIDL android.hardware.bluetooth.IBluetoothHci/default
// for gta4lwifi (WCN3950 on uart3, hci_qca in kernel 6.12).
//
// The kernel driver already powers the chip and downloads qca/crbtfw21.tlv +
// crnv21.bin when hci0 is opened, so the HAL only has to:
//   1. bind hci0 as HCI_CHANNEL_USER (raw H4 packets, kernel stack out of the way);
//   2. write the real BD address from /efs/bluetooth/bt_addr with the QCA vendor
//      command 0xFC14 (the NVM file carries a placeholder address);
//   3. shuttle packets between the socket and the Android Bluetooth stack.
//
// Built with the NDK against libbinder_ndk. It lives in /data, so it runs in the
// linker "system" namespace and gets SYSTEM binder stability, which the system
// Bluetooth stack accepts. Process/service-manager entry points are not in the
// public NDK headers, so they are resolved with dlsym at runtime.
#include <aidl/android/hardware/bluetooth/BnBluetoothHci.h>
#include <aidl/android/hardware/bluetooth/IBluetoothHciCallbacks.h>
#include <aidl/android/hardware/bluetooth/Status.h>
#include <android/log.h>

#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/uio.h>
#include <unistd.h>

#include <atomic>
#include <mutex>
#include <thread>
#include <vector>

#define TAG "bt-hal-612"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, TAG, __VA_ARGS__)

using aidl::android::hardware::bluetooth::BnBluetoothHci;
using aidl::android::hardware::bluetooth::IBluetoothHciCallbacks;
using aidl::android::hardware::bluetooth::Status;
using ndk::ScopedAStatus;

namespace {

constexpr int kAfBluetooth = 31;
constexpr int kBtProtoHci = 1;
constexpr unsigned short kHciChannelUser = 1;
constexpr unsigned long kHciDevDown = _IOW('H', 202, int);
constexpr int kHciDev = 0;
constexpr const char* kBdAddrPath = "/efs/bluetooth/bt_addr";

enum : uint8_t { H4_CMD = 1, H4_ACL = 2, H4_SCO = 3, H4_EVT = 4, H4_ISO = 5 };

struct sockaddr_hci {
    sa_family_t hci_family;
    unsigned short hci_dev;
    unsigned short hci_channel;
};

int openUserChannel() {
    int fd = socket(kAfBluetooth, SOCK_RAW | SOCK_CLOEXEC, kBtProtoHci);
    if (fd < 0) {
        LOGE("socket: %s", strerror(errno));
        return -1;
    }
    ioctl(fd, kHciDevDown, kHciDev);  // user channel needs hci0 down
    sockaddr_hci sa = {kAfBluetooth, kHciDev, kHciChannelUser};
    for (int i = 0; i < 10; i++) {  // EBUSY right after a previous close
        if (bind(fd, reinterpret_cast<sockaddr*>(&sa), sizeof(sa)) == 0) return fd;
        LOGE("bind HCI_CHANNEL_USER: %s", strerror(errno));
        usleep(200 * 1000);
    }
    close(fd);
    return -1;
}

bool readEfsBdAddr(uint8_t out[6]) {
    char buf[64] = {};
    int fd = open(kBdAddrPath, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    int n = read(fd, buf, sizeof(buf) - 1);
    close(fd);
    unsigned v[6];
    if (n <= 0 || sscanf(buf, "%x:%x:%x:%x:%x:%x", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5]) != 6)
        return false;
    for (int i = 0; i < 6; i++) out[i] = v[i];  // MSB first, as btqca.c sends it
    return !(v[0] == 0 && v[1] == 0 && v[2] == 0 && v[3] == 0 && v[4] == 0 && v[5] == 0);
}

// Synchronous QCA vendor command 0xFC14 before the stack takes over.
void writeBdAddr(int fd) {
    uint8_t a[6];
    if (!readEfsBdAddr(a)) {
        LOGE("no valid address in %s, keeping controller default", kBdAddrPath);
        return;
    }
    uint8_t pkt[4 + 6] = {H4_CMD, 0x14, 0xfc, 6};
    memcpy(pkt + 4, a, 6);
    if (write(fd, pkt, sizeof(pkt)) != (ssize_t)sizeof(pkt)) {
        LOGE("write 0xFC14: %s", strerror(errno));
        return;
    }
    for (int i = 0; i < 10; i++) {
        pollfd p = {fd, POLLIN, 0};
        if (poll(&p, 1, 1000) <= 0) break;
        uint8_t ev[260];
        int n = read(fd, ev, sizeof(ev));
        if (n < 3 || ev[0] != H4_EVT) continue;
        if (ev[1] == 0xff || (ev[1] == 0x0e && n >= 6 && ev[4] == 0x14 && ev[5] == 0xfc) ||
            (ev[1] == 0x0f && n >= 7 && ev[5] == 0x14 && ev[6] == 0xfc)) {
            LOGI("BD address set to %02X:%02X:%02X:%02X:%02X:%02X", a[0], a[1], a[2], a[3], a[4],
                 a[5]);
            return;
        }
    }
    LOGE("no reply to 0xFC14");
}

class BluetoothHci : public BnBluetoothHci {
  public:
    ScopedAStatus initialize(const std::shared_ptr<IBluetoothHciCallbacks>& cb) override {
        LOGI("initialize");
        if (!cb) return ScopedAStatus::fromExceptionCode(EX_NULL_POINTER);
        bool stale;
        {
            std::lock_guard<std::mutex> lk(mLock);
            stale = mFd >= 0;
        }
        // A client that died (e.g. the Bluetooth app restarted along with
        // system_server) never calls close(). Drop its session instead of
        // answering ALREADY_INITIALIZED forever, which crash-loops the stack.
        if (stale) {
            LOGI("previous session still open, closing it");
            close();
        }
        std::lock_guard<std::mutex> lk(mLock);
        mCb = cb;
        // Opening hci0 makes hci_qca download the firmware (~1.5 s), do it off-binder.
        std::thread([this, cb] {
            int fd = openUserChannel();
            if (fd < 0) {
                cb->initializationComplete(Status::UNABLE_TO_OPEN_INTERFACE);
                return;
            }
            writeBdAddr(fd);
            {
                std::lock_guard<std::mutex> lk(mLock);
                if (pipe2(mStop, O_CLOEXEC) != 0) {
                    ::close(fd);
                    cb->initializationComplete(Status::HARDWARE_INITIALIZATION_ERROR);
                    return;
                }
                mFd = fd;
                mReader = std::thread(&BluetoothHci::readLoop, this, fd, mStop[0], cb);
            }
            LOGI("hci0 ready");
            cb->initializationComplete(Status::SUCCESS);
        }).detach();
        return ScopedAStatus::ok();
    }

    ScopedAStatus close() override {
        LOGI("close");
        std::thread reader;
        {
            std::lock_guard<std::mutex> lk(mLock);
            if (mFd < 0) return ScopedAStatus::ok();
            uint8_t b = 1;
            (void)!write(mStop[1], &b, 1);
            reader = std::move(mReader);
        }
        if (reader.joinable()) reader.join();
        std::lock_guard<std::mutex> lk(mLock);
        ::close(mFd);  // kernel powers the chip down
        ::close(mStop[0]);
        ::close(mStop[1]);
        mFd = -1;
        mCb.reset();
        return ScopedAStatus::ok();
    }

    ScopedAStatus sendHciCommand(const std::vector<uint8_t>& p) override { return send(H4_CMD, p); }
    ScopedAStatus sendAclData(const std::vector<uint8_t>& p) override { return send(H4_ACL, p); }
    ScopedAStatus sendScoData(const std::vector<uint8_t>& p) override { return send(H4_SCO, p); }
    ScopedAStatus sendIsoData(const std::vector<uint8_t>& p) override { return send(H4_ISO, p); }

  private:
    ScopedAStatus send(uint8_t type, const std::vector<uint8_t>& p) {
        int fd;
        {
            std::lock_guard<std::mutex> lk(mLock);
            fd = mFd;
        }
        if (fd < 0) return ScopedAStatus::fromServiceSpecificError(1);
        std::lock_guard<std::mutex> wl(mWriteLock);
        iovec iov[2] = {{&type, 1}, {const_cast<uint8_t*>(p.data()), p.size()}};
        ssize_t n = writev(fd, iov, 2);
        if (n != (ssize_t)(1 + p.size())) LOGE("writev type %u: %s", type, strerror(errno));
        return ScopedAStatus::ok();
    }

    void readLoop(int fd, int stopFd, std::shared_ptr<IBluetoothHciCallbacks> cb) {
        std::vector<uint8_t> buf(4096);
        for (;;) {
            pollfd p[2] = {{fd, POLLIN, 0}, {stopFd, POLLIN, 0}};
            if (poll(p, 2, -1) < 0) {
                if (errno == EINTR) continue;
                break;
            }
            if (p[1].revents) break;
            if (p[0].revents & (POLLERR | POLLHUP)) {
                LOGE("hci0 socket error/hangup");
                break;
            }
            if (!(p[0].revents & POLLIN)) continue;
            ssize_t n = read(fd, buf.data(), buf.size());
            if (n <= 1) continue;
            std::vector<uint8_t> pkt(buf.begin() + 1, buf.begin() + n);
            switch (buf[0]) {
                case H4_EVT: cb->hciEventReceived(pkt); break;
                case H4_ACL: cb->aclDataReceived(pkt); break;
                case H4_SCO: cb->scoDataReceived(pkt); break;
                case H4_ISO: cb->isoDataReceived(pkt); break;
                default: LOGE("unknown packet type %u", buf[0]);
            }
        }
    }

    std::mutex mLock, mWriteLock;
    int mFd = -1;
    int mStop[2] = {-1, -1};
    std::thread mReader;
    std::shared_ptr<IBluetoothHciCallbacks> mCb;
};

template <typename T>
T sym(void* h, const char* name) {
    void* p = dlsym(h, name);
    if (!p) LOGE("missing %s", name);
    return reinterpret_cast<T>(p);
}

}  // namespace

#ifdef NEED_VINTF_SHIM
// The NDK libbinder_ndk stub does not export AIBinder_markVintfStability (used by
// the @VintfStability stubs): forward to the device's real libbinder_ndk.so.
extern "C" void AIBinder_markVintfStability(AIBinder* binder) {
    static auto real = reinterpret_cast<void (*)(AIBinder*)>(
        dlsym(dlopen("libbinder_ndk.so", RTLD_NOW), "AIBinder_markVintfStability"));
    if (real && real != &AIBinder_markVintfStability)
        real(binder);
    else
        LOGE("AIBinder_markVintfStability not found");
}
#endif

int main() {
    void* h = dlopen("libbinder_ndk.so", RTLD_NOW);
    if (!h) {
        LOGE("dlopen libbinder_ndk: %s", dlerror());
        return 1;
    }
    auto setMax = sym<bool (*)(uint32_t)>(h, "ABinderProcess_setThreadPoolMaxThreadCount");
    auto startPool = sym<void (*)()>(h, "ABinderProcess_startThreadPool");
    auto joinPool = sym<void (*)()>(h, "ABinderProcess_joinThreadPool");
    auto addService = sym<binder_exception_t (*)(AIBinder*, const char*)>(h, "AServiceManager_addService");
    if (!setMax || !startPool || !joinPool || !addService) return 1;

    setMax(2);
    startPool();
    auto hci = ndk::SharedRefBase::make<BluetoothHci>();
    const char* name = "android.hardware.bluetooth.IBluetoothHci/default";
    binder_exception_t ex = addService(hci->asBinder().get(), name);
    if (ex != EX_NONE) {
        LOGE("addService %s failed: %d", name, ex);
        return 1;
    }
    LOGI("registered %s", name);
    joinPool();
    return 0;
}
