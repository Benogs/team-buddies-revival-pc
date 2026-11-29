// sio.cpp - serial port 0: DualShock controllers (digital/analog, config mode, rumble), and with the
// `multitap` setting a multitap in port 1 holding the pads of players 1-4 (port 2 is then empty; with g_six, an
// online session of 5 or 6, port 2 holds a second multitap with the pads of players 5-8).
// Memory cards are handled by the HLE kernel, so card addresses get no answer here.
//
// Multitap (psx-spx "Multitap Controller Access", modelled like DuckStation's multitap, which libpad games
// accept): address 0nh talks to the pad in slot n alone. An access whose third byte is 01h (REQ) makes the NEXT
// access a long one: 80h, 5Ah and 4 x 8 bytes, per slot the pad's id, 5Ah and data (FFh: no pad). Its command
// must be 42h, or it ends after 5Ah. Inside it each slot's 8 bytes are a whole pad packet passed through (the
// game sends the slot's command, 00h and the parameters), and what comes back is what the pads answered in the
// previous long access: the multitap buffers the four replies.
#include "psx.h"

static u16 s_ctrl, s_mode, s_baud;
static u32 s_stat = 0x5;          // TX ready 1 + TX finished
static u8 s_rx;
static bool s_rx_full;
static bool s_ack_pending;

struct DualShock {
    bool config = false;
    bool analog = false;
    bool locked = false;
    u8 map[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}; // rumble mapping set with command 4Dh
};
static DualShock s_ds[2][4];      // [port][multitap slot]

static bool s_active;             // a controller is answering the current packet
static int s_pos;                 // byte index within the packet (0 = address)
static u8 s_cmd;
static u8 s_data[32];             // response bytes after 0x5A
static u8 s_param[32];            // bytes received after 0x5A
static int s_len;                 // number of data bytes
static int s_tap_slot;            // multitap slot of the current packet (0 without one)

static bool s_tap_req[2];         // per port: the previous access through the multitap had REQ (third byte 01h)
static bool s_tap_access;         // the current packet goes through the multitap
static bool s_tap_all;            // ... and is a long one (all four slots)
static u8 s_blk_cmd, s_blk_data[6], s_blk_param[6]; // long access: the packet of the slot being passed through
static int s_blk_len;
static struct TapBuf { u8 b[32]; TapBuf() { memset(b, 0xFF, sizeof b); } } s_tap_buf[2]; // per port: replies for the next long access

// power-on state (the soft reset that starts an online session; a fresh boot already has it)
void sio_reset() {
    s_ctrl = s_mode = s_baud = 0;
    s_stat = 0x5;
    s_rx = 0;
    s_rx_full = s_ack_pending = false;
    for (auto& port_ds : s_ds) for (DualShock& d : port_ds) d = DualShock{};
    s_active = false;
    s_pos = 0;
    s_cmd = 0;
    memset(s_data, 0, sizeof s_data);
    memset(s_param, 0, sizeof s_param);
    s_len = 0;
    s_tap_slot = 0;
    s_tap_req[0] = s_tap_req[1] = s_tap_access = s_tap_all = false;
    s_blk_cmd = 0;
    memset(s_blk_data, 0, sizeof s_blk_data);
    memset(s_blk_param, 0, sizeof s_blk_param);
    s_blk_len = 0;
    for (TapBuf& t : s_tap_buf) t = TapBuf{};
}

static int port() { return (s_ctrl >> 13) & 1; }
static bool selected() { return (s_ctrl & 2) != 0; }
static bool tap() { return g_settings.multitap && (port() == 0 || g_six); }
static int player() { return tap() ? port() * 4 + s_tap_slot : port(); }

static void buttons(int pl, u8* out) {
    const bool over = g_pad_override.frames > 0; // the online screens steer the menus
    u16 b = (u16)~(over ? g_pad_override.buttons[pl] : g_pads[pl].buttons);
    out[0] = b & 0xFF;
    out[1] = b >> 8;
    out[2] = g_pads[pl].rx;
    out[3] = g_pads[pl].ry;
    out[4] = over ? 0x80 : g_pads[pl].lx;
    out[5] = over ? 0x80 : g_pads[pl].ly;
}

// analog mode: set by the game (44h), or by the analog_stick setting (like pressing the pad's ANALOG button)
static bool analog(const DualShock& d) { return d.analog || g_settings.analog_stick; }

// one command to one pad: its id byte, data and length
static u8 pad_begin(const DualShock& d, int pl, u8 cmd, u8* data, int& len) {
    memset(data, 0, 6);
    if (!d.config) {
        // normal mode: every command reads the buttons (43h may switch to config mode afterwards)
        buttons(pl, data);
        len = analog(d) ? 6 : 2;
        return analog(d) ? 0x73 : 0x41;
    }
    len = 6;
    switch (cmd) {
    case 0x42: buttons(pl, data); break;
    case 0x45: data[0] = 0x01; data[1] = 0x02; data[2] = analog(d) ? 1 : 0; data[3] = 0x02; data[4] = 0x01; data[5] = 0x00; break;
    case 0x47: data[2] = 0x02; data[4] = 0x01; break;
    case 0x4D: memcpy(data, d.map, 6); break;
    default: break; // 43h, 44h, 46h, 4Ch: zeros until the parameter arrives
    }
    return 0xF3;
}

// parameter byte i arrived (answers that depend on it)
static void pad_param(const DualShock& d, u8 cmd, int i, u8 v, u8* data) {
    if (!d.config || i != 0) return;
    if (cmd == 0x46) {
        static const u8 r0[4] = {0x01, 0x02, 0x00, 0x0A}, r1[4] = {0x01, 0x01, 0x01, 0x14};
        memcpy(data + 2, v ? r1 : r0, 4);
    } else if (cmd == 0x4C) {
        data[3] = v ? 0x07 : 0x04;
    }
}

// the packet is over: mode changes, rumble
static void pad_end(DualShock& d, int pl, u8 cmd, const u8* param) {
    switch (cmd) {
    case 0x42:
        if (!d.config) {
            u8 small = 0, big = 0;
            for (int i = 0; i < 6; i++) {
                if (d.map[i] == 0x00) small = param[i] ? 0xFF : 0;
                if (d.map[i] == 0x01) big = param[i];
            }
            g_pads[pl].motor_small = small;
            g_pads[pl].motor_big = big;
        }
        break;
    case 0x43: d.config = param[0] == 0x01; break;
    case 0x44:
        if (d.config) { d.analog = param[0] == 0x01; d.locked = param[1] == 0x03; }
        break;
    case 0x4D:
        if (d.config) memcpy(d.map, param, 6);
        break;
    }
}

// long multitap access, data byte i (0-31): slot i / 8 gets byte i % 8 of its own packet; returns the byte
// buffered from the previous long access and keeps this pad's reply for the next one
static u8 tap_all_byte(int i, u8 tx) {
    u8* const buf = s_tap_buf[port()].b;
    const u8 out = buf[i];
    buf[i] = 0xFF;
    const int k = port() * 4 + i / 8, j = i % 8;   // k: the player
    if (!g_pads[k].connected) return out;
    DualShock& d = s_ds[port()][i / 8];
    u8 rx = 0xFF;
    if (j == 0) { // the command: the pad answers its id meanwhile
        s_blk_cmd = tx;
        memset(s_blk_param, 0, sizeof s_blk_param);
        rx = pad_begin(d, k, tx, s_blk_data, s_blk_len);
    } else if (j == 1) {
        rx = 0x5A;
    } else {
        s_blk_param[j - 2] = tx;
        pad_param(d, s_blk_cmd, j - 2, tx, s_blk_data);
        rx = j - 2 < s_blk_len ? s_blk_data[j - 2] : 0xFF; // a digital pad's 2 bytes, then FFh
        if (j == 7) pad_end(d, k, s_blk_cmd, s_blk_param);
    }
    buf[i] = rx;
    return out;
}

// response to the command byte; returns the id byte
static u8 begin_command(u8 cmd) {
    s_cmd = cmd;
    memset(s_data, 0, sizeof s_data);
    memset(s_param, 0, sizeof s_param);
    if (s_tap_all) { s_len = 32; return 0x80; }
    return pad_begin(s_ds[port()][s_tap_slot], player(), cmd, s_data, s_len);
}

static void param_received(int i, u8 v) {
    s_param[i] = v;
    if (s_tap_all) return;
    if (i < 6) pad_param(s_ds[port()][s_tap_slot], s_cmd, i, v, s_data);
}

static void end_packet() {
    if (s_tap_all) return; // long access: each slot's packet ended with its 8th byte
    pad_end(s_ds[port()][s_tap_slot], player(), s_cmd, s_param);
}

static void ev_sio(int) {
    // byte transfer finished: data is in RX, ACK follows shortly when the device answers
    s_rx_full = true;
    s_stat |= 0x2 | 0x4;
    if (s_ack_pending) {
        s_ack_pending = false;
        s_stat |= 0x80 | 0x200; // /ACK low + interrupt request
        if (s_ctrl & 0x1000) irq_raise(IRQ_SIO0);
    }
}

static void transfer(u8 tx) {
    u8 rx = 0xFF;
    bool ack = false;
    if (!selected()) {
        s_active = false;
        s_pos = 0;
    } else if (s_pos == 0) {
        // address byte: 01h = controller (02h-04h: multitap slot B-D), 81h = memory card (not answered here)
        const bool addr = tx == 0x01 || (tap() && tx >= 0x02 && tx <= 0x04);
        s_tap_slot = tap() && addr ? tx - 1 : 0;
        // with the multitap, player 2's pad is in slot B, not in port 2 (which is empty, or the second multitap)
        const bool present = (tap() || !g_settings.multitap) && g_pads[player()].connected;
        s_tap_access = tap() && addr && present;
        s_tap_all = s_tap_access && s_tap_req[port()];
        if (s_tap_access) s_tap_req[port()] = false; // until this access's third byte says otherwise
        if (g_settings.log_level >= 2 && tx == 0x01) {
            static bool seen[2][2];
            if (!seen[port()][present]) { seen[port()][present] = true; plog("sio: port %d polled, controller %s\n", port() + 1, present ? "present" : "absent"); }
            static bool once[2];
            if (s_tap_all && !once[port()]) { once[port()] = true; plog("sio: multitap read (players %d-%d)\n", port() * 4 + 1, port() * 4 + 4); }
        }
        s_active = addr && present;
        ack = s_active;
        s_pos = 1;
    } else if (s_active) {
        if (s_pos == 1) {
            rx = begin_command(tx);
            ack = true;
        } else if (s_pos == 2) {
            rx = 0x5A;
            if (s_tap_access) s_tap_req[port()] = (tx & 1) != 0;
            ack = !(s_tap_all && s_cmd != 0x42); // a long access needs command 42h, else it ends here
            if (!ack) s_active = false;
        } else {
            int i = s_pos - 3;
            if (s_tap_all) rx = i < 32 ? tap_all_byte(i, tx) : 0xFF;
            else {
                if (i < (int)sizeof s_param) param_received(i, tx);
                rx = i < s_len ? s_data[i] : 0xFF;
            }
            ack = i + 1 < s_len;
            if (!ack) { end_packet(); s_active = false; }
        }
        s_pos++;
    }
    if (g_settings.log_level >= 4)
        plog("sio tx %02X rx %02X ack %d pos %d ctrl %04X\n", tx, rx, ack, s_pos, s_ctrl);
    s_rx = rx;
    s_ack_pending = ack;
    s_stat &= ~0x6u;
    s_rx_full = false;
    // ~8 bits at the programmed baud rate, then the ACK pulse
    u64 cyc = (u64)(s_baud ? s_baud : 0x88) * 8 + (ack ? 120 : 0);
    sched_set(EV_SIO, cyc, ev_sio);
}

static u32 sio_read_impl(u32 off) {
    switch (off) {
    case 0x0: {
        u8 v = s_rx_full ? s_rx : 0xFF;
        s_rx_full = false;
        s_stat &= ~0x2u;
        return v | (v << 8) | (v << 16) | ((u32)v << 24);
    }
    case 0x4: {
        u32 v = s_stat | 0x1;
        if (s_rx_full) v |= 0x2;
        s_stat &= ~0x80u; // the ACK input goes high again after it was seen
        return v;
    }
    case 0x8: return s_mode;
    case 0xA: return s_ctrl;
    case 0xE: return s_baud;
    }
    return 0;
}

u32 sio_read(u32 off) {
    u32 v = sio_read_impl(off);
    if (g_settings.log_level >= 5) plog("sio r%X = %X\n", off, v);
    return v;
}

void sio_write(u32 off, u32 v) {
    if (g_settings.log_level >= 5) plog("sio w%X = %X\n", off, v);
    switch (off) {
    case 0x0: transfer((u8)v); break;
    case 0x8: s_mode = (u16)v; break;
    case 0xA:
        if (v & 0x40) { // reset
            s_ctrl = 0;
            s_stat = 0x5;
            s_rx_full = false;
            s_active = false;
            s_pos = 0;
            sched_cancel(EV_SIO);
            return;
        }
        if (v & 0x10) s_stat &= ~0x208u; // acknowledge IRQ and errors
        if (!(v & 2) || ((v ^ s_ctrl) & 0x2000)) { s_active = false; s_pos = 0; }
        s_ctrl = (u16)(v & ~0x50u);
        break;
    case 0xE: s_baud = (u16)v; break;
    }
}
