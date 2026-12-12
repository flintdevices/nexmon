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

extern volatile int last_rssi;
extern volatile unsigned char last_mac[6];
extern volatile unsigned short last_chanspec;
extern volatile unsigned short last_datarate;
extern volatile unsigned char last_mcs;
extern volatile int last_noise;
extern volatile unsigned int last_frametype;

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

/*
 * issue #180 diagnostic -- RAM-only reads of the chain the original
 * MONITOR_RADIOTAP code walks before calling xmit(). Never dereferences
 * funcs itself (ROM-resident on this chip; a live test showed reading
 * through it hangs the firmware -- see #180/#181 comments).
 */
extern volatile unsigned int chain_wlc;
extern volatile unsigned int chain_wlcif_list;
extern volatile unsigned int chain_wlcif_list_next;
extern volatile unsigned int chain_wlif;
extern volatile unsigned int chain_dev;
extern volatile unsigned int chain_chained;
extern volatile unsigned int chain_funcs;
extern volatile unsigned int chain_resolved_dev;  /* preview of resolve_chained_dev() -- 0 means the fix would safely no-op, non-zero means it would call xmit() */

/*
 * issue #180 root cause (found live on hardware, see issue comments):
 * the original code unconditionally dereferenced
 * wlcif_list->wlif->dev->chained->funcs->xmit(...) when wlcif_list->next
 * was non-NULL, but wlif was observed NULL in that exact situation on
 * this chip/topology (single STA interface) -- a plain NULL-pointer
 * crash, not a ROM/addressing issue. This fixed version falls back to
 * wl->dev (the same device wl_monitor_hook/MONITOR_IEEE80211 already
 * uses safely) whenever the "preferred" path is missing any link, and
 * never calls xmit() at all if the fallback is also incomplete.
 *
 * NOT validated with -m2 live yet beyond this fix landing cleanly --
 * testing it is inherently the same class of risk the original crash
 * was (SDIO bus hang), done deliberately with a watchdog reboot armed
 * (see issue #180 comments for the exact procedure).
 */
static struct hndrte_dev *
resolve_chained_dev(struct wl_info *wl) {
    struct wlc_info *wlc = wl->wlc;
    if (!wlc) return 0;

    struct wlc_if *wlcif_list = wlc->wlcif_list;
    struct hndrte_dev *dev = 0;

    if (wlcif_list && wlcif_list->next && wlcif_list->wlif) {
        dev = wlcif_list->wlif->dev;
    }
    if (!dev) {
        dev = wl->dev;
    }
    if (!dev || !dev->chained || !dev->chained->funcs) {
        return 0;
    }
    return dev;
}

void
wl_monitor_radiotap(struct wl_info *wl, struct wl_rxsts *sts, struct sk_buff *p) {
    struct hndrte_dev *dev = resolve_chained_dev(wl);
    if (!dev) return;

    struct sk_buff *p_new = pkt_buf_get_skb(wl->wlc->osh, p->len + sizeof(struct nexmon_radiotap_header));
    if (!p_new) return;

    struct nexmon_radiotap_header *frame = (struct nexmon_radiotap_header *) p_new->data;
    struct tsf tsf;
    wlc_bmac_read_tsf(wl->wlc_hw, &tsf.tsf_l, &tsf.tsf_h);

    frame->header.it_version = 0;
    frame->header.it_pad = 0;
    frame->header.it_len = sizeof(struct nexmon_radiotap_header);
    frame->header.it_present =
          (1<<IEEE80211_RADIOTAP_TSFT)
        | (1<<IEEE80211_RADIOTAP_FLAGS)
        | (1<<IEEE80211_RADIOTAP_CHANNEL)
        | (1<<IEEE80211_RADIOTAP_DBM_ANTSIGNAL);
    frame->tsf.tsf_l = tsf.tsf_l;
    frame->tsf.tsf_h = tsf.tsf_h;
    frame->flags = IEEE80211_RADIOTAP_F_FCS;
    frame->chan_freq = wlc_phy_channel2freq(CHSPEC_CHANNEL(sts->chanspec));
    frame->chan_flags = 0;
    frame->dbm_antsignal = sts->signal;

    memcpy(p_new->data + sizeof(struct nexmon_radiotap_header), p->data + 6, p->len - 6);

    p_new->len -= 6;

    dev->chained->funcs->xmit(dev, dev->chained, p_new);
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

    {
        struct wlc_info *wlc = wl->wlc;
        chain_wlc = (unsigned int) wlc;
        if (wlc) {
            struct wlc_if *wlcif_list = wlc->wlcif_list;
            chain_wlcif_list = (unsigned int) wlcif_list;
            if (wlcif_list) {
                chain_wlcif_list_next = (unsigned int) wlcif_list->next;
                struct hndrte_dev *dev = 0;
                if (wlcif_list->next) {
                    struct wl_if *wlif = wlcif_list->wlif;
                    chain_wlif = (unsigned int) wlif;
                    if (wlif) dev = wlif->dev;
                } else {
                    dev = wl->dev;
                }
                chain_dev = (unsigned int) dev;
                if (dev) {
                    struct hndrte_dev *chained = dev->chained;
                    chain_chained = (unsigned int) chained;
                    if (chained) {
                        chain_funcs = (unsigned int) chained->funcs;
                    }
                }
            }
        }
    }

    chain_resolved_dev = (unsigned int) resolve_chained_dev(wl);

    switch(wl->wlc->monitor & 0xFF) {
        case MONITOR_RADIOTAP:
                wl_monitor_radiotap(wl, sts, p);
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
