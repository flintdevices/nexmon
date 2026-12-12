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

volatile int last_rssi = 0x7FFFFFFF;
volatile unsigned char last_mac[6] = {0xDE, 0xAD, 0xBE, 0xEF, 0x00, 0x01};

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

        default:
            ret = wlc_ioctl(wlc, cmd, arg, len, wlc_if);
    }

    return ret;
}

__attribute__((at(0x1EFC4, "", CHIP_VER_BCM43439a0, FW_VER_7_95_49_2271bb6)))
GenericPatch4(wlc_ioctl_hook, wlc_ioctl_hook + 1);
