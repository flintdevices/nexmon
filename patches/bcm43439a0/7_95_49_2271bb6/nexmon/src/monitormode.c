#pragma NEXMON targetregion "patch"

#include <firmware_version.h>
#include <wrapper.h>
#include <structs.h>
#include <patcher.h>
#include <helper.h>
#include "d11.h"
#include "brcm.h"

//#define RADIOTAP_MCS
#include <ieee80211_radiotap.h>

#define MONITOR_DISABLED  0
#define MONITOR_IEEE80211 1
#define MONITOR_RADIOTAP  2
#define MONITOR_LOG_ONLY  3
#define MONITOR_DROP_FRM  4
#define MONITOR_IPV4_UDP  5

/*
 * BUILD 10: corrected addr2 offset. Diagnostic 9's raw dump showed the
 * 802.11 MAC header starts at p->data byte 0 directly (no PLCP prefix in
 * this delivery path) -- addr2 sits at the textbook offset 10
 * (FC(2)+Dur(2)+addr1(6)), confirmed by addr2==addr3 twelve bytes apart in
 * the raw dump. Captures RSSI + correct source MAC entirely via the
 * already-stable MONITOR_IEEE80211 (-m1) path, no xmit/radiotap code
 * touched.
 */
extern volatile int last_rssi;
extern volatile unsigned char last_mac[6];

/*
 * issue #180 diagnostic: capture the *pointer values* of the chain that
 * the original (pre-BUILD-10) MONITOR_RADIOTAP path walked before calling
 * the crashing xmit():
 *   wl->wlc->wlcif_list->wlif->dev->chained->funcs->xmit(...)   (if wlcif_list->next)
 *   wl->dev->chained->funcs->xmit(...)                           (otherwise)
 *
 * Every field read below is a read FROM a RAM-resident struct (wl_info,
 * wlc_info, wlc_if, wl_if, hndrte_dev are all dynamically allocated
 * firmware state, never ROM) -- so these reads are the same kind already
 * proven safe for last_rssi/last_mac and wl->wlc->monitor above. We
 * deliberately stop at the *value* of chained->funcs and never dereference
 * it (funcs likely points at a ROM-resident const ops table; reading
 * *through* it hung the firmware in a live test on real hardware, see
 * issue #180/#181 comments) -- this only reads the pointer values that
 * lead up to it, which is safe and still answers "is any link in this
 * chain NULL/garbage", the actual open question in #180.
 */
extern volatile unsigned int chain_wlc;
extern volatile unsigned int chain_wlcif_list;
extern volatile unsigned int chain_wlcif_list_next;
extern volatile unsigned int chain_wlif;
extern volatile unsigned int chain_dev;
extern volatile unsigned int chain_chained;
extern volatile unsigned int chain_funcs;

static void
capture_xmit_chain(struct wl_info *wl) {
    struct wlc_info *wlc = wl->wlc;
    chain_wlc = (unsigned int) wlc;
    if (!wlc) return;

    struct wlc_if *wlcif_list = wlc->wlcif_list;
    chain_wlcif_list = (unsigned int) wlcif_list;
    if (!wlcif_list) return;
    chain_wlcif_list_next = (unsigned int) wlcif_list->next;

    struct hndrte_dev *dev;
    if (wlcif_list->next) {
        struct wl_if *wlif = wlcif_list->wlif;
        chain_wlif = (unsigned int) wlif;
        if (!wlif) return;
        dev = wlif->dev;
    } else {
        dev = wl->dev;
    }
    chain_dev = (unsigned int) dev;
    if (!dev) return;

    struct hndrte_dev *chained = dev->chained;
    chain_chained = (unsigned int) chained;
    if (!chained) return;

    chain_funcs = (unsigned int) chained->funcs;
}

void
wl_monitor_hook(struct wl_info *wl, struct wl_rxsts *sts, struct sk_buff *p) {
    last_rssi = sts->signal;

    if (p->len >= 16) {
        unsigned char *addr2 = (unsigned char *) p->data + 10;
        int i;
        for (i = 0; i < 6; i++) last_mac[i] = addr2[i];
    }

    capture_xmit_chain(wl);

    switch(wl->wlc->monitor & 0xFF) {
        case MONITOR_RADIOTAP:
            break;

        case MONITOR_IEEE80211:
                wl_monitor(wl, sts, p);
            break;

        case MONITOR_LOG_ONLY:
                printf("frame received\n");
            break;

        case MONITOR_DROP_FRM:
            break;

        case MONITOR_IPV4_UDP:
                printf("%s: udp tunneling not implemented\n");
            break;
    }
}

__attribute__((at(0x81F6D6, "flashpatch", CHIP_VER_BCM43439a0, FW_VER_ALL)))
BLPatch(flash_patch_76, wl_monitor_hook);
