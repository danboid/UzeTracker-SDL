/*
 *  UzeTracker SDL - MPU-401 MIDI port for DOS (UART mode)
 */
#ifndef MPU401_H
#define MPU401_H
#include <stdbool.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
extern int mpu_port, mpu_irq;                  /* 0 = no port known; -1 = no interrupt, polled */
bool mpu_option(const char* s);                /* "330", "330,9" (hex port, decimal IRQ) or "off" */
void mpu_option_text(char* out,int n);         /* the same to save it; "" if it wasn't given */
bool mpu_open(void);                           /* after the audio device: they may share an IRQ */
void mpu_close(void);
void mpu_input(bool on);
bool mpu_send(const uint8_t* d,int n);
int  mpu_read(void);                           /* next received byte or -1 */
void mpu_poll(void);
#ifdef __cplusplus
}
#endif
#endif
