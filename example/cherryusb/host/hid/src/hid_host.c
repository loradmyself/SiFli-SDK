/*
 * SPDX-FileCopyrightText: 2019-2025 SiFli Technologies(Nanjing) Co, Ltd
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "rtthread.h"
#include "usbh_core.h"
#include "usbh_hid.h"

static USB_NOCACHE_RAM_SECTION USB_MEM_ALIGNX uint8_t hid_keyboard_buffer[64];
static USB_NOCACHE_RAM_SECTION USB_MEM_ALIGNX uint8_t hid_mouse_buffer[64];

void usbh_hid_keyboard_callback(void *arg, int nbytes)
{
    struct usbh_hid *hid_class = (struct usbh_hid *)arg;

    if (nbytes > 0)
    {
        for (int i = 0; i < nbytes; i++)
        {
            USB_LOG_RAW("0x%02x ", hid_keyboard_buffer[i]);
        }
        USB_LOG_RAW("nbytes:%d\r\n", nbytes);
        usbh_int_urb_fill(&hid_class->intin_urb, hid_class->hport, hid_class->intin,
                          hid_keyboard_buffer, hid_class->intin->wMaxPacketSize, 0,
                          usbh_hid_keyboard_callback, hid_class);
        usbh_submit_urb(&hid_class->intin_urb);
    }
}

void usbh_hid_mouse_callback(void *arg, int nbytes)
{
    struct usbh_hid *hid_class = (struct usbh_hid *)arg;

    if (nbytes > 0)
    {
        for (int i = 0; i < nbytes; i++)
        {
            USB_LOG_RAW("0x%02x ", hid_mouse_buffer[i]);
        }
        USB_LOG_RAW("nbytes:%d\r\n", nbytes);
        usbh_int_urb_fill(&hid_class->intin_urb, hid_class->hport, hid_class->intin,
                          hid_mouse_buffer, hid_class->intin->wMaxPacketSize, 0,
                          usbh_hid_mouse_callback, hid_class);
        usbh_submit_urb(&hid_class->intin_urb);
    }
}

void usbh_hid_run(struct usbh_hid *hid_class)
{
    if (hid_class != NULL)
    {
        if (hid_class->hport->config.intf[hid_class->intf]
                .altsetting[0]
                .intf_desc.bInterfaceProtocol == HID_PROTOCOL_KEYBOARD)
        {
            usbh_int_urb_fill(&hid_class->intin_urb, hid_class->hport,
                              hid_class->intin, hid_keyboard_buffer,
                              hid_class->intin->wMaxPacketSize, 0,
                              usbh_hid_keyboard_callback, hid_class);
            usbh_submit_urb(&hid_class->intin_urb);
            USB_LOG_RAW("mount a keyboard\r\n");
        }
        else if (hid_class->hport->config.intf[hid_class->intf]
                 .altsetting[0]
                 .intf_desc.bInterfaceProtocol == HID_PROTOCOL_MOUSE)
        {
            usbh_int_urb_fill(&hid_class->intin_urb, hid_class->hport,
                              hid_class->intin, hid_mouse_buffer,
                              hid_class->intin->wMaxPacketSize, 0,
                              usbh_hid_mouse_callback, hid_class);
            usbh_submit_urb(&hid_class->intin_urb);
            USB_LOG_RAW("mount a mouse\r\n");
        }
        else
        {
            ;
        }
    }
}

void usbh_class_test(void)
{
    printf("hid host test\r\n");
}

/* ---- temporary bring-up debug command, remove after issue is closed ---- */
#ifdef SOC_SF32LB57X
#include "bf0_hal.h"

static void usbdump(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    rt_kprintf("hclk      : %u\n", (unsigned)HAL_RCC_GetHCLKFreq(CORE_ID_DEFAULT));
    rt_kprintf("hpsys_rcc : CSR=0x%08x USBCR=0x%08x\n",
               (unsigned)hwp_hpsys_rcc->CSR, (unsigned)hwp_hpsys_rcc->USBCR);
    rt_kprintf("hpsys_cfg : USBCR=0x%08x\n", (unsigned)hwp_hpsys_cfg->USBCR);
    rt_kprintf("usbc      : power=0x%02x devctl=0x%02x is=0x%02x ie=0x%02x\n",
               (unsigned)hwp_usbc->power, (unsigned)hwp_usbc->devctl,
               (unsigned)hwp_usbc->intrusb, (unsigned)hwp_usbc->intrusbe);
    rt_kprintf("usbc      : mode48m=%d usbcfg=0x%02x faddr=0x%02x frame=0x%04x\n",
               (int)hwp_usbc->mode_48m, (unsigned)hwp_usbc->usbcfg,
               (unsigned)hwp_usbc->faddr, (unsigned)hwp_usbc->frame);
}
MSH_CMD_EXPORT(usbdump, dump usbc host registers);
#endif
