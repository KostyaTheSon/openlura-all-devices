#pragma once
#include <cstdint>
#include "demo.h"

namespace uefi_os {

static inline uint8_t inb(uint16_t port) {
    uint8_t v;
    __asm__ __volatile__("inb %1, %0" : "=a"(v) : "Nd"(port));
    return v;
}

static inline void outb(uint16_t port, uint8_t val) {
    __asm__ __volatile__("outb %0, %1" : : "a"(val), "Nd"(port));
}

static inline void ps2WaitWrite() {
    for (int i = 0; i < 100000; ++i) if ((inb(0x64) & 0x02) == 0) return;
}

static inline void ps2WaitRead() {
    for (int i = 0; i < 100000; ++i) if ((inb(0x64) & 0x01) != 0) return;
}

static inline void ps2MouseWrite(uint8_t val) {
    ps2WaitWrite(); outb(0x64, 0xD4);
    ps2WaitWrite(); outb(0x60, val);
    ps2WaitRead();  (void)inb(0x60);
}

struct Ps2State {
    float curX = 0.5f, curY = 0.5f;
    bool btnLeft = false, prevBtnLeft = false;
    int idleFrames = 999;
    uint8_t pkt0 = 0, pkt1 = 0, pkt2 = 0;
    int pktIdx = 0;
    bool extKey = false;
    bool rebootReq = false;

    void init(int w, int h) {
        curX = w * 0.5f; curY = h * 0.5f;
        while (inb(0x64) & 0x01) (void)inb(0x60);
        ps2WaitWrite(); outb(0x64, 0xA8); // Enable auxiliary mouse port
        ps2WaitWrite(); outb(0x64, 0x20); // Read compaq status byte
        ps2WaitRead();
        uint8_t st = (inb(0x60) | 0x02) & ~0x20;
        ps2WaitWrite(); outb(0x64, 0x60);
        ps2WaitWrite(); outb(0x60, st);
        ps2MouseWrite(0xF6); // Default settings
        ps2MouseWrite(0xF4); // Enable packet streaming
    }

    void poll(int w, int h, lura::InputState& in) {
        prevBtnLeft = btnLeft;
        bool moved = false;
        for (int guard = 0; guard < 256; ++guard) {
            uint8_t status = inb(0x64);
            if ((status & 0x01) == 0) break;
            uint8_t data = inb(0x60);
            if (status & 0x20) {
                // PS/2 Mouse byte
                if (pktIdx == 0 && (data & 0x08) == 0) continue; // sync bit 3
                if (pktIdx == 0) { pkt0 = data; pktIdx = 1; }
                else if (pktIdx == 1) { pkt1 = data; pktIdx = 2; }
                else {
                    pkt2 = data; pktIdx = 0;
                    int dx = (int)(int8_t)pkt1;
                    int dy = (int)(int8_t)pkt2;
                    btnLeft = (pkt0 & 0x01) != 0;
                    if (dx != 0 || dy != 0) moved = true;
                    curX += (float)dx * 1.35f;
                    curY -= (float)dy * 1.35f;
                    if (curX < 0.0f) curX = 0.0f;
                    if (curX > (float)(w - 1)) curX = (float)(w - 1);
                    if (curY < 0.0f) curY = 0.0f;
                    if (curY > (float)(h - 1)) curY = (float)(h - 1);
                }
            } else {
                // PS/2 Keyboard Set 1 scancode
                if (data == 0xE0) { extKey = true; continue; }
                bool released = (data & 0x80) != 0;
                uint8_t code = data & 0x7F;
                if (!released) {
                    if (extKey && code == 0x4B) in.left = true;
                    else if (extKey && code == 0x4D) in.right = true;
                    else if (extKey && code == 0x48) in.up = true;
                    else if (extKey && code == 0x50) in.down = true;
                    else if (code == 0x39 || code == 0x1C) in.minus = true; // Space / Enter
                    else if (code == 0x02) in.one = true;   // 1
                    else if (code == 0x03) in.two = true;   // 2
                    else if (code == 0x04) in.shake = true; // 3
                    else if (code == 0x01) rebootReq = true; // Esc -> CPU reset
                }
                extKey = false;
            }
        }
        if (moved || btnLeft) idleFrames = 0; else if (idleFrames < 999) ++idleFrames;
        in.ptrValid = (idleFrames < 75);
        in.ptrX = curX / (float)w;
        in.ptrY = curY / (float)h;
        in.a = btnLeft;
        in.aPressed = btnLeft && !prevBtnLeft;
        in.aReleased = !btnLeft && prevBtnLeft;
    }
};

} // namespace uefi_os
