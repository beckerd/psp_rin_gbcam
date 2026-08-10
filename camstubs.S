// Weak import stubs for the libraries the Go!Cam support uses.
//
// The pspsdk stub for sceJpeg is declared with flags 0x0009 (no weak
// bit). sceJpeg is exported by the AV module that is only loaded at
// runtime via sceUtilityLoadAvModule, so a non-weak import makes real
// firmware refuse to load the whole module -> black screen at launch
// (PPSSPP resolves any import and hides this). Declare our own stubs
// with the weak bit (0x4009), like the SDK already does for sceUsbCam,
// and declare sceUsb weak as well so RIN still boots and falls back to
// the test pattern if that library is ever unavailable.
//
// pspcam.c only calls any of these after sceUtilityLoad*Module.

	.set noreorder

#include "pspimport.s"

IMPORT_START	"sceJpeg",0x40090000
IMPORT_FUNC	"sceJpeg",0xAC9E70E6,sceJpegInitMJpeg
IMPORT_FUNC	"sceJpeg",0x7D2F3D7F,sceJpegFinishMJpeg
IMPORT_FUNC	"sceJpeg",0x9D47469C,sceJpegCreateMJpeg
IMPORT_FUNC	"sceJpeg",0x48B602B7,sceJpegDeleteMJpeg
IMPORT_FUNC	"sceJpeg",0x04B93CEF,sceJpegDecodeMJpeg
IMPORT_FUNC	"sceJpeg",0x8F2BB012,sceJpegGetOutputInfo
IMPORT_FUNC	"sceJpeg",0x91EED83C,sceJpegDecodeMJpegYCbCr

IMPORT_START	"sceUsb",0x40090000
IMPORT_FUNC	"sceUsb",0xAE5DE6AF,sceUsbStart
IMPORT_FUNC	"sceUsb",0xC2464FA0,sceUsbStop
IMPORT_FUNC	"sceUsb",0x586DB82C,sceUsbActivate
IMPORT_FUNC	"sceUsb",0xC572A9C8,sceUsbDeactivate
IMPORT_FUNC	"sceUsb",0xC21645A4,sceUsbGetState
