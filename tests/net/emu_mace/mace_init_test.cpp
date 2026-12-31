// Host test: the MACE device must be constructible while TimerManager has NO time callback yet (as in the emulator, where the
// device is created before ppcexec sets the callback), and the unix-link poll timer must start later, once, and survive chip
// reset, destruction and a second start. Build: see build_test.sh.
#include <devices/ethernet/mace.h>
#include <cstdio>
#include <cstring>
#include <unistd.h>
#include <sys/socket.h>
#include <sys/un.h>
static int fails = 0, checks = 0;
#define CK(c) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)
static uint64_t now_ns = 0;
static void send_to(int s, const char* path, int len) {
    uint8_t f[100]; memset(f, 0xA5, sizeof f);
    for (int i = 0; i < 6; i++) f[i] = 0xFF; f[6] = 2; f[12] = 0x80; f[13] = 0x9B;
    struct sockaddr_un a; memset(&a, 0, sizeof a); a.sun_family = AF_UNIX; strcpy(a.sun_path, path);
    sendto(s, f, len, 0, (struct sockaddr*)&a, sizeof a);
}
int main() {
    char d[] = "/tmp/maceiXXXXXX"; if (!mkdtemp(d)) return 2;
    std::string ep = std::string(d) + "/emu", pp = std::string(d) + "/peer";
    int ps = socket(AF_UNIX, SOCK_DGRAM, 0); struct sockaddr_un a; memset(&a, 0, sizeof a); a.sun_family = AF_UNIX; strcpy(a.sun_path, pp.c_str());
    CK(bind(ps, (struct sockaddr*)&a, sizeof a) == 0);
    setenv("COPLAND_ENET_LINK", ("unix:" + ep + "," + pp).c_str(), 1);
    // 1: NO time callback set. Construction must not touch the timers.
    bool threw = false;
    MaceController* m = nullptr;
    try { m = new MaceController(0x0941); } catch (...) { threw = true; }
    CK(!threw); CK(m != nullptr && m->link_enabled());
    // register access before the callback exists must not create the timer either (the chip is not reset yet)
    TimerManager::get_instance()->set_time_now_cb([]() { return now_ns; });
    TimerManager::get_instance()->set_notify_changes_cb([]() {});
    // 2: first reset + receiver on; two more resets: still ONE poll timer (one delivered frame per datagram)
    m->write(MaceEnet::BIU_Config_Ctrl, 1);
    m->write(MaceEnet::MAC_Config_Ctrl, 0x03);
    m->write(MaceEnet::BIU_Config_Ctrl, 1); m->write(MaceEnet::MAC_Config_Ctrl, 0x03);
    m->write(MaceEnet::BIU_Config_Ctrl, 1); m->write(MaceEnet::MAC_Config_Ctrl, 0x03);
    send_to(ps, ep.c_str(), 90);
    now_ns += 2000000ULL; TimerManager::get_instance()->process_timers();
    CK(m->rx_pending() == 1);
    // 3: a reset throws the queue away, the timer keeps polling
    m->write(MaceEnet::BIU_Config_Ctrl, 1); CK(m->rx_pending() == 0); m->write(MaceEnet::MAC_Config_Ctrl, 0x03);
    send_to(ps, ep.c_str(), 80);
    now_ns += 2000000ULL; TimerManager::get_instance()->process_timers();
    CK(m->rx_pending() == 1);
    // 4: destroy (machine restart): the timer must be gone, processing timers must not call a dangling device
    delete m;
    now_ns += 5000000ULL; TimerManager::get_instance()->process_timers();
    // 5: second start in the same process
    MaceController* m2 = new MaceController(0x0941);
    m2->write(MaceEnet::BIU_Config_Ctrl, 1); m2->write(MaceEnet::MAC_Config_Ctrl, 0x03);
    send_to(ps, ep.c_str(), 70);
    now_ns += 2000000ULL; TimerManager::get_instance()->process_timers();
    CK(m2->rx_pending() == 1);
    delete m2;
    close(ps); unlink(pp.c_str()); unlink(ep.c_str()); rmdir(d);
    printf("%s: %d checks, %d failed\n", fails ? "FAIL" : "PASS", checks, fails);
    return fails != 0;
}
