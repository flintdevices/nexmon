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
extern volatile unsigned short last_chanspec;
extern volatile unsigned short last_datarate;
extern volatile unsigned char last_mcs;
extern volatile int last_noise;
extern volatile unsigned int last_frametype;

/*
 * issue #178: last_rssi/last_mac is a single global pair shared by every
 * received frame -- a consumer that reads last_mac then last_rssi (two
 * separate IOCTL round trips) can race against a newer frame landing in
 * between, applying frame A's RSSI to frame B's MAC. filter_mac, when
 * non-zero, restricts the *update* of last_rssi/last_mac to frames whose
 * source MAC matches it -- the host sets its target MAC once (SET_FILTER),
 * then last_rssi/last_mac only ever reflect that one peer, so the two
 * reads can never straddle a frame from someone else. filter_mac all-zero
 * (the default) disables filtering (keeps today's unfiltered behaviour).
 */
extern volatile unsigned char filter_mac[6];
extern volatile unsigned char filter_mac_enabled;

static int
mac_matches_filter(unsigned char *addr2) {
    if (!filter_mac_enabled) return 1;
    int i;
    for (i = 0; i < 6; i++) {
        if (addr2[i] != filter_mac[i]) return 0;
    }
    return 1;
}

/* issue #180 diagnostic -- see prior commit message / issue comments for
   why these reads (RAM-resident struct fields only) are safe, unlike
   dereferencing funcs itself (ROM-resident, hangs the firmware). */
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
    if (p->len >= 16) {
        unsigned char *addr2 = (unsigned char *) p->data + 10;
        if (mac_matches_filter(addr2)) {
            last_rssi = sts->signal;
            last_chanspec = sts->chanspec;
            last_datarate = sts->datarate;
            last_mcs = sts->mcs;
            last_noise = sts->noise;
            last_frametype = sts->nfrmtype;
            int i;
            for (i = 0; i < 6; i++) last_mac[i] = addr2[i];
        }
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
