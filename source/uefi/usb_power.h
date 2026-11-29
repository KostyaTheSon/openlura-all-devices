#pragma once
#include <cstdint>
#include "ps2_input.h"

namespace uefi_os {

static inline uint32_t pciRead32(uint8_t bus, uint8_t dev, uint8_t fn, uint8_t off) {
    uint32_t addr = 0x80000000U | ((uint32_t)bus << 16) | ((uint32_t)dev << 11)

                  | ((uint32_t)fn << 8) | (off & 0xFCU);
    __asm__ __volatile__("outl %0, %1" : : "a"(addr), "Nd"((uint16_t)0xCF8));
    uint32_t val;
    __asm__ __volatile__("inl %1, %0" : "=a"(val) : "Nd"((uint16_t)0xCFC));
    return val;
}

static inline void pciWrite32(uint8_t bus, uint8_t dev, uint8_t fn, uint8_t off, uint32_t val) {
    uint32_t addr = 0x80000000U | ((uint32_t)bus << 16) | ((uint32_t)dev << 11)

                  | ((uint32_t)fn << 8) | (off & 0xFCU);
    __asm__ __volatile__("outl %0, %1" : : "a"(addr), "Nd"((uint16_t)0xCF8));
    __asm__ __volatile__("outl %0, %1" : : "a"(val), "Nd"((uint16_t)0xCFC));
}

// Assert Port Power (PP) on all xHCI and EHCI root hub ports after ExitBootServices
// so USB keyboards, mice, and hubs stay powered on bare-metal hardware.
static inline void enableUsbPortPower() {
    for (int bus = 0; bus < 256; ++bus) {
        for (int dev = 0; dev < 32; ++dev) {
            uint32_t id0 = pciRead32((uint8_t)bus, (uint8_t)dev, 0, 0x00);
            if ((id0 & 0xFFFFU) == 0xFFFFU) continue;
            uint32_t hdr = pciRead32((uint8_t)bus, (uint8_t)dev, 0, 0x0C);
            int maxFn = ((hdr >> 16) & 0x80U) ? 8 : 1;

            for (int fn = 0; fn < maxFn; ++fn) {
                uint32_t id = pciRead32((uint8_t)bus, (uint8_t)dev, (uint8_t)fn, 0x00);
                if ((id & 0xFFFFU) == 0xFFFFU) continue;

                uint32_t cc = pciRead32((uint8_t)bus, (uint8_t)dev, (uint8_t)fn, 0x08);
                uint8_t baseClass = (uint8_t)(cc >> 24);
                uint8_t subClass  = (uint8_t)(cc >> 16);
                uint8_t progIf    = (uint8_t)(cc >> 8);
                if (baseClass != 0x0C || subClass != 0x03) continue;

                // Ensure Memory Space + Bus Master are enabled
                uint32_t cmd = pciRead32((uint8_t)bus, (uint8_t)dev, (uint8_t)fn, 0x04);
                if ((cmd & 0x06U) != 0x06U) {
                    pciWrite32((uint8_t)bus, (uint8_t)dev, (uint8_t)fn, 0x04, cmd | 0x06U);
                }

                uint32_t barLo = pciRead32((uint8_t)bus, (uint8_t)dev, (uint8_t)fn, 0x10);
                if (barLo & 0x01U) continue; // skip I/O space (UHCI)
                uint64_t mmioBase = (uint64_t)(barLo & ~0x0FU);
                if ((barLo & 0x06U) == 0x04U) {
                    uint32_t barHi = pciRead32((uint8_t)bus, (uint8_t)dev, (uint8_t)fn, 0x14);
                    mmioBase |= ((uint64_t)barHi << 32);
                }
                if (mmioBase == 0) continue;

                volatile uint8_t* cap = (volatile uint8_t*)(uintptr_t)mmioBase;
                uint8_t capLen = cap[0];
                if (capLen < 0x10) continue;
                volatile uint8_t* op = cap + capLen;

                if (progIf == 0x30) {
                    // xHCI (USB 3.x): assert PP (bit 9) on every root port without clearing RW1C bits
                    uint32_t hcs1 = *(volatile uint32_t*)(cap + 0x04);
                    uint32_t maxPorts = (hcs1 >> 24) & 0xFFU;
                    if (maxPorts > 64) maxPorts = 64;
                    constexpr uint32_t XHCI_PORTSC_PP   = (1U << 9);
                    constexpr uint32_t XHCI_PORTSC_RW1C = 0x00FE0000U | (1U << 1); // preserve change bits & PED
                    for (uint32_t p = 0; p < maxPorts; ++p) {
                        volatile uint32_t* portsc = (volatile uint32_t*)(op + 0x400U + p * 0x10U);
                        uint32_t v = *portsc;
                        if ((v & XHCI_PORTSC_PP) == 0) {
                            *portsc = (v & ~XHCI_PORTSC_RW1C) | XHCI_PORTSC_PP;
                        }
                    }
                } else if (progIf == 0x20) {
                    // EHCI (USB 2.0): assert PP (bit 12) on every root port
                    uint32_t hcsparams = *(volatile uint32_t*)(cap + 0x04);
                    uint32_t nPorts = hcsparams & 0x0FU;
                    constexpr uint32_t EHCI_PORTSC_PP   = (1U << 12);
                    constexpr uint32_t EHCI_PORTSC_RW1C = 0x0000002AU;
                    for (uint32_t p = 0; p < nPorts; ++p) {
                        volatile uint32_t* portsc = (volatile uint32_t*)(op + 0x44U + p * 4U);
                        uint32_t v = *portsc;
                        if ((v & EHCI_PORTSC_PP) == 0) {
                            *portsc = (v & ~EHCI_PORTSC_RW1C) | EHCI_PORTSC_PP;
                        }
                    }
                }
            }
        }
    }
}

} // namespace uefi_os
