/*
 * This file is part of the libopencm3 project.
 *
 * Copyright (C) 2013 Weston Schmidt <weston_schmidt@alumni.purdue.edu>
 * Copyright (C) 2013 Pavol Rusnak <stick@gk2.sk>
 *
 * This library is free software: you can redistribute it and/or modify
 * it under the terms of the GNU Lesser General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public License
 * along with this library.  If not, see <http://www.gnu.org/licenses/>.
 */

#include <stdlib.h>

#include <libopencm3/stm32/rcc.h>
#include <libopencm3/stm32/gpio.h>
#include <libopencm3/stm32/spi.h>
#include <libopencm3/usb/dwc/otg_common.h>
#include <libopencm3/usb/dwc/otg_fs.h>
#include <libopencm3/usb/usbd.h>
#include <libopencm3/usb/msc.h>
#include <libopencm3/cm3/nvic.h>
#include <libopencm3/cm3/scb.h>
#include "flash.h"
#include "xprintf.h"
#include "delay.h"
#include "sys.h"
extern system_options sys_opt;

#include "msc.h"

static const struct usb_device_descriptor dev_descr = {
    .bLength = USB_DT_DEVICE_SIZE,
    .bDescriptorType = USB_DT_DEVICE,
    .bcdUSB = 0x0110,
    .bDeviceClass = 0,
    .bDeviceSubClass = 0,
    .bDeviceProtocol = 0,
    .bMaxPacketSize0 = 64,
    .idVendor = 0x0483,
    .idProduct = 0x5741,
    .bcdDevice = 0x0200,
    .iManufacturer = 1,
    .iProduct = 2,
    .iSerialNumber = 3,
    .bNumConfigurations = 1,
};

static const struct usb_endpoint_descriptor msc_endp[] = {{
    .bLength = USB_DT_ENDPOINT_SIZE,
    .bDescriptorType = USB_DT_ENDPOINT,
    .bEndpointAddress = 0x01,
    .bmAttributes = USB_ENDPOINT_ATTR_BULK,
    .wMaxPacketSize = 64,
    .bInterval = 0,
}, {
    .bLength = USB_DT_ENDPOINT_SIZE,
    .bDescriptorType = USB_DT_ENDPOINT,
    .bEndpointAddress = 0x82,
    .bmAttributes = USB_ENDPOINT_ATTR_BULK,
    .wMaxPacketSize = 64,
    .bInterval = 0,
}};

static const struct usb_interface_descriptor msc_iface[] = {{
    .bLength = USB_DT_INTERFACE_SIZE,
    .bDescriptorType = USB_DT_INTERFACE,
    .bInterfaceNumber = 0,
    .bAlternateSetting = 0,
    .bNumEndpoints = 2,
    .bInterfaceClass = USB_CLASS_MSC,
    .bInterfaceSubClass = USB_MSC_SUBCLASS_SCSI,
    .bInterfaceProtocol = USB_MSC_PROTOCOL_BBB,
    .iInterface = 0,
    .endpoint = msc_endp,
    .extra = NULL,
    .extralen = 0
}};

static const struct usb_interface ifaces[] = {{
    .num_altsetting = 1,
    .altsetting = msc_iface,
}};

static const struct usb_config_descriptor config_descr = {
    .bLength = USB_DT_CONFIGURATION_SIZE,
    .bDescriptorType = USB_DT_CONFIGURATION,
    .wTotalLength = 0,
    .bNumInterfaces = 1,
    .bConfigurationValue = 1,
    .iConfiguration = 0,
    .bmAttributes = 0x80,
    .bMaxPower = 0xFA, // Set USB power to 500mA (was set to 100mA)
    .interface = ifaces,
};

static const char *usb_strings[] = {
    "PlayVectrex.com",
    "VEXTREME",
    "0000",
};

#if VXE_ENABLED && (HW_VER == 3)
/* Vectrex power-on while the card is mounted, on v0.3 boards.
 * v1.0 boards read Vectrex power on PA10 and disconnect at once (below). v0.3 boards have no such pin, but /HALT (PB12)
 * does the job: a switched-off Vectrex holds it low and it goes high at power-on (main.c reads it the same way at boot).
 * Disconnecting at once could cut off writes the computer has not sent yet, so here the card stays mounted until the
 * computer ejects it, or has sent nothing for VXE_HOST_QUIET_TICKS ticks of 20 ms. D3 blinks while it waits.
 * Time is counted in ticks rather than with millis(), which wraps every 35.8 s. */
#define VXE_HOST_QUIET_TICKS 1500u      /* 30 s */
#define VXE_BLINK_TICKS      12u        /* D3 toggles about every 250 ms */
static bool vxeHostWrote;
static int vxeWriteBlk(uint32_t lba, const uint8_t *copy_from)
{
    vxeHostWrote = true;
    return flashWriteBlk(lba, copy_from);
}
#define MSC_WRITE_BLK vxeWriteBlk
#else
#define MSC_WRITE_BLK flashWriteBlk
#endif

static usbd_device *msc_dev;
/* Buffer to be used for control requests. */
static uint8_t usbd_control_buffer[128];
static uint8_t lastUsbDev = 0;
static bool ramdisk_init = false; // only init once
uint32_t nonBlockingRamdiskTimer = 0; // disabled by default
uint32_t nonBlockingRamdiskTimeout = 950UL;
int ramdiskmain(int blocking) {
    if (!ramdisk_init) {
        ramdisk_init = true;
        rcc_periph_clock_enable(RCC_GPIOA);
        rcc_periph_clock_enable(RCC_OTGFS);
        // gpio_mode_setup(GPIOA, GPIO_MODE_AF, GPIO_PUPD_NONE, GPIO11 | GPIO12);
        gpio_mode_setup(GPIOA, GPIO_MODE_AF, GPIO_PUPD_NONE, GPIO11);
        gpio_mode_setup(GPIOA, GPIO_MODE_AF, GPIO_PUPD_PULLUP, GPIO12);
        gpio_set_af(GPIOA, GPIO_AF10, GPIO11 | GPIO12);
        flashInit();
        msc_dev = usbd_init(&otgfs_usb_driver, &dev_descr, &config_descr,
                usb_strings, 3,
                usbd_control_buffer, sizeof(usbd_control_buffer));
        // OTG_FS_GCCFG &= ~OTG_GCCFG_VBUSBSEN;
        // OTG_FS_GCCFG |= OTG_GCCFG_NOVBUSSENS;
        usb_msc_init(msc_dev, 0x82, 64, 0x01, 64, "GPL3", "VEXTREME",
                "0", (16*1024*2)-16, flashReadBlk, MSC_WRITE_BLK);
    }

    if (blocking == RAMDISK_NON_BLOCKING) {
        if (lastUsbDev != sys_opt.usb_dev && sys_opt.usb_dev == USB_DEV_WAIT) {
            xprintf("Connecting USB\n");
            usbd_disconnect(msc_dev, 0); // Re-connect USB, if disconnected
        }
        nonBlockingRamdiskTimeout = 1000UL;
    } else {
        xprintf("Connecting USB\n");
        usbd_disconnect(msc_dev, 0); // Re-connect USB, if disconnected
    }

    // Disable VBUS sense
    // OTG_FS_GCCFG &= ~OTG_GCCFG_VBUSBSEN;
    // OTG_FS_GCCFG |= OTG_GCCFG_NOVBUSSENS;

    // Enable VBUS sense
    // OTG_FS_GCCFG &= ~OTG_GCCFG_NOVBUSSENS;
    // OTG_FS_GCCFG |= OTG_GCCFG_VBUSBSEN;

    bool exit = false;
    if (blocking == RAMDISK_NON_BLOCKING) nonBlockingRamdiskTimer = millis();
    uint32_t lastFlashTick = 0;
    uint32_t exitTimer = 0; // disabled by default
#if (HW_VER >= 4)
    bool vectrexOffOnEntry = !gpio_get(GPIOA, GPIO10);
#endif
#if VXE_ENABLED && (HW_VER == 3)
    bool v03OffOnEntry = false;
    bool v03PoweredOn = false;
    uint32_t v03QuietTicks = 0;
    uint32_t v03BlinkTicks = 0;
    if (blocking == RAMDISK_BLOCKING) {
        gpio_mode_setup(GPIOB, GPIO_MODE_INPUT, GPIO_PUPD_PULLUP, GPIO12); // a cart outside a Vectrex reads high, not floating
        delay(30);
        v03OffOnEntry = !gpio_get(GPIOB, GPIO12);
        vxeHostWrote = false;
    }
#endif
    while (!exit) {
        usbd_poll(msc_dev);
        if (millis() - lastFlashTick >= 20UL) {
            lastFlashTick = millis();
            flashTick();

#if (HW_VER >= 4)
            // Every 20ms here check a new GPIO that detects when the Vectrex
            // is powered on.  Use this to exit the ramdisk when sys_opt.usb_dev == USB_DEV_DISABLED
            // Use case: "Forgetful Developer"
            // Vectrex off, plug in USB, forget to compile/flash cart.bin/eject USB,
            // Power on Vectrex without unplugging USB, USB will unmount automatically.
            if (vectrexOffOnEntry && gpio_get(GPIOA, GPIO10)) {
                delay(50); // crude debounce ;-)
                if (gpio_get(GPIOA, GPIO10)) {
                    xprintf("Vectrex Powered on - Disconnecting USB\n");
                    usbd_disconnect(msc_dev, 1); // Disconnect USB
                    exit = true;
                }
            }
#endif
#if VXE_ENABLED && (HW_VER == 3)
            if (v03OffOnEntry) {
                if (vxeHostWrote) {
                    vxeHostWrote = false;
                    v03QuietTicks = 0;
                } else if (v03QuietTicks < VXE_HOST_QUIET_TICKS) {
                    v03QuietTicks++;
                }
                if (!v03PoweredOn && gpio_get(GPIOB, GPIO12)) {
                    delay(50); // crude debounce, as above
                    if (gpio_get(GPIOB, GPIO12)) {
                        xprintf("Vectrex Powered on - waiting for eject, or 30 s with no writes\n");
                        flashDoWriteback(); // nothing of ours left in RAM from here on
                        v03PoweredOn = true;
                        v03BlinkTicks = 0;
                    }
                } else if (v03PoweredOn && !gpio_get(GPIOB, GPIO12)) {
                    v03PoweredOn = false; // switched off again: stay a USB disk
                    gpio_clear(GPIOB, GPIO0);
                }
                if (v03PoweredOn) {
                    if (++v03BlinkTicks >= VXE_BLINK_TICKS) {
                        v03BlinkTicks = 0;
                        gpio_toggle(GPIOB, GPIO0);
                    }
                    if (v03QuietTicks >= VXE_HOST_QUIET_TICKS) {
                        flashDoWriteback();
                        xprintf("No writes for 30 s - Disconnecting USB\n");
                        usbd_disconnect(msc_dev, 1); // Disconnect USB
                        exit = true;
                    }
                }
            }
#endif
        }

        // Host ejected USB, or Vectrex exited Dev Mode or wants to run cart.bin again
        // at any rate, let's bail from this loop soon!
        if (!exitTimer && (sys_opt.usb_dev == USB_DEV_EJECT ||
            sys_opt.usb_dev == USB_DEV_EXIT ||
            sys_opt.usb_dev == USB_DEV_RUN)) {

            nonBlockingRamdiskTimer = 0;
            exitTimer = millis();
        }

        // Give USB / flash some time to finish up, then exit
        if (exitTimer && (millis() - exitTimer >= 1000UL)) {
            exitTimer = 0; // disable again

            xprintf("Disconnecting USB\n");

            // Disable VBUS sense
            // OTG_FS_GCCFG &= ~OTG_GCCFG_VBUSBSEN;
            // OTG_FS_GCCFG |= OTG_GCCFG_NOVBUSSENS;

            // Enable VBUS sense
            // OTG_FS_GCCFG &= ~OTG_GCCFG_NOVBUSSENS;
            // OTG_FS_GCCFG |= OTG_GCCFG_VBUSBSEN;

            usbd_disconnect(msc_dev, 1); // Disconnect USB
            exit = true;
        }

        // Yield to Vectrex
        if (nonBlockingRamdiskTimer && (millis() - nonBlockingRamdiskTimer >= nonBlockingRamdiskTimeout)) {
            nonBlockingRamdiskTimer = 0; // disable again
            // xprintf("Y2V\n");
            exit = true;
        }
    }

#if VXE_ENABLED && (HW_VER == 3)
    if (blocking == RAMDISK_BLOCKING) {
        flashDoWriteback();
        gpio_mode_setup(GPIOB, GPIO_MODE_INPUT, GPIO_PUPD_NONE, GPIO12); // as before entry
        gpio_clear(GPIOB, GPIO0);
    }
#endif
    lastUsbDev = sys_opt.usb_dev;
    return 0;
}
