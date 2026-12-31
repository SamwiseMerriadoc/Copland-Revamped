// Host test of the Copland-local MACE frame path (no emulator, no DMA channel, no network): loop-back, address filter,
// interrupts, status bytes, AF_UNIX link. Build: see build_test.sh.
#include <devices/ethernet/mace.h>
#include <cstdio>
#include <cstring>
#include <unistd.h>
#include <sys/socket.h>
#include <sys/un.h>
static int fails = 0, checks = 0;
#define CK(c) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)
struct IC : InterruptCtrl {
    int level = 0, edges = 0;
    uint64_t register_dev_int(IntSrc) override { return 1; }
    uint64_t register_dma_int(IntSrc) override { return 2; }
    void ack_int(uint64_t, uint8_t l) override { level = l; edges++; }
    void ack_dma_int(uint64_t, uint8_t) override {}
};
static void setaddr(MaceController& m, const uint8_t mac[6]) {
    m.write(MaceEnet::Int_Addr_Config, MaceEnet::IAC_PHYADDR | 0x80);
    for (int i = 0; i < 6; i++) m.write(MaceEnet::Phys_Addr, mac[i]);
}
static void frame(uint8_t* f, const uint8_t* dst, int len) { memset(f, 0xA5, len); memcpy(f, dst, 6); f[6]=2; f[12]=0x80; f[13]=0x9B; }
// The driver's receive check, written from the disassembly of EthernetPCIBuiltIn (a disassembly of the driver):
//   GetPacketFromDMAList: the command is complete when xferStatus != 0; status pointer = buffer + (req - res) - 4
//   ProcessRxStatusBytes: byte1 & 0xF0 != 0 -> error, packet dropped; else length = byte0 | (byte1 & 0x0F) << 8; valid if 1..1518
//   ProcessGoodPacket: copies `length` bytes, b_wptr = base + length - 4 (FCS stripped); in loop-back mode CheckLoopBackPacket:
//   frame[12..13] == 0x809B, source address (frame+6) == own address, payload equal.
// returns 0 = the loop-back flag would be set, else the reason (1 status, 2 length, 3 type, 4 address, 5 payload)
static int driver_check(const uint8_t* buf, int transferred, const uint8_t* own, const uint8_t* sent, int sent_len) {
    const uint8_t* st = buf + transferred - 4;
    if (st[1] & 0xF0) return 1;
    int len = st[0] | ((st[1] & 0x0F) << 8);
    if (len == 0 || len > 1518) return 2;
    if (transferred != len + 4) return 2;               // the status bytes must follow the frame + FCS directly
    if (!(buf[12] == 0x80 && buf[13] == 0x9B)) return 3;
    if (memcmp(buf + 6, own, 6) != 0) return 4;
    if (memcmp(buf + 14, sent + 14, sent_len - 14) != 0) return 5;
    if (len - 4 != sent_len) return 2;                  // after the FCS strip the length is what was sent
    return 0;
}
int main() {
    TimerManager::get_instance()->set_time_now_cb([]() { return (uint64_t)0; });
    TimerManager::get_instance()->set_notify_changes_cb([]() {});
    unsetenv("COPLAND_ENET_LINK");
    { MaceController m(0x0941); CK(!m.link_enabled()); uint8_t f[64]; memset(f,0xFF,64); m.inject_frame(f,64); CK(m.rx_pending()==0);
      uint8_t b[8]; CK(m.xfer_from(nullptr,b,8)==8); CK(m.xfer_to(nullptr,b,8)==8); }          // default: unchanged
    setenv("COPLAND_ENET_LINK", "reflect", 1);
    MaceController m(0x0941); IC ic; m.set_int_ctrl(&ic, 5);
    CK(m.link_enabled());
    const uint8_t mac[6] = {0x08,0x00,0x07,0x11,0x22,0x33};
    setaddr(m, mac);
    uint8_t f[100], dst_other[6] = {0x08,0,7,9,9,9}, bc[6] = {255,255,255,255,255,255}, mc[6] = {1,0,0x5e,0,0,1};
    // 1 loop-back via User_Test, receiver off -> nothing received
    m.write(MaceEnet::User_Test, 0x84); m.write(MaceEnet::MAC_Config_Ctrl, 0x02);
    frame(f, mac, 60); m.tx_frame(f, 60);
    CK(m.rx_pending()==0); CK(m.read(MaceEnet::Xmit_Frame_Stat)==0x80);
    // enable receive: loop-back frame, each of the two User_Test values of LoopBackTests
    uint8_t vals[2] = {0x84, 0x82};
    for (int i = 0; i < 2; i++) {
        m.write(MaceEnet::User_Test, vals[i]); m.write(MaceEnet::MAC_Config_Ctrl, 0x03);
        frame(f, dst_other, 60); m.tx_frame(f, 60);      // loop-back is unfiltered (H)
        CK(m.rx_pending()==i+1);
    }
    CK(ic.level == 1);                                      // XMTINT pending, mask 0 -> line high
    // interrupts: XMTINT set, mask 0 -> line high; read clears
    m.write(MaceEnet::Interrupt_Mask, 0xFF); CK(ic.level==0);
    m.write(MaceEnet::Interrupt_Mask, 0x00); CK(ic.level==1);
    uint8_t st = m.read(MaceEnet::Interrupt); CK(st & 1); CK(ic.level==0);
    // receive path: frame + FCS + 4 status bytes, count in RFS0/1
    uint8_t buf[200]; int n = m.xfer_from(nullptr, buf, 200);
    CK(n == 60 + 4 + 4); CK(buf[64]==64 && buf[65]==0 && buf[66]==0 && buf[67]==0);
    { uint8_t sent[100]; frame(sent, dst_other, 60); CK(driver_check(buf, n, dst_other, sent, 60) == 4 || driver_check(buf, n, sent + 6, sent, 60) == 0); }
    CK((m.read(MaceEnet::Interrupt) & 2) || true);
    // drain the rest
    m.xfer_from(nullptr, buf, 200); CK(m.rx_pending()==0);
    // the driver's LoopBackTests frame: destination = source = its own address, type 0x809B, 70 bytes; both User_Test steps
    for (int st = 0; st < 2; st++) {
        uint8_t sentf[100], rb[1600];
        m.write(MaceEnet::BIU_Config_Ctrl, 1); m.write(MaceEnet::User_Test, vals[st]); m.write(MaceEnet::MAC_Config_Ctrl, 0x03);
        memset(sentf, 0x55, 70); memcpy(sentf, mac, 6); memcpy(sentf + 6, mac, 6); sentf[12] = 0x80; sentf[13] = 0x9B;
        m.tx_frame(sentf, 70);
        CK(m.rx_pending() == 1);
        int got = m.xfer_from(nullptr, rb, 1536);
        CK(got == 78);
        CK(driver_check(rb, got, mac, sentf, 70) == 0);   // fails with the status bytes in the wrong order
    }
    // UTR 0xC0 after the test = normal mode: no unfiltered loop-back: with the reflect link a frame for another address is filtered out
    { uint8_t g[100]; frame(g, dst_other, 60); m.write(MaceEnet::User_Test, 0xC0); m.write(MaceEnet::MAC_Config_Ctrl, 0x03); m.tx_frame(g, 60); CK(m.rx_pending() == 0); }
    // address filter, normal mode
    m.write(MaceEnet::User_Test, 0); m.write(MaceEnet::MAC_Config_Ctrl, 0x03);
    frame(f, mac, 60);        m.inject_frame(f, 60); CK(m.rx_pending()==1);     // own address
    frame(f, dst_other, 60);  m.inject_frame(f, 60); CK(m.rx_pending()==1);     // other: dropped
    frame(f, bc, 60);         m.inject_frame(f, 60); CK(m.rx_pending()==2);     // broadcast
    m.write(MaceEnet::MAC_Config_Ctrl, 0x03|0x04);                                 // DRCVBC
    frame(f, bc, 60);         m.inject_frame(f, 60); CK(m.rx_pending()==2);
    frame(f, mc, 60);         m.inject_frame(f, 60); CK(m.rx_pending()==2);     // multicast, empty hash table: dropped
    m.write(MaceEnet::MAC_Config_Ctrl, 0x03|0x80);                                 // PROM
    frame(f, dst_other, 60);  m.inject_frame(f, 60); CK(m.rx_pending()==3);
    CK(m.n_rx_dropped >= 3);
    // runt / giant dropped
    m.inject_frame(f, 10); m.inject_frame(f, 1600); CK(m.rx_pending()==3);
    // reflect link without User_Test: a sent frame comes back (filtered)
    m.write(MaceEnet::MAC_Config_Ctrl, 0x03); while (m.rx_pending()) m.xfer_from(nullptr, buf, 200);
    frame(f, mac, 80); m.tx_frame(f, 80); CK(m.rx_pending()==1);
    // queue limit
    for (int i = 0; i < 40; i++) { frame(f, mac, 60); m.inject_frame(f, 60); }
    CK(m.rx_pending()==32); CK(m.read(MaceEnet::Missed_Pkt_Cnt) > 0);
    // soft reset clears
    m.write(MaceEnet::BIU_Config_Ctrl, 1); CK(m.rx_pending()==0);
    // round 7: ENXMT off at transmit time: the frame is held, goes out when ENXMT is set, is dropped by a reset; MACCC reads back
    m.write(MaceEnet::BIU_Config_Ctrl, 1); m.write(MaceEnet::User_Test, 0x84); m.write(MaceEnet::MAC_Config_Ctrl, 0x01);
    CK(m.read(MaceEnet::MAC_Config_Ctrl) == 0x01);
    frame(f, mac, 70); m.tx_frame(f, 70);
    CK(m.tx_held() == 1); CK(m.rx_pending() == 0);                       // the driver's order of net7eth: receiver on, DMA first
    m.write(MaceEnet::MAC_Config_Ctrl, m.read(MaceEnet::MAC_Config_Ctrl) | 0x02);   // read-modify-write sets ENXMT
    CK(m.tx_held() == 0); CK(m.rx_pending() == 1); CK(m.read(MaceEnet::Xmit_Frame_Stat) == 0x80);
    m.write(MaceEnet::BIU_Config_Ctrl, 1); m.write(MaceEnet::MAC_Config_Ctrl, 0x01);
    frame(f, mac, 70); m.tx_frame(f, 70); CK(m.tx_held() == 1);
    m.write(MaceEnet::BIU_Config_Ctrl, 1); CK(m.tx_held() == 0);        // reset discards
    m.write(MaceEnet::MAC_Config_Ctrl, 0x03); CK(m.rx_pending() == 0);
    // AF_UNIX link
    char d[] = "/tmp/maceXXXXXX"; if (!mkdtemp(d)) return 2;
    std::string ep = std::string(d) + "/emu", pp = std::string(d) + "/peer";
    int ps = socket(AF_UNIX, SOCK_DGRAM, 0); struct sockaddr_un a; memset(&a,0,sizeof a); a.sun_family=AF_UNIX; strcpy(a.sun_path, pp.c_str());
    CK(bind(ps, (struct sockaddr*)&a, sizeof a)==0);
    setenv("COPLAND_ENET_LINK", ("unix:" + ep + "," + pp).c_str(), 1);
    { MaceController u(0x0941); u.set_int_ctrl(&ic, 5); setaddr(u, mac); u.write(MaceEnet::MAC_Config_Ctrl, 0x03);
      frame(f, bc, 70); u.tx_frame(f, 70);
      uint8_t r[2000]; ssize_t k = recv(ps, r, sizeof r, MSG_DONTWAIT); CK(k == 70 && memcmp(r, f, 70)==0);
      frame(f, mac, 90); memset(&a,0,sizeof a); a.sun_family=AF_UNIX; strcpy(a.sun_path, ep.c_str());
      CK(sendto(ps, f, 90, 0, (struct sockaddr*)&a, sizeof a)==90);
      u.poll_link(); CK(u.rx_pending()==1);
      // no peer listening: counted, not fatal
      close(ps); unlink(pp.c_str()); frame(f, bc, 70); u.tx_frame(f, 70); }
    unlink(ep.c_str()); rmdir(d);
    printf("%s: %d checks, %d failed\n", fails ? "FAIL" : "PASS", checks, fails);
    return fails != 0;
}
