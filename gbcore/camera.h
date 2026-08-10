/*--------------------------------------------------
   RIN - Gameboy Emulator (based on TGB Dual)

   Game Boy Camera (Pocket Camera, cart type 0xFC)
   M64282FP sensor + mapper emulation.

   Sensor processing pipeline derived from GiiBiiAdvance
   (GPL-2.0-or-later, Copyright (c) 2011-2020 Antonio Nino Diaz).

   This program is free software; you can redistribute it and/or
   modify it under the terms of the GNU General Public License
   as published by the Free Software Foundation; either version 2
   of the License, or (at your option) any later version.
*/

#ifndef GB_CAMERA_H
#define GB_CAMERA_H

#define GBCAM_W                  128
#define GBCAM_H                  112
#define GBCAM_SENSOR_EXTRA_LINES 8
#define GBCAM_SENSOR_W           128
#define GBCAM_SENSOR_H           (GBCAM_H+GBCAM_SENSOR_EXTRA_LINES)

// Reference exposure: webcam pixel values pass unchanged when the ROM
// programs this exposure value (same default as GiiBiiAdvance).
#define GBCAM_EXPOSURE_REF       0x0200

void gbcam_reset(void);
byte gbcam_reg_read(word adr);
void gbcam_reg_write(word adr,byte dat);
void gbcam_tick(int clocks);

// mbc.c
void mbc_camera_write(word adr,byte dat);

#endif
