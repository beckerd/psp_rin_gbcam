/*--------------------------------------------------
   RIN - Gameboy Emulator (based on TGB Dual)

   Game Boy Camera (Pocket Camera, cart type 0xFC)
   M64282FP sensor + controller emulation.

   Sensor processing pipeline derived from GiiBiiAdvance
   (GPL-2.0-or-later, Copyright (c) 2011-2020 Antonio Nino Diaz).

   This program is free software; you can redistribute it and/or
   modify it under the terms of the GNU General Public License
   as published by the Free Software Foundation; either version 2
   of the License, or (at your option) any later version.
*/

#include "gb.h"
#include "camera.h"

// A000-A035 (mirrored each 0x80 bytes over A000-BFFF in register mode)
static byte cam_reg[0x36];
static int cam_clocks_left;

// Host camera frame, 0-255 grayscale, [row][col]
static byte cam_webcam_buf[GBCAM_SENSOR_H][GBCAM_SENSOR_W];
// Image processed by the retina chip (signed while filtering)
static short cam_retina_buf[GBCAM_SENSOR_H][GBCAM_SENSOR_W];
static short cam_temp_buf[GBCAM_SENSOR_H][GBCAM_SENSOR_W];

static int cam_clamp(int min,int value,int max)
{
	if (value<min) return min;
	if (value>max) return max;
	return value;
}

static int cam_min(int a,int b){ return (a<b)?a:b; }
static int cam_max(int a,int b){ return (a>b)?a:b; }

void gbcam_reset(void)
{
	memset(cam_reg,0,sizeof(cam_reg));
	cam_clocks_left=0;
}

// 4x4x3 threshold matrix from registers 6..0x35. Returns GB color 0-3
// (3 = darkest).
static int cam_matrix_process(int value,int x,int y)
{
	int base=6+((y&3)*4+(x&3))*3;

	if (value<cam_reg[base+0]) return 3;
	if (value<cam_reg[base+1]) return 2;
	if (value<cam_reg[base+2]) return 1;
	return 0;
}

static void gbcam_take_picture(void)
{
	int i,j,value;
	int p_bits,m_bits;
	int n_bit,vh_bits,e3_bit,i_bit,filtering_mode;
	int exposure,alpha4;
	byte *tiles;
	// Edge enhancement ratio * 4 : 0.5,0.75,1.0,1.25,2,3,4,5
	static const int edge_alpha4[8]={2,3,4,5,8,12,16,20};

	renderer_camera_get_frame(&cam_webcam_buf[0][0]);

	// Register 0 : 1-D filtering plus/minus signals
	p_bits=0; m_bits=0;
	switch((cam_reg[0]>>1)&3){
	case 0: p_bits=0x00; m_bits=0x01; break;
	case 1: p_bits=0x01; m_bits=0x00; break;
	case 2:
	case 3: p_bits=0x01; m_bits=0x02; break;
	}

	// Register 1
	n_bit=(cam_reg[1]&0x80)>>7;
	vh_bits=(cam_reg[1]>>5)&3;

	// Registers 2-3
	exposure=(cam_reg[2]<<8)|cam_reg[3];

	// Register 4
	alpha4=edge_alpha4[(cam_reg[4]&0x70)>>4];
	e3_bit=(cam_reg[4]&0x80)>>7;
	i_bit=(cam_reg[4]&0x08)>>3;

	// Capture duration (4MHz clocks)
	cam_clocks_left=4*(32446+(n_bit?0:512)+16*exposure);

	// Sensor: exposure, level shift to ~3.1V range, optional invert.
	// Kept signed (-128..127) while filtering.
	for (j=0;j<GBCAM_SENSOR_H;j++){
		for (i=0;i<GBCAM_SENSOR_W;i++){
			value=cam_webcam_buf[j][i];
			value=(value*exposure)/GBCAM_EXPOSURE_REF;
			value=128+((value-128)/8);
			value=cam_clamp(0,value,255);
			if (i_bit)
				value=255-value;
			cam_retina_buf[j][i]=value-128;
		}
	}

	filtering_mode=(n_bit<<3)|(vh_bits<<1)|e3_bit;
	switch(filtering_mode){
	case 0x0: // 1-D filtering
		for (j=0;j<GBCAM_SENSOR_H;j++)
			for (i=0;i<GBCAM_SENSOR_W;i++)
				cam_temp_buf[j][i]=cam_retina_buf[j][i];
		for (j=0;j<GBCAM_SENSOR_H;j++){
			for (i=0;i<GBCAM_SENSOR_W;i++){
				int ms=cam_temp_buf[cam_min(j+1,GBCAM_SENSOR_H-1)][i];
				int px=cam_temp_buf[j][i];

				value=0;
				if (p_bits&1) value+=px;
				if (p_bits&2) value+=ms;
				if (m_bits&1) value-=px;
				if (m_bits&2) value-=ms;
				cam_retina_buf[j][i]=cam_clamp(-128,value,127);
			}
		}
		break;

	case 0x2: // 1-D filtering + horiz. enhancement : P + {2P-(MW+ME)}*alpha
		for (j=0;j<GBCAM_SENSOR_H;j++){
			for (i=0;i<GBCAM_SENSOR_W;i++){
				int mw=cam_retina_buf[j][cam_max(0,i-1)];
				int me=cam_retina_buf[j][cam_min(i+1,GBCAM_SENSOR_W-1)];
				int px=cam_retina_buf[j][i];

				cam_temp_buf[j][i]=cam_clamp(0,px+((2*px-mw-me)*alpha4)/4,255);
			}
		}
		for (j=0;j<GBCAM_SENSOR_H;j++){
			for (i=0;i<GBCAM_SENSOR_W;i++){
				int ms=cam_temp_buf[cam_min(j+1,GBCAM_SENSOR_H-1)][i];
				int px=cam_temp_buf[j][i];

				value=0;
				if (p_bits&1) value+=px;
				if (p_bits&2) value+=ms;
				if (m_bits&1) value-=px;
				if (m_bits&2) value-=ms;
				cam_retina_buf[j][i]=cam_clamp(-128,value,127);
			}
		}
		break;

	case 0xE: // 2D enhancement : P + {4P-(MN+MS+ME+MW)}*alpha
		for (j=0;j<GBCAM_SENSOR_H;j++){
			for (i=0;i<GBCAM_SENSOR_W;i++){
				int mn=cam_retina_buf[cam_max(0,j-1)][i];
				int ms=cam_retina_buf[cam_min(j+1,GBCAM_SENSOR_H-1)][i];
				int mw=cam_retina_buf[j][cam_max(0,i-1)];
				int me=cam_retina_buf[j][cam_min(i+1,GBCAM_SENSOR_W-1)];
				int px=cam_retina_buf[j][i];

				cam_temp_buf[j][i]=cam_clamp(-128,px+((4*px-mw-me-mn-ms)*alpha4)/4,127);
			}
		}
		for (j=0;j<GBCAM_SENSOR_H;j++)
			for (i=0;i<GBCAM_SENSOR_W;i++)
				cam_retina_buf[j][i]=cam_temp_buf[j][i];
		break;

	case 0x1: // Undocumented, output is a single color on real hardware
		for (j=0;j<GBCAM_SENSOR_H;j++)
			for (i=0;i<GBCAM_SENSOR_W;i++)
				cam_retina_buf[j][i]=0;
		break;

	default: // No filtering
		break;
	}

	// Controller: threshold matrix, then write 2bpp tiles to SRAM bank 0
	// at 0xA100 (16x14 tiles, 16 bytes each).
	tiles=get_sram()+0x100;
	memset(tiles,0,GBCAM_W*GBCAM_H/4);
	for (j=0;j<GBCAM_H;j++){
		for (i=0;i<GBCAM_W;i++){
			int color;
			byte *tile_base;

			value=cam_retina_buf[j+GBCAM_SENSOR_EXTRA_LINES/2][i]+128;
			color=cam_matrix_process(value,i,j);
			tile_base=tiles+((j>>3)*16+(i>>3))*16+(j&7)*2;
			if (color&1)
				tile_base[0]|=1<<(7-(i&7));
			if (color&2)
				tile_base[1]|=1<<(7-(i&7));
		}
	}
}

// Reads in register mode: only register 0 is readable (bit0 = capturing),
// everything else returns 0.
byte gbcam_reg_read(word adr)
{
	if ((adr&0x7F)==0)
		return cam_reg[0];
	return 0x00;
}

void gbcam_reg_write(word adr,byte dat)
{
	int reg=adr&0x7F;

	if (reg>=0x36)
		return;

	cam_reg[reg]=dat;

	if (reg==0){
		cam_reg[0]&=7;
		if (dat&1)
			gbcam_take_picture();
	}
}

void gbcam_tick(int clocks)
{
	if (cam_clocks_left>0){
		cam_clocks_left-=clocks;
		if (cam_clocks_left<=0){
			cam_clocks_left=0;
			cam_reg[0]&=~1; // Ready
		}
	}
}
