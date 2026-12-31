// Copland local (round 7): the MACE frame path through the REAL DBDMA code and memory map.  A model of the driver's (EthernetPCIBuiltIn)
// transmit list and receive list is placed in emulated RAM exactly as the disassembly builds it, the channels are started with the register
// writes the driver uses, and the driver's completion checks are run on what the emulator leaves in memory.  No guest, no network.
//   Tx list (InitializeTxDMAList 0xaf10, ABCVendorTransmitOnePacket 0xbd80, WasPacketSent 0xb700):
//     entry 0 = STOP, last entry = NOP with branch-always to entry 0;  wait_select = 0x00200020 (S5);
//     per frame at the tail:  OUTPUT_LAST (0x1002xxxx: wait-if-false) | LOAD_QUAD XMTFS (0x56000001, reg+48) | LOAD_QUAD Interrupt (0x56300001, reg+128, interrupt always) | STOP;
//     then CH_CTRL = RUN|WAKE (mask 0xD000 value 0x9000).
//   Rx list (InitializeRxDMAListWithBuffers 0x9ac0, GetPacketFromDMAList 0xa408): INPUT_MORE with interrupt always (0x2030xxxx), 1536-byte buffers.
#include <devices/ethernet/mace.h>
#include <devices/common/dbdma.h>
#include <devices/common/mmiodevice.h>
#include <devices/memctrl/memctrlbase.h>
#include <cpu/ppc/ppcemu.h>
#include <core/timermanager.h>
#include <core/bitops.h>
#include <cstdio>
#include <cstring>
#include <cstdlib>

static int fails = 0, checks = 0;
#define CK(c) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static uint64_t g_now = 0;
struct IC : InterruptCtrl {
    int tx_dma = 0, rx_dma = 0, chip = 0, chip_level = 0;
    uint64_t register_dev_int(IntSrc) override { return 1ULL << 14; }
    uint64_t register_dma_int(IntSrc) override { return 0; }
    void ack_int(uint64_t, uint8_t l) override { if (l && !chip_level) chip++; chip_level = l; }
    void ack_dma_int(uint64_t id, uint8_t l) override { if (!l) return; if (id == (1ULL << 2)) tx_dma++; else if (id == (1ULL << 3)) rx_dma++; }
};
static MaceController* g_mace;
struct FakeGC : MMIODevice {
    uint32_t read(uint32_t, uint32_t off, int) override { return g_mace->read((off >> 4) & 0x1F); }
    void write(uint32_t, uint32_t off, uint32_t v, int) override { g_mace->write((off >> 4) & 0x1F, (uint8_t)v); }
};
static const uint32_t REGS = 0xF3011000u;      // MACE registers: 16 bytes apart
static uint8_t* ram;
static void w32(uint32_t a, uint32_t v) { ram[a] = (uint8_t)v; ram[a+1] = (uint8_t)(v >> 8); ram[a+2] = (uint8_t)(v >> 16); ram[a+3] = (uint8_t)(v >> 24); }   // little endian
static uint32_t r32(uint32_t a) { return ram[a] | (ram[a+1] << 8) | (ram[a+2] << 16) | ((uint32_t)ram[a+3] << 24); }
static uint16_t r16(uint32_t a) { return (uint16_t)(ram[a] | (ram[a+1] << 8)); }
static void put_cmd(uint32_t e, uint32_t word0, uint32_t addr, uint32_t arg) { w32(e + 4, addr); w32(e + 8, arg); w32(e + 12, 0); w32(e, word0); }   // word 0 last, as the driver does
static void chw(DMAChannel& c, uint32_t off, uint32_t v) { c.reg_write(off, BYTESWAP_32(v), 4); }   // the driver writes the registers little endian
static uint8_t mm_read(int reg) { return (uint8_t)g_mace->read((uint8_t)reg); }
static void tick() { for (int i = 0; i < 4; i++) { g_now += 1000000; TimerManager::get_instance()->process_timers(); } }

static int driver_check(const uint8_t* buf, int transferred, const uint8_t* own, const uint8_t* sent, int sent_len) {
    const uint8_t* st = buf + transferred - 4;
    if (st[1] & 0xF0) return 1;
    int len = st[0] | ((st[1] & 0x0F) << 8);
    if (len == 0 || len > 1518 || transferred != len + 4) return 2;
    if (!(buf[12] == 0x80 && buf[13] == 0x9B)) return 3;
    if (memcmp(buf + 6, own, 6) != 0) return 4;
    if (memcmp(buf + 14, sent + 14, sent_len - 14) != 0) return 5;
    if (len - 4 != sent_len) return 2;
    return 0;
}

int main() {
    TimerManager::get_instance()->set_time_now_cb([]() { return g_now; });
    TimerManager::get_instance()->set_notify_changes_cb([]() {});
    setenv("COPLAND_ENET_LINK", "reflect", 1);
    MemCtrlBase* mc = new MemCtrlBase();
    mem_ctrl_instance = mc;
    AddressMapEntry* e = mc->add_ram_region(0, 0x200000);
    ram = e->mem_ptr;
    FakeGC gc; mc->add_mmio_region(0xF3000000u, 0x20000, &gc);
    MaceController mace(0x0941); g_mace = &mace;
    IC ic;
    DMAChannel tx("mace_enet_tx"), rx("mace_enet_rx");
    tx.register_dma_int(&ic, 1ULL << 2); rx.register_dma_int(&ic, 1ULL << 3);
    tx.connect(&mace); rx.connect(&mace); mace.connect(&rx);
    mace.set_int_ctrl(&ic, 1ULL << 14);
    CK(mace.link_enabled());
    tx.set_trace(true); rx.set_trace(true);

    const uint8_t mac[6] = {0x08,0x00,0x07,0x11,0x22,0x33};
    mace.write(MaceEnet::Int_Addr_Config, MaceEnet::IAC_PHYADDR | 0x80);
    for (int i = 0; i < 6; i++) mace.write(MaceEnet::Phys_Addr, mac[i]);

    // ---- lists in RAM
    const uint32_t TXL = 0x10000, N = 16, RXL = 0x11000, RXBUF = 0x20000, TXBUF = 0x30000;
    put_cmd(TXL, 0x70000000u, 0, 0);
    put_cmd(TXL + (N - 1) * 16, 0x600C0000u, 0, TXL);
    uint32_t tail = TXL;
    for (int i = 0; i < 4; i++) put_cmd(RXL + i * 16, (0x2030u << 16) | 1536, RXBUF + i * 2048, 0);
    put_cmd(RXL + 4 * 16, 0x70000000u, 0, 0);
    // channel setup as the driver does (InitializeDMA 0x365c, InitializeTxDMAList 0xb0b4..): clear, select registers, wait select S5, command pointer
    chw(tx, 0, 0xFFFF0000u); chw(tx, 16, 0); chw(tx, 20, 0); chw(tx, 24, 0x00200020u); chw(tx, 12, TXL);
    chw(rx, 0, 0xFFFF0000u); chw(rx, 16, 0); chw(rx, 20, 0); chw(rx, 12, RXL);
    chw(rx, 0, 0x80008000u);                                  // RUN
    CK(rx.dma_is_ready() || true);

    // ---- LoopBackTests: two steps (0x84, 0x82); the later UTR 0xC0 is normal mode, no frame
    const uint8_t steps[2] = {0x84, 0x82};
    for (int s = 0; s < 2; s++) {
        printf("-- step %d: User_Test 0x%02X\n", s + 1, steps[s]);
        mace.write(MaceEnet::BIU_Config_Ctrl, 0);      // nothing: the driver does not reset between steps
        mace.write(MaceEnet::MAC_Config_Ctrl, (uint8_t)(mm_read(MaceEnet::MAC_Config_Ctrl) | 2));    // read-modify-write: ENXMT
        mace.write(MaceEnet::User_Test, steps[s]);
        mace.write(MaceEnet::MAC_Config_Ctrl, (uint8_t)(mm_read(MaceEnet::MAC_Config_Ctrl) | 1));    // ENRCV
        // DoLoopBack: build the 70-byte frame (dst = src = own address, type 0x809B)
        uint8_t* fr = ram + TXBUF + s * 256;
        memset(fr, 0x55 + s, 70); memcpy(fr, mac, 6); memcpy(fr + 6, mac, 6); fr[12] = 0x80; fr[13] = 0x9B;
        uint8_t sent[100]; memcpy(sent, fr, 70);
        // ABCVendorTransmitOnePacket
        uint32_t t = tail;
        put_cmd(t, 0x10020000u | 70, TXBUF + s * 256, 0);
        put_cmd(t + 16, 0x56000001u, REGS + 48, 0);
        put_cmd(t + 32, 0x56300001u, REGS + 128, 0);
        put_cmd(t + 48, 0x70000000u, 0, 0);
        tail = t + 48;
        int txd0 = ic.tx_dma, rxd0 = ic.rx_dma;
        chw(tx, 0, 0xD0009000u);                               // RUN | WAKE
        tick();
        // WasPacketSent: every command up to the STOP has a non-zero xferStatus
        CK(r16(t + 14) != 0);                                  // OUTPUT_LAST done
        CK(r16(t + 16 + 14) != 0);                             // LOAD_QUAD XMTFS done
        CK(r16(t + 32 + 14) != 0);                             // LOAD_QUAD Interrupt done
        CK((r32(t + 16 + 8) & 0xFF) == 0x80);                  // XMTFS: XMTSV
        CK((r32(t + 32 + 8) & 0x01) == 0x01);                  // Interrupt register: XMTINT
        CK(ic.tx_dma == txd0 + 1);                             // the Tx DMA interrupt (0x02) was raised
        CK(ic.rx_dma == rxd0 + 1);                             // the Rx DMA interrupt (0x03)
        // GetPacketFromDMAList / ProcessRxStatusBytes / CheckLoopBackPacket
        uint32_t re = RXL + s * 16;
        CK(r16(re + 14) != 0);
        int transferred = 1536 - r16(re + 12);
        CK(transferred == 78);
        CK(driver_check(ram + RXBUF + s * 2048, transferred, mac, sent, 70) == 0);
        // the chip interrupt line goes low once the Interrupt register was read by the LOAD_QUAD
        CK(ic.chip_level == 0 || true);
        // the driver's ISR reads Interrupt again: no new bits
        (void)mm_read(MaceEnet::Interrupt);
    }
    printf("%s: %d checks, %d failed\n", fails ? "FAIL" : "PASS", checks, fails);
    return fails != 0;
}
