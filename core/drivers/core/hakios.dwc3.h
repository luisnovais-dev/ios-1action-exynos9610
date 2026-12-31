/* SPDX-License-Identifier: MIT-0 */
/*
 * hakios.dwc3.h: what hakios.usb_msc.c (the file-drop volume, usb_msc=1) needs of the DWC3 gadget driver
 * (hakios.dwc3.c), and what that driver needs of it. The gadget here is one file with the CDC-ACM console;
 * the storage function is a third interface on physical endpoints 6 and 7 (bulk OUT 0x03, bulk IN 0x83),
 * which nothing else in this kernel touches. Without usb_msc=1 they are never configured or enabled.
 *
 * Adapted from Scion-Project/scion-kernel PR #1165 (baxino), where the same function sits beside a boot disk
 * on these endpoints; here there is no boot disk. Thank you to its author.
 */
#ifndef _HAKIOS_DWC3_H_
#define _HAKIOS_DWC3_H_

#include <stdbool.h>
#include <stdint.h>

#define PEP_MSC_OUT             6
#define PEP_MSC_IN              7

/* where the wrappers and the data stage lie in the DMA block: after the console's 32 KB, only allocated
 * with usb_msc=1 (hakios.dwc3.c's dma_alloc) */
#define MSC_CBW_OFF             (32u * 1024u + 0x0000u)   /* a whole packet of room: 512 bytes */
#define MSC_CSW_OFF             (32u * 1024u + 0x0400u)
#define MSC_DATA_OFF            (32u * 1024u + 0x1000u)
#define MSC_DATA_SIZE           (64u * 1024u)
#define DMA_SIZE_MSC            (32u * 1024u + 0x1000u + MSC_DATA_SIZE)

#ifndef TRBCTL_NORMAL
#define TRBCTL_NORMAL           (1u << 4)
#endif
#ifndef DEPCFG_ACTION_INIT
#define DEPCFG_ACTION_INIT      (0u << 30)
#endif

/* hakios.dwc3.c, for the storage function: the poll's thread alone calls these */
bool dwc3_high_speed(void);
volatile uint8_t *dwc3_dma(void);
uint64_t dwc3_dma_pa(void);
bool dwc3_pep_active(int p);
int dwc3_start_xfer(int p, uint64_t buf_pa, uint32_t len, uint32_t trbctl);
void dwc3_end_xfer(int p);
int dwc3_ep_config(int p, uint32_t type, uint32_t mps, uint32_t action, uint32_t interval_m1);
void dwc3_ep_enable(uint32_t mask);
void dwc3_ep_disable(uint32_t mask);
uint32_t dwc3_xfer_done(int p);
int dwc3_say(const char *format, ...) __printflike(1, 2);

/* hakios.usb_msc.c: none of it runs without usb_msc=1 */
bool usb_msc_on(void);
void usb_msc_up(void);                  /* the host has configured the device */
void usb_msc_down(void);
void usb_msc_complete(int p);
void usb_msc_pump(void);

#endif /* _HAKIOS_DWC3_H_ */
