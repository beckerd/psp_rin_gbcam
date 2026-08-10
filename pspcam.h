//---------------------------------------------
// Go!Cam (Chotto Shot) capture for GB Camera emulation

#ifndef PSPCAM_H
#define PSPCAM_H

// Starts USB camera + background capture thread.
// Returns 0 on success, <0 on error (no camera attached, missing
// modules, ...). Safe to call more than once.
int pspcam_init(void);

// Stops capturing and deactivates the USB camera.
void pspcam_term(void);

// Call when the PSP resumes from suspend - reactivates the camera
// (USB state does not survive sleep). Cheap no-op when the camera was
// never started.
void pspcam_on_resume(void);

// 1 when the camera delivered at least one frame.
int pspcam_active(void);

// Fills dst with a 128x120 8bit grayscale image (row major). When no
// camera is available a test pattern is generated so the ROM keeps
// working.
void pspcam_get_frame(unsigned char *dst);

#endif
