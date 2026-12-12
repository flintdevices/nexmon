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

void
wl_monitor_hook(struct wl_info *wl, struct wl_rxsts *sts, struct sk_buff *p) {
    last_rssi = sts->signal;

    if (p->len >= 16) {
        unsigned char *addr2 = (unsigned char *) p->data + 10;
        int i;
        for (i = 0; i < 6; i++) last_mac[i] = addr2[i];
    }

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
