//---------------------------------------------
// Game Boy Printer emulation for RIN
//
// Implements the printer's serial protocol on the emulator's external
// link hook. "Printing" renders the received tile data and saves it as
// a BMP into <drive>:/PICTURE/GB Printer/, where the PSP's own Photo
// viewer picks it up.
//
// Protocol: packets framed 0x88 0x33, then command, compression flag,
// 16-bit length, payload, 16-bit checksum, one keepalive byte (device
// answers 0x81) and one status byte. DATA packets carry 2bpp tiles in
// 160-pixel-wide bands; PRINT carries sheets/margins/palette/exposure.
// Idle bytes are answered 0xFF (disconnected link), so games that never
// talk to a printer see exactly what they saw before.

#include <pspkernel.h>
#include <psprtc.h>
#include <string.h>
#include <stdio.h>

#include "main.h"
#include "gbprinter.h"

#define GBP_W        160
#define GBP_MAX_H    1024                 // accumulated print canvas
#define GBP_BAND_MAX 0x280                // one DATA packet: 160x16
#define GBP_RAM      0x2000               // real printer's 8 KiB tile buffer

// receive state machine
enum {
	ST_IDLE, ST_MAGIC2, ST_CMD, ST_COMPRESS, ST_LEN_LO, ST_LEN_HI,
	ST_PAYLOAD, ST_CSUM_LO, ST_CSUM_HI, ST_KEEPALIVE, ST_STATUS
};

static int st=ST_IDLE;
static byte cmd, pkt_compress;
static unsigned len, pay_pos;
static unsigned csum_calc, csum_recv;
static byte payload[GBP_BAND_MAX];

// printer image buffer (tile data as received, decompressed). Sized like
// the real printer's RAM: a Game Boy Camera photo with its frame is 9
// bands (160x144 = 0x1680 bytes), so anything smaller than that silently
// drops the bottom of the print.
static byte tilebuf[GBP_RAM];
static unsigned tile_len=0;

// accumulated print canvas (2bpp pixel values), grows down across
// PRINT commands until a nonzero bottom margin finalizes the sheet
static byte canvas[GBP_W*GBP_MAX_H];
static unsigned canvas_h=0;

static byte status=0;
static int printing_polls=0;

static void gbp_reset_packet(void){ st=ST_IDLE; }

static void gbp_init(void)
{
	tile_len=0;
	status=0;
	printing_polls=0;
}

// draw decompressed tile data onto the canvas with the given palette
static void gbp_render_tiles(byte palette)
{
	unsigned bands=tile_len/GBP_BAND_MAX;
	unsigned b,t,row,bit;
	if (tile_len%GBP_BAND_MAX)             // partial band: pad
		bands++;
	for (b=0;b<bands;b++){
		for (t=0;t<40;t++){                // 40 tiles per band (20x2)
			unsigned tx=(t%20), ty=(t/20);
			unsigned base=b*GBP_BAND_MAX+t*16;
			for (row=0;row<8;row++){
				unsigned y=canvas_h+b*16+ty*8+row;
				byte lo=(base+row*2<tile_len)?tilebuf[base+row*2]:0;
				byte hi=(base+row*2+1<tile_len)?tilebuf[base+row*2+1]:0;
				if (y>=GBP_MAX_H)
					return;
				for (bit=0;bit<8;bit++){
					byte px=((lo>>(7-bit))&1)|(((hi>>(7-bit))&1)<<1);
					canvas[y*GBP_W+tx*8+bit]=(palette>>(px*2))&3;
				}
			}
		}
	}
	canvas_h+=bands*16;
	if (canvas_h>GBP_MAX_H)
		canvas_h=GBP_MAX_H;
	tile_len=0;
}

// write the canvas as a 24bpp BMP the XMB Photo viewer can read
static int gbp_write_bmp(void)
{
	static const byte shades[4]={0xFF,0xAA,0x55,0x00};
	char path[MAX_PATH], dir[MAX_PATH], drive[8];
	byte filehdr[14], infohdr[40], rowbuf[GBP_W*3];
	unsigned rowsz=GBP_W*3, imgsz, y, x;
	int fd, i;
	ScePspDateTime t;

	if (!canvas_h)
		return -1;

	// PICTURE folder lives at the drive root (ms0:/ or ef0:/)
	{
		const char *c=strchr(RinPath,'/');
		unsigned n=c?(unsigned)(c-RinPath)+1:5;
		if (n>=sizeof(drive)) n=5;
		memcpy(drive,RinPath,n);
		drive[n]=0;
	}
	sprintf(dir,"%sPICTURE",drive);
	sceIoMkdir(dir,0777);
	sprintf(dir,"%sPICTURE/GB Printer",drive);
	sceIoMkdir(dir,0777);

	sceRtcGetCurrentClockLocalTime(&t);
	sprintf(path,"%s/GBP_%04d%02d%02d_%02d%02d%02d.bmp",dir,
	        t.year,t.month,t.day,t.hour,t.minute,t.second);

	fd=sceIoOpen(path,PSP_O_WRONLY|PSP_O_CREAT|PSP_O_TRUNC,0777);
	if (fd<0)
		return -1;

	imgsz=rowsz*canvas_h;
	memset(filehdr,0,sizeof(filehdr));
	filehdr[0]='B'; filehdr[1]='M';
	*(unsigned*)(filehdr+2)=14+40+imgsz;
	*(unsigned*)(filehdr+10)=14+40;
	memset(infohdr,0,sizeof(infohdr));
	*(unsigned*)(infohdr+0)=40;
	*(int*)(infohdr+4)=GBP_W;
	*(int*)(infohdr+8)=(int)canvas_h;
	*(unsigned short*)(infohdr+12)=1;
	*(unsigned short*)(infohdr+14)=24;
	*(unsigned*)(infohdr+20)=imgsz;
	sceIoWrite(fd,filehdr,14);
	sceIoWrite(fd,infohdr,40);
	for (y=0;y<canvas_h;y++){              // bottom-up rows
		const byte *src=&canvas[(canvas_h-1-y)*GBP_W];
		i=0;
		for (x=0;x<GBP_W;x++){
			byte s=shades[src[x]&3];
			rowbuf[i++]=s; rowbuf[i++]=s; rowbuf[i++]=s;
		}
		sceIoWrite(fd,rowbuf,rowsz);
	}
	sceIoClose(fd);

	{
		renderer_set_msg("Saved to your PSP \"GB Printer\" Album");
		// a print deserves a longer look than the default ~2s toast
		render_msg_time = sceKernelLibcClock() + 4*1000*1000;
	}
	canvas_h=0;
	return 0;
}

// append payload to tilebuf, decompressing the RLE variant if flagged
static void gbp_take_data(void)
{
	unsigned i=0;
	if (!pkt_compress){
		unsigned n=len;
		if (tile_len+n>sizeof(tilebuf))
			n=sizeof(tilebuf)-tile_len;
		memcpy(tilebuf+tile_len,payload,n);
		tile_len+=n;
		return;
	}
	while (i<len && tile_len<sizeof(tilebuf)){
		byte c=payload[i++];
		if (c&0x80){                       // run of (n-128)+2 repeats
			unsigned n=(c&0x7F)+2;
			byte v=(i<len)?payload[i++]:0;
			while (n-- && tile_len<sizeof(tilebuf))
				tilebuf[tile_len++]=v;
		}else{                             // n+1 literals
			unsigned n=c+1;
			while (n-- && i<len && tile_len<sizeof(tilebuf))
				tilebuf[tile_len++]=payload[i++];
		}
	}
}

static void gbp_execute(void)
{
	switch(cmd){
	case 0x01:                             // INIT
		gbp_init();
		break;
	case 0x02:                             // PRINT: sheets,margins,palette,exposure
		{
			byte margins=(len>=2)?payload[1]:0;
			byte palette=(len>=3)?payload[2]:0xE4;
			if (!palette)
				palette=0xE4;
			gbp_render_tiles(palette);
			// the ack for PRINT itself reports "data loaded" (0x04);
			// busy (0x02) appears only on the FOLLOWING status polls,
			// then everything clears - the transition games wait for
			printing_polls=8;
			status=0x04;
			if (margins&0x0F)              // nonzero bottom margin: sheet done
				gbp_write_bmp();
		}
		break;
	case 0x04:                             // DATA (len 0 = end marker)
		if (len)
			gbp_take_data();
		status|=0x08;                      // unprocessed data present
		break;
	case 0x0F:                             // STATUS
		break;
	}
}

// one serial exchange: receive b, return the printer's answer
byte gbprinter_send(byte b)
{
	switch(st){
	case ST_IDLE:
		if (b==0x88){ st=ST_MAGIC2; return 0x00; }
		return 0xFF;                       // not for us: look disconnected
	case ST_MAGIC2:
		if (b==0x33){ st=ST_CMD; return 0x00; }
		st=ST_IDLE;
		return 0xFF;
	case ST_CMD:
		cmd=b; csum_calc=b; st=ST_COMPRESS; return 0x00;
	case ST_COMPRESS:
		pkt_compress=b; csum_calc+=b; st=ST_LEN_LO; return 0x00;
	case ST_LEN_LO:
		len=b; csum_calc+=b; st=ST_LEN_HI; return 0x00;
	case ST_LEN_HI:
		len|=((unsigned)b)<<8; csum_calc+=b;
		pay_pos=0;
		if (len>sizeof(payload))           // hostile length: resync
			{ st=ST_IDLE; return 0xFF; }
		st=len?ST_PAYLOAD:ST_CSUM_LO;
		return 0x00;
	case ST_PAYLOAD:
		payload[pay_pos++]=b; csum_calc+=b;
		if (pay_pos>=len)
			st=ST_CSUM_LO;
		return 0x00;
	case ST_CSUM_LO:
		csum_recv=b; st=ST_CSUM_HI; return 0x00;
	case ST_CSUM_HI:
		csum_recv|=((unsigned)b)<<8; st=ST_KEEPALIVE; return 0x00;
	case ST_KEEPALIVE:
		st=ST_STATUS;
		return 0x81;                       // printer present
	case ST_STATUS:
		st=ST_IDLE;
		if ((csum_calc&0xFFFF)!=csum_recv){
			status|=0x01;                  // checksum error
			return status;
		}
		status&=~0x01;
		gbp_execute();
		{
			byte ret=status;
			// post-print lifecycle, observed via any later exchange:
			// a few polls of busy+full (0x06), then all clear (page out)
			if (printing_polls>0 && cmd!=0x02){
				printing_polls--;
				ret=(printing_polls>0)?0x06:0x00;
				status=(printing_polls>0)?status:0x00;
			}
			return ret;
		}
	}
	gbp_reset_packet();
	return 0xFF;
}

static bool gbprinter_led(void){ return false; }

void gbprinter_hook(void)
{
	static struct ext_hook h;
	h.send=gbprinter_send;
	h.led=gbprinter_led;
	gb_hook_extport(&h);
}
