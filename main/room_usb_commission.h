#ifndef ROOM_USB_COMMISSION_H
#define ROOM_USB_COMMISSION_H
/* Synchronous generic USB-only local owner entry. Never starts Wi-Fi. */
void room_usb_commission_run(unsigned approved_hmac_key);
#endif
