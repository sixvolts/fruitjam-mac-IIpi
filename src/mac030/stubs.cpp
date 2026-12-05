// SPDX-License-Identifier: GPL-2.0-or-later
/* Inert stand-ins for the Basilisk II subsystems the Mac IIpi leaves out:
 * SCSI, serial, Ethernet and the clipboard.  The Mac sees no such hardware. */
#include "sysdeps.h"
#include "cpu_emulation.h"
#include "scsi.h"
#include "serial.h"
#include "ether.h"
#include "audio.h"
#include "clip.h"

static const int16 noErr_ = 0, openErr_ = -23;

// CD-ROM: Basilisk's cdrom.cpp with sys_board.cpp

// SCSI
void SCSIInit(void) {}
void SCSIExit(void) {}
int16 SCSIReset(void) { return noErr_; }
int16 SCSIGet(void) { return -1; }
int16 SCSISelect(int) { return -1; }
int16 SCSICmd(int, uint8 *) { return -1; }
int16 SCSIRead(uint32) { return -1; }
int16 SCSIWrite(uint32) { return -1; }
int16 SCSIComplete(uint32, uint32, uint32) { return -1; }
uint16 SCSIStat(void) { return 0; }
int16 SCSIMgrBusy(void) { return 0; }

// Serial
void SerialInit(void) {}
void SerialExit(void) {}
void SerialInterrupt(void) {}
int16 SerialOpen(uint32, uint32, int) { return openErr_; }
int16 SerialPrime(uint32, uint32, int) { return openErr_; }
int16 SerialControl(uint32, uint32, int) { return openErr_; }
int16 SerialStatus(uint32, uint32, int) { return openErr_; }
int16 SerialClose(uint32, uint32, int) { return noErr_; }

// Ethernet
void EtherInit(void) {}
void EtherExit(void) {}
void EtherReset(void) {}
void EtherInterrupt(void) {}
int16 EtherOpen(uint32, uint32) { return openErr_; }
int16 EtherControl(uint32, uint32) { return openErr_; }
void EtherReadPacket(uint32 &, uint32 &, uint32 &len, uint32 &remaining) { len = remaining = 0; }

// Sound: Basilisk's audio.cpp with audio_board.cpp

// Clipboard
void ClipInit(void) {}
void ClipExit(void) {}
void ZeroScrap() {}
void PutScrap(uint32, void *, int32) {}
void GetScrap(void **, uint32, int32) {}
