/*
 *  UzeTracker SDL - stand-ins for the AVR and Uzebox kernel headers, so that
 *  the tracker core stays close to the console sources
 */
#ifndef COMPAT_H
#define COMPAT_H

#include <stdint.h>
#include <stdbool.h>
#include <string.h>

typedef uint8_t  u8;
typedef int8_t   s8;
typedef uint16_t u16;
typedef int16_t  s16;
typedef uint32_t u32;
typedef int32_t  s32;

/* there is only one address space here */
#define PROGMEM
#define PSTR(s)            (s)
#define pgm_read_byte(p)   (*(const u8*)(p))
#define strcpy_P           strcpy
#define strcmp_P           strcmp
#define memcpy_P           memcpy

/* patch commands (kernel/defines.h) */
#define PC_ENV_SPEED     0
#define PC_NOISE_PARAMS  1
#define PC_WAVE          2
#define PC_NOTE_UP       3
#define PC_NOTE_DOWN     4
#define PC_NOTE_CUT      5
#define PC_NOTE_HOLD     6
#define PC_ENV_VOL       7
#define PC_PITCH         8
#define PC_TREMOLO_LEVEL 9
#define PC_TREMOLO_RATE  10
#define PC_SLIDE         11
#define PC_SLIDE_SPEED   12
#define PC_LOOP_START    13
#define PC_LOOP_END      14
#define PATCH_END        0xff

#endif
