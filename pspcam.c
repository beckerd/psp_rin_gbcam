//---------------------------------------------
// Go!Cam (Chotto Shot) capture for GB Camera emulation
//
// Reads 160x120 MJPEG frames from the USB camera in a background
// thread, decodes them with the hardware JPEG decoder and converts
// them to the 128x120 grayscale sensor image used by gbcore/camera.c.

#include <pspkernel.h>
#include <psputility.h>
#include <pspusb.h>
#include <pspusbacc.h>
#include <pspusbcam.h>
#include <pspjpeg.h>
#include <string.h>

#include "pspcam.h"
#include "main.h"
#include <stdio.h>

// On-screen trace of camera bring-up: real firmware crashes where the
// emulator (PPSSPP) fakes success, so show each step + result code.
#define CAMTRACE 0
#if CAMTRACE
static void camtrace(const char *step,int code)
{
	char buf[96];
	int y;
	sprintf(buf,"%08X",code);
	pgFillvram(0);
	// label + code on separate lines down the LEFT MARGIN: the centered
	// game window covers mid-screen when the capture thread traces
	for (y=6;y<250;y+=40){
		mh_print(2,y,step,0xFFFF);
		mh_print(2,y+12,buf,0xFFFF);
	}
	pgScreenFlipV();
	pgWaitVn(90); // ~1.5s
}
#else
#define camtrace(s,c)
#endif

// The USB/camera driver stack needs settling time between bring-up
// steps on real firmware - back-to-back calls crash the PSP. (Found the
// hard way: init worked with the on-screen trace enabled, whose draw
// delays were doing exactly this.)
static void cam_settle(void)
{
	sceKernelDelayThread(150*1000);
}

#define CAM_JPEG_W 160
#define CAM_JPEG_H 120
#define CAM_OUT_W  128
#define CAM_OUT_H  120

static u8 cam_workarea[64*1024] __attribute__((aligned(64)));
static u8 cam_jpegbuf[32*1024] __attribute__((aligned(64)));
// YCbCr output of the hardware JPEG decoder for up to 480x272 (the
// Go!Cam's native size). The Y plane at the start IS the grayscale
// image, so no RGBA conversion buffer is needed.
#define CAM_MAX_W 480
#define CAM_MAX_H 272
static u8 cam_ycbcr[CAM_MAX_W*CAM_MAX_H*2] __attribute__((aligned(64)));

// Double buffered grayscale output, single writer / single reader
static unsigned char cam_gray[2][CAM_OUT_H*CAM_OUT_W];
static volatile int cam_front=0;    // last completed buffer
static volatile int cam_got_frame=0;
static volatile int cam_running=0;

static int cam_started=0;           // usb video started
static volatile int cam_needs_reinit=0; // set on resume from suspend
static SceUID cam_thid=-1;
static unsigned int cam_testpat=0;  // test pattern phase
static PspUsbCamSetupVideoParam cam_params; // kept for reinit after suspend
static PspUsbCamSetupVideoExParam cam_params_ex;
static int cam_use_ex=0; // whether SetupVideoEx succeeded

// The Go!Cam ignores SetupVideo's resolution request and streams its
// native 480x272 preview, whose frames the 160x120 JPEG context then
// rejects (0x80650020). Retail camera games use sceUsbCamSetupVideoEx;
// try that first so the camera actually delivers 160x120.
static int pspcam_setup(void)
{
	int r;

	// NOTE: SetupVideoEx returns success but the camera never starts
	// streaming (LED stays off) - the undocumented fields need values
	// we do not know. Plain SetupVideo streams reliably (at the
	// camera's native 480x272, which the YCbCr decode path handles).
	memset(&cam_params,0,sizeof(cam_params));
	cam_params.size=sizeof(cam_params);
	cam_params.resolution=PSP_USBCAM_RESOLUTION_160_120;
	cam_params.framerate=PSP_USBCAM_FRAMERATE_15_FPS;
	cam_params.wb=PSP_USBCAM_WB_AUTO;
	cam_params.saturation=125;
	cam_params.brightness=128;
	cam_params.contrast=64;
	cam_params.sharpness=0;
	cam_params.effectmode=PSP_USBCAM_EFFECTMODE_NORMAL;
	cam_params.framesize=sizeof(cam_jpegbuf);
	cam_params.evlevel=PSP_USBCAM_EVLEVEL_0_0;
	r=sceUsbCamSetupVideo(&cam_params,cam_workarea,sizeof(cam_workarea));
	camtrace("cam setup",r);
	cam_settle();
	if (r>=0){
		cam_use_ex=0;
		return 0;
	}

	memset(&cam_params_ex,0,sizeof(cam_params_ex));
	cam_params_ex.size=sizeof(cam_params_ex);
	cam_params_ex.unk=9; // per pspsdk: "set it to 9 at the moment"
	cam_params_ex.resolution=PSP_USBCAM_RESOLUTION_EX_160_120;
	cam_params_ex.framerate=PSP_USBCAM_FRAMERATE_15_FPS;
	cam_params_ex.wb=PSP_USBCAM_WB_AUTO;
	cam_params_ex.saturation=125;
	cam_params_ex.brightness=128;
	cam_params_ex.contrast=64;
	cam_params_ex.sharpness=0;
	cam_params_ex.effectmode=PSP_USBCAM_EFFECTMODE_NORMAL;
	cam_params_ex.framesize=sizeof(cam_jpegbuf);
	cam_params_ex.evlevel=PSP_USBCAM_EVLEVEL_0_0;
	r=sceUsbCamSetupVideoEx(&cam_params_ex,cam_workarea,sizeof(cam_workarea));
	camtrace("cam setupex",r);
	cam_settle();
	if (r>=0){
		cam_use_ex=1;
		return 0;
	}
	return -1;
}

// Bring the camera back after a suspend/resume cycle (USB loses all
// state). Runs on the capture thread.
static int pspcam_reactivate(void)
{
	int i;

	sceUsbCamStopVideo();
	cam_settle();
	sceUsbDeactivate(PSP_USBCAM_PID);
	sceKernelDelayThread(300*1000);

	if (sceUsbActivate(PSP_USBCAM_PID)<0)
		return -1;
	cam_settle();
	for (i=0;i<60;i++){
		if (sceUsbGetState()&PSP_USB_CONNECTION_ESTABLISHED)
			break;
		sceKernelDelayThread(50*1000);
	}
	if (!(sceUsbGetState()&PSP_USB_CONNECTION_ESTABLISHED))
		return -1;
	cam_settle();
	if (cam_use_ex){
		if (sceUsbCamSetupVideoEx(&cam_params_ex,cam_workarea,sizeof(cam_workarea))<0)
			return -1;
	}
	else{
		if (sceUsbCamSetupVideo(&cam_params,cam_workarea,sizeof(cam_workarea))<0)
			return -1;
	}
	cam_settle();
	if (sceUsbCamStartVideo()<0)
		return -1;
	return 0;
}

static int pspcam_thread(SceSize args, void *argp)
{
	int size,i,x,y,fails=0;
	unsigned char *dst;

	while (cam_running){
		if (cam_needs_reinit){
			cam_needs_reinit=0;
			if (pspcam_reactivate()<0){
				// camera gone (unplugged during sleep?) - show the
				// test pattern and retry every few seconds
				cam_got_frame=0;
				sceKernelDelayThread(3*1000*1000);
				if (cam_running)
					cam_needs_reinit=1;
				continue;
			}
			fails=0;
		}

		size=sceUsbCamReadVideoFrameBlocking(cam_jpegbuf,sizeof(cam_jpegbuf));
#if CAMTRACE
		{
			static int traced_read=0;
			if (traced_read<5){
				char lbl[32];
				traced_read++;
				sprintf(lbl,"read %d",traced_read);
				camtrace(lbl,size);
			}
		}
#endif
		if (size<=0){
			// persistent errors mean the driver lost its state
			// (suspend/resume) - reactivate
			if (++fails>=10)
				cam_needs_reinit=1;
			sceKernelDelayThread(100*1000);
			continue;
		}
		fails=0;
		{
			int fw,fh,info=0;
			int need=sceJpegGetOutputInfo(cam_jpegbuf,size,&info,0);
#if CAMTRACE
			{
				static int traced_info=0;
				if (traced_info<2){
					traced_info++;
					camtrace("outinfo",need);
				}
			}
#endif
			if (need<=0||need>(int)sizeof(cam_ycbcr))
				continue;
			{
				int dec=sceJpegDecodeMJpegYCbCr(cam_jpegbuf,size,cam_ycbcr,need,0);
#if CAMTRACE
				{
					static int traced_dec=0;
					if (traced_dec<3){
						char lbl[32];
						traced_dec++;
						sprintf(lbl,"decode %d",traced_dec);
						camtrace(lbl,dec);
					}
				}
#endif
				if (dec<=0)
					continue;
				fw=(dec>>16)&0xffff;
				fh=dec&0xffff;
			}
			if (fw<16||fh<16||fw>CAM_MAX_W||fh>CAM_MAX_H)
				continue;

			// Y plane (whatever size arrived) -> 128x120: crop the widest
			// centered region with the sensor's aspect, nearest sample.
			// The Go!Cam lens swivels: when it faces away from the user
			// the sensor is physically rotated 180 degrees, so rotate the
			// image back (this is what sceUsbCamGetLensDirection is for).
			dst=cam_gray[cam_front^1];
#if CAMTRACE==0
			{
				// one-shot: report the true frame size via the message
				// overlay (diagnosis without the full trace build)
				static int dims_shown=0;
				if (!dims_shown){
					char m[48];
					dims_shown=1;
					sprintf(m,"GBCam %dx%d",fw,fh);
					renderer_set_msg(m);
				}
			}
#endif
			{
				// JPEG frames are padded to 16-pixel MCU blocks: the
				// requested 160x120 arrives as 160x128 with 8 rows of
				// garbage at the bottom. Exclude the padding, then crop
				// the centered 128:120 region - for 160x120 content that
				// is an exact 1:1 pixel mapping onto the sensor.
				int content_h=fh;
				int crop_w,x0,flip;
				if (fh==128)
					content_h=120;
				crop_w=(content_h*CAM_OUT_W)/CAM_OUT_H;
				if (crop_w>fw)
					crop_w=fw;
				x0=(fw-crop_w)/2;
				// direction is nonzero with the lens facing the user
				// (selfie), zero when swiveled away - flip when away
				flip=(sceUsbCamGetLensDirection()==0);
				i=0;
				for (y=0;y<CAM_OUT_H;y++){
					int sy=(y*content_h)/CAM_OUT_H;
					const u8 *src;
					if (flip)
						sy=content_h-1-sy;
					src=&cam_ycbcr[sy*fw];
					for (x=0;x<CAM_OUT_W;x++){
						int sx=x0+(x*crop_w)/CAM_OUT_W;
						if (flip)
							sx=fw-1-sx;
						dst[i++]=src[sx];
					}
				}
			}
		}
		cam_front^=1;
		cam_got_frame=1;
	}
	return 0;
}

int pspcam_init(void)
{
	int i;

	if (cam_started)
		return 0;

	int r;
	static int cam_modules_loaded=0;

	if (!cam_modules_loaded){
		r=sceUtilityLoadUsbModule(PSP_USB_MODULE_ACC);
		camtrace("usbmod acc",r);
		cam_settle();
		if (r<0)
			return -1;
		r=sceUtilityLoadUsbModule(PSP_USB_MODULE_CAM);
		camtrace("usbmod cam",r);
		cam_settle();
		if (r<0)
			return -1;
		r=sceUtilityLoadAvModule(PSP_AV_MODULE_AVCODEC);
		camtrace("avmod avcodec",r);
		cam_settle();
		if (r<0)
			return -1; // sceJpeg stubs would be unresolved - do not touch them
		cam_modules_loaded=1;
	}

	r=sceUsbStart(PSP_USBBUS_DRIVERNAME,0,0);
	camtrace("usbstart bus",r);
	cam_settle();
	r=sceUsbStart(PSP_USBACC_DRIVERNAME,0,0);
	camtrace("usbstart acc",r);
	cam_settle();
	r=sceUsbStart(PSP_USBCAM_DRIVERNAME,0,0);
	camtrace("usbstart cam",r);
	cam_settle();
	r=sceUsbStart(PSP_USBCAMMIC_DRIVERNAME,0,0);
	camtrace("usbstart cammic",r);
	cam_settle();
	r=sceUsbActivate(PSP_USBCAM_PID);
	camtrace("usbactivate",r);
	cam_settle();
	if (r<0)
		return -2;

	// wait up to ~3s for the camera to be attached
	for (i=0;i<60;i++){
		if (sceUsbGetState()&PSP_USB_CONNECTION_ESTABLISHED)
			break;
		sceKernelDelayThread(50*1000);
	}
	r=sceUsbGetState();
	camtrace("usbstate",r);
	cam_settle();
	if (!(r&PSP_USB_CONNECTION_ESTABLISHED)){
		sceUsbDeactivate(PSP_USBCAM_PID);
		return -3;
	}

	r=sceJpegInitMJpeg();
	camtrace("jpeg init",r);
	cam_settle();
	if (r<0)
		return -4;
	r=sceJpegCreateMJpeg(CAM_JPEG_W,CAM_JPEG_H);
	camtrace("jpeg create",r);
	cam_settle();
	if (r<0)
		return -4;

	if (pspcam_setup()<0)
		return -5;
	r=sceUsbCamStartVideo();
	camtrace("cam start",r);
	cam_settle();
	if (r<0)
		return -6;

	cam_needs_reinit=0;
	cam_running=1;
	cam_thid=sceKernelCreateThread("gbcam_thread",pspcam_thread,0x30,0x8000,0,0);
	if (cam_thid<0){
		sceUsbCamStopVideo();
		cam_running=0;
		return -7;
	}
	sceKernelStartThread(cam_thid,0,0);
	camtrace("thread ok",0);

	cam_started=1;
	return 0;
}

void pspcam_term(void)
{
	if (!cam_started)
		return;
	cam_running=0;
	sceUsbCamStopVideo(); // unblocks sceUsbCamReadVideoFrameBlocking
	if (cam_thid>=0){
		sceKernelWaitThreadEnd(cam_thid,NULL);
		sceKernelDeleteThread(cam_thid);
		cam_thid=-1;
	}
	sceJpegDeleteMJpeg();
	sceJpegFinishMJpeg();
	sceUsbDeactivate(PSP_USBCAM_PID);
	cam_started=0;
	cam_got_frame=0;
}

int pspcam_active(void)
{
	return cam_started&&cam_got_frame;
}

// Called from the power callback when the PSP wakes from suspend.
// USB state is gone; flag the capture thread and kick it out of a
// blocking read so it reactivates the camera.
void pspcam_on_resume(void)
{
	if (!cam_started)
		return;
	cam_needs_reinit=1;
	sceUsbCamStopVideo(); // unblocks sceUsbCamReadVideoFrameBlocking
}

void pspcam_get_frame(unsigned char *dst)
{
	if (cam_started&&cam_got_frame){
		memcpy(dst,(const void*)cam_gray[cam_front],CAM_OUT_W*CAM_OUT_H);
		return;
	}

	// No camera : moving grayscale test pattern
	{
		int x,y,i=0;

		cam_testpat+=4;
		for (y=0;y<CAM_OUT_H;y++)
			for (x=0;x<CAM_OUT_W;x++)
				dst[i++]=(unsigned char)((x*2+((y*2+cam_testpat)&0xff))>>1);
	}
}
