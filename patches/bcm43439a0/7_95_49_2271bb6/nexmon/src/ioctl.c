#pragma NEXMON targetregion "patch"

#include <firmware_version.h>
#include <wrapper.h>
#include <structs.h>
#include <helper.h>
#include <patcher.h>
#include <nexioctls.h>
#include <capabilities.h>
#include <argprintf.h>

#define NEX_GET_LAST_RSSI 450
#define NEX_GET_LAST_MAC  451
#define NEX_SET_FILTER_MAC 452   /* issue #178: 6 bytes, all-zero disables */

/* issue #177: extra per-frame metadata, same volatile-global pattern as
   last_rssi/last_mac -- captured in monitormode.c from the wl_rxsts
   parameter (stack/caller-provided, safe to read, same as sts->signal). */
#define NEX_GET_LAST_CHANSPEC  461
#define NEX_GET_LAST_DATARATE  462
#define NEX_GET_LAST_MCS       463
#define NEX_GET_LAST_NOISE     464
#define NEX_GET_LAST_FRAMETYPE 465

/* issue #180 diagnostic -- see monitormode.c for why these are safe reads
   (RAM-resident struct fields only, never dereferences into ROM). */
#define NEX_GET_CHAIN_WLC            454
#define NEX_GET_CHAIN_WLCIF_LIST     455
#define NEX_GET_CHAIN_WLCIF_LIST_NXT 456
#define NEX_GET_CHAIN_WLIF           457
#define NEX_GET_CHAIN_DEV            458
#define NEX_GET_CHAIN_CHAINED        459
#define NEX_GET_CHAIN_FUNCS          460
#define NEX_GET_CHAIN_RESOLVED_DEV   466  /* preview of the #180 fix's resolve_chained_dev() */

/* issue #181 call-graph tracing -- bounded to the RAM region ONLY
   (0x0-0x80000). Unlike the earlier reverted ROM-range peek (which hung
   the firmware's IOCTL thread, see project memory), reading RAM is
   already proven safe by every other custom IOCTL above. Rejects any
   address/length that would read past RAMSIZE. */
#define NEX_SET_PEEK_ADDR 470
#define NEX_PEEK_RAM       471
#define NEXMON_RAMSIZE 0x80000

volatile unsigned int peek_addr = 0;

/* issue #181 -- submits a raw 802.11 frame to wlan0's OWN
   hndrte_dev->funcs->xmit, the address found by live call-graph tracing
   via NEX_PEEK_RAM (wl->dev->funcs->xmit == 0x818f29 on this exact
   chip/firmware -- see issue #181 comments for how it was found).
   IMPLEMENTED BUT NEVER FLASHED/TESTED LIVE: calling this will cause the
   radio to attempt to physically transmit `arg` as a raw 802.11 frame if
   it works as expected. Do not activate or test this build without
   explicit authorization -- see issue #181.
   Uses the upstream-reserved NEX_INJECT_FRAME=408 from nexioctls.h
   (never previously implemented for this chip). */

volatile int last_rssi = 0x7FFFFFFF;
volatile unsigned char last_mac[6] = {0xDE, 0xAD, 0xBE, 0xEF, 0x00, 0x01};
volatile unsigned char filter_mac[6] = {0, 0, 0, 0, 0, 1};
volatile unsigned char filter_mac_enabled = 0;

volatile unsigned short last_chanspec = 1;
volatile unsigned short last_datarate = 1;
volatile unsigned char last_mcs = 1;
volatile int last_noise = 0x7FFFFFFF;
volatile unsigned int last_frametype = 1;

volatile unsigned int chain_wlc = 1;
volatile unsigned int chain_wlcif_list = 1;
volatile unsigned int chain_wlcif_list_next = 1;
volatile unsigned int chain_wlif = 1;
volatile unsigned int chain_dev = 1;
volatile unsigned int chain_chained = 1;
volatile unsigned int chain_funcs = 1;
volatile unsigned int chain_resolved_dev = 1;

int
wlc_ioctl_hook(struct wlc_info *wlc, int cmd, char *arg, int len, void *wlc_if)
{
    argprintf_init(arg, len);
    int ret = IOCTL_ERROR;

    switch (cmd) {
        case NEX_GET_CAPABILITIES:
            if (len == 4) {
                memcpy(arg, &capabilities, 4);
                ret = IOCTL_SUCCESS;
            }
            break;

        case NEX_WRITE_TO_CONSOLE:
            if (len > 0) {
                arg[len-1] = 0;
                printf("ioctl: %s\n", arg);
                ret = IOCTL_SUCCESS;
            }
            break;

        case NEX_GET_LAST_RSSI:
            if (len == 4) {
                memcpy(arg, (void *) &last_rssi, 4);
                ret = IOCTL_SUCCESS;
            }
            break;

        case NEX_GET_LAST_MAC:
            if (len == 6) {
                memcpy(arg, (void *) last_mac, 6);
                ret = IOCTL_SUCCESS;
            }
            break;

        case NEX_SET_FILTER_MAC:
            if (len == 6) {
                int i;
                int all_zero = 1;
                for (i = 0; i < 6; i++) {
                    filter_mac[i] = (unsigned char) arg[i];
                    if (arg[i] != 0) all_zero = 0;
                }
                filter_mac_enabled = all_zero ? 0 : 1;
                ret = IOCTL_SUCCESS;
            }
            break;

        case NEX_GET_LAST_CHANSPEC:
            if (len == 2) { memcpy(arg, (void *) &last_chanspec, 2); ret = IOCTL_SUCCESS; }
            break;

        case NEX_GET_LAST_DATARATE:
            if (len == 2) { memcpy(arg, (void *) &last_datarate, 2); ret = IOCTL_SUCCESS; }
            break;

        case NEX_GET_LAST_MCS:
            if (len == 1) { memcpy(arg, (void *) &last_mcs, 1); ret = IOCTL_SUCCESS; }
            break;

        case NEX_GET_LAST_NOISE:
            if (len == 4) { memcpy(arg, (void *) &last_noise, 4); ret = IOCTL_SUCCESS; }
            break;

        case NEX_GET_LAST_FRAMETYPE:
            if (len == 4) { memcpy(arg, (void *) &last_frametype, 4); ret = IOCTL_SUCCESS; }
            break;

        case NEX_GET_CHAIN_WLC:
            if (len == 4) { memcpy(arg, (void *) &chain_wlc, 4); ret = IOCTL_SUCCESS; }
            break;

        case NEX_GET_CHAIN_WLCIF_LIST:
            if (len == 4) { memcpy(arg, (void *) &chain_wlcif_list, 4); ret = IOCTL_SUCCESS; }
            break;

        case NEX_GET_CHAIN_WLCIF_LIST_NXT:
            if (len == 4) { memcpy(arg, (void *) &chain_wlcif_list_next, 4); ret = IOCTL_SUCCESS; }
            break;

        case NEX_GET_CHAIN_WLIF:
            if (len == 4) { memcpy(arg, (void *) &chain_wlif, 4); ret = IOCTL_SUCCESS; }
            break;

        case NEX_GET_CHAIN_DEV:
            if (len == 4) { memcpy(arg, (void *) &chain_dev, 4); ret = IOCTL_SUCCESS; }
            break;

        case NEX_GET_CHAIN_CHAINED:
            if (len == 4) { memcpy(arg, (void *) &chain_chained, 4); ret = IOCTL_SUCCESS; }
            break;

        case NEX_GET_CHAIN_FUNCS:
            if (len == 4) { memcpy(arg, (void *) &chain_funcs, 4); ret = IOCTL_SUCCESS; }
            break;

        case NEX_GET_CHAIN_RESOLVED_DEV:
            if (len == 4) { memcpy(arg, (void *) &chain_resolved_dev, 4); ret = IOCTL_SUCCESS; }
            break;

        case NEX_SET_PEEK_ADDR:
            if (len == 4) { memcpy((void *) &peek_addr, arg, 4); ret = IOCTL_SUCCESS; }
            break;

        case NEX_PEEK_RAM:
            /* bounded: refuse anything that would read outside [0, RAMSIZE) */
            if (peek_addr < NEXMON_RAMSIZE && len <= (NEXMON_RAMSIZE - peek_addr)) {
                memcpy(arg, (void *) peek_addr, len);
                ret = IOCTL_SUCCESS;
            }
            break;

        case NEX_INJECT_FRAME:
            if (len > 0 && len <= 1500 && wlc->wl && wlc->wl->dev) {
                struct hndrte_dev *dev = wlc->wl->dev;
                if (dev->funcs && dev->funcs->xmit) {
                    struct sk_buff *p = pkt_buf_get_skb(wlc->osh, len);
                    if (p) {
                        memcpy(p->data, arg, len);
                        p->len = len;
                        dev->funcs->xmit(dev, dev, p);
                        ret = IOCTL_SUCCESS;
                    }
                }
            }
            break;

        default:
            ret = wlc_ioctl(wlc, cmd, arg, len, wlc_if);
    }

    return ret;
}

__attribute__((at(0x1EFC4, "", CHIP_VER_BCM43439a0, FW_VER_7_95_49_2271bb6)))
GenericPatch4(wlc_ioctl_hook, wlc_ioctl_hook + 1);
