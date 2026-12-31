/*
 * Copyright (c) 2023-2026, ArtInChip Technology Co., Ltd
 *
 * SPDX-License-Identifier: Apache-2.0
 * Modified for the D126 handheld by the AI-handheld project, 2026-12-30.
 *
 * Authors: Xiong Hao <hao.xiong@artinchip.com>
 */

#include <aic_core.h>
#include <aic_utils.h>
#include <aicupg.h>
#include <usbd_core.h>
#include "usbd_aicupg.h"

#define USBD_VID           0x33C3
#define USBD_PID           0x6677

#ifdef AICUPG_WEBUSB
/* Windows caches the OS string probe by VID, PID and bcdDevice. */
#define AICUPG_USB_REV     0x0210

/* Microsoft OS 1.0 descriptors for the existing single AICUPG interface.
 * Use EP0 for OS queries only. The upgrade protocol still uses bulk 81/02.
 */
#define AICUPG_MS_VENDOR   0x17

static const uint8_t aicupg_ms_string[] __ALIGN_END = {
    18, USB_DESCRIPTOR_TYPE_STRING,
    'M', 0, 'S', 0, 'F', 0, 'T', 0, '1', 0, '0', 0, '0', 0,
    AICUPG_MS_VENDOR, 0
};

static const uint8_t aicupg_ms_compat[] __ALIGN_END = {
    DBVAL(40), WBVAL(0x0100), WBVAL(4), 1, /* one function */
    0, 0, 0, 0, 0, 0, 0,
    0, 1, /* interface 0, reserved byte must be 1 */
    'W', 'I', 'N', 'U', 'S', 'B', 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, /* sub-compatible ID */
    0, 0, 0, 0, 0, 0
};

static const uint8_t aicupg_ms_property[] __ALIGN_END = {
    DBVAL(142), WBVAL(0x0100), WBVAL(5), WBVAL(1),
    DBVAL(132), DBVAL(1), WBVAL(40), /* REG_SZ, UTF-16LE including NUL */
    'D',0,'e',0,'v',0,'i',0,'c',0,'e',0,'I',0,'n',0,'t',0,'e',0,
    'r',0,'f',0,'a',0,'c',0,'e',0,'G',0,'U',0,'I',0,'D',0,0,0,
    DBVAL(78), /* {94D571C7-2871-4E50-8D77-4087929B391F} */
    '{',0,'9',0,'4',0,'D',0,'5',0,'7',0,'1',0,'C',0,'7',0,'-',0,
    '2',0,'8',0,'7',0,'1',0,'-',0,'4',0,'E',0,'5',0,'0',0,'-',0,
    '8',0,'D',0,'7',0,'7',0,'-',0,'4',0,'0',0,'8',0,'7',0,'9',0,
    '2',0,'9',0,'B',0,'3',0,'9',0,'1',0,'F',0,'}',0,0,0
};

_Static_assert(sizeof(aicupg_ms_string) == 18, "MS OS string");
_Static_assert(sizeof(aicupg_ms_compat) == 40, "MS compatible ID");
_Static_assert(sizeof(aicupg_ms_property) == 142, "MS extended property");
_Static_assert(CONFIG_USBDEV_REQUEST_BUFFER_LEN >= 142, "AICUPG EP0 response buffer");

static const uint8_t *aicupg_ms_properties[] = { aicupg_ms_property };
static struct usb_msosv1_descriptor aicupg_ms = {
    .string = aicupg_ms_string,
    .vendor_code = AICUPG_MS_VENDOR,
    .compat_id = aicupg_ms_compat,
    .comp_id_property = aicupg_ms_properties
};

#else
#define AICUPG_USB_REV     0x0101
#endif

/*!< endpoint address */
#define BULK_OUT_EP  0x02
#define BULK_IN_EP   0x81

/*!< config descriptor size */
#define USB_CONFIG_SIZE (9 + 9 + 7 + 7)

#ifdef CONFIG_USB_HS
#define BULK_MAX_MPS 512
#else
#define BULK_MAX_MPS 64
#endif

#define AICUPG_USB_DEVICE_DESCRIPTOR_INIT(bcdUSB, bDeviceClass,         \
                                   bDeviceSubClass, bDeviceProtocol,    \
                                   idVendor, idProduct, bcdDevice,      \
                                   bNumConfigurations)                  \
    0x12,                       /* bLength */                           \
    USB_DESCRIPTOR_TYPE_DEVICE, /* bDescriptorType */                   \
    WBVAL(bcdUSB),              /* bcdUSB */                            \
    bDeviceClass,               /* bDeviceClass */                      \
    bDeviceSubClass,            /* bDeviceSubClass */                   \
    bDeviceProtocol,            /* bDeviceProtocol */                   \
    0x40,                       /* bMaxPacketSize */                    \
    WBVAL(idVendor),            /* idVendor */                          \
    WBVAL(idProduct),           /* idProduct */                         \
    WBVAL(bcdDevice),           /* bcdDevice */                         \
    USB_STRING_MFC_INDEX,       /* iManufacturer */                     \
    USB_STRING_PRODUCT_INDEX,   /* iProduct */                          \
    0,    /* iSerial */                           \
    bNumConfigurations          /* bNumConfigurations */

/*!< global descriptor */
static const uint8_t usb_upg_descriptor[] = {
    AICUPG_USB_DEVICE_DESCRIPTOR_INIT(USB_2_0, 0, 0, 0, USBD_VID, USBD_PID, AICUPG_USB_REV, 1),
    USB_CONFIG_DESCRIPTOR_INIT(USB_CONFIG_SIZE, 1, 1, USB_CONFIG_BUS_POWERED, 0xFA),
    USB_INTERFACE_DESCRIPTOR_INIT(0, 0, 2, 0xFF, 0xFF, 0xFF, 0),
    USB_ENDPOINT_DESCRIPTOR_INIT(BULK_IN_EP, USB_ENDPOINT_TYPE_BULK, BULK_MAX_MPS, 0),
    USB_ENDPOINT_DESCRIPTOR_INIT(BULK_OUT_EP, USB_ENDPOINT_TYPE_BULK, BULK_MAX_MPS, 0),
    ///////////////////////////////////////
    /// string0 descriptor
    ///////////////////////////////////////
    USB_LANGID_INIT(0x0409),
    ///////////////////////////////////////
    /// string1 descriptor
    ///////////////////////////////////////
    0x16,                       /* bLength */
    USB_DESCRIPTOR_TYPE_STRING, /* bDescriptorType */
    'A', 0x00,                  /* wcChar0 */
    'r', 0x00,                  /* wcChar1 */
    't', 0x00,                  /* wcChar2 */
    'i', 0x00,                  /* wcChar3 */
    'n', 0x00,                  /* wcChar4 */
    'c', 0x00,                  /* wcChar5 */
    'h', 0x00,                  /* wcChar6 */
    'i', 0x00,                  /* wcChar7 */
    'p', 0x00,                  /* wcChar8 */
    0x00, 0x00,                 /* wcChar9 */
    ///////////////////////////////////////
    /// string2 descriptor
    ///////////////////////////////////////
    0x24,                       /* bLength */
    USB_DESCRIPTOR_TYPE_STRING, /* bDescriptorType */
    'A', 0x00,                  /* wcChar0 */
    'r', 0x00,                  /* wcChar1 */
    't', 0x00,                  /* wcChar2 */
    'i', 0x00,                  /* wcChar3 */
    'n', 0x00,                  /* wcChar4 */
    'c', 0x00,                  /* wcChar5 */
    'h', 0x00,                  /* wcChar6 */
    'i', 0x00,                  /* wcChar7 */
    'p', 0x00,                  /* wcChar8 */
    ' ', 0x00,                  /* wcChar9 */
    'D', 0x00,                  /* wcChar10 */
    'e', 0x00,                  /* wcChar11 */
    'v', 0x00,                  /* wcChar12 */
    'i', 0x00,                  /* wcChar13 */
    'c', 0x00,                  /* wcChar14 */
    'e', 0x00,                  /* wcChar15 */
    0x00, 0x00,                 /* wcChar16 */
    ///////////////////////////////////////
    /// string3 descriptor
    ///////////////////////////////////////
    0x16,                       /* bLength */
    USB_DESCRIPTOR_TYPE_STRING, /* bDescriptorType */
    '2', 0x00,                  /* wcChar0 */
    '0', 0x00,                  /* wcChar1 */
    '2', 0x00,                  /* wcChar2 */
    '2', 0x00,                  /* wcChar3 */
    '1', 0x00,                  /* wcChar4 */
    '2', 0x00,                  /* wcChar5 */
    '3', 0x00,                  /* wcChar6 */
    '4', 0x00,                  /* wcChar7 */
    '5', 0x00,                  /* wcChar8 */
    '6', 0x00,                  /* wcChar9 */
#ifdef CONFIG_USB_HS
    ///////////////////////////////////////
    /// device qualifier descriptor
    ///////////////////////////////////////
    0x0a,
    USB_DESCRIPTOR_TYPE_DEVICE_QUALIFIER,
    0x00,
    0x02,
    0xFF,
    0xFF,
    0xFF,
    0x40,
    0x01,
    0x00,
#endif
#ifdef AICUPG_WEBUSB
    0 /* CherryUSB descriptor list terminator */
#endif
};

static struct usbd_interface intf0;
#ifndef AICUPG_WEBUSB
static struct usbd_interface intf1;
#endif

int usb_init(void)
{
    usbd_desc_register(0, usb_upg_descriptor);
#ifdef AICUPG_WEBUSB
    usbd_msosv1_desc_register(0, &aicupg_ms);
    /* The single interface registers both endpoints and arms one CBW read. */
#endif
    usbd_add_interface(0, usbd_aicupg_init_intf(&intf0, BULK_OUT_EP, BULK_IN_EP));
#ifndef AICUPG_WEBUSB
    usbd_add_interface(0, usbd_aicupg_init_intf(&intf1, BULK_OUT_EP, BULK_IN_EP));
#endif
    usbd_initialize(0, USB_DEV_BASE, NULL);
    return 0;
}

int usb_deinit(void)
{
    usbd_deinitialize(0);
    return 0;
}
