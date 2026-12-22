#ifndef SIO_H_
#define SIO_H_

#include "config.h"

#include <stdio.h> /* FILENAME_MAX */

#include "atari.h"

#define SIO_MAX_DRIVES 8

typedef enum SIO_tagUnitStatus {
	SIO_OFF,
	SIO_NO_DISK,
	SIO_READ_ONLY,
	SIO_READ_WRITE
} SIO_UnitStatus;

extern char SIO_status[256];
extern SIO_UnitStatus SIO_drive_status[SIO_MAX_DRIVES];

#ifdef A8_FUJINET
/* Parrot Cart: the FujiNet's devices ($70-$78), the platform's (src/a8fuji.c).
   A8_FujiSIOV: a call through the SIO patch, its DCB at $300; < 0 while it
   works (sio.c calls again a line later), then 'C', 'E', 'N' or 0 (timeout).
   The serial port's: A8_FujiAccept ('A' or 'N'; dir 0, 0x40 to the
   computer, 0x80 from it; len, the data frame's bytes), A8_FujiStart (with
   the computer's data frame, if the command has one), A8_FujiResult (0
   while it works; then 'C' or 'E', and the data, *len bytes, of a read). */
int A8_FujiSIOV(int device, int command);
int A8_FujiAccept(int device, int command, int aux1, int aux2, int *dir, int *len);
void A8_FujiStart(UBYTE const *data, int len);
int A8_FujiResult(UBYTE *data, int max, int *len);
/* A8_FujiBoot: D1's status or first sector is asked for (a boot) */
void A8_FujiBoot(void);
int SIO_A8_Hold(void);
/* The FujiNet's netstream: A8_FujiStreamOn while the serial port is the
   stream's (the stream on, and the motor line). A8_FujiMotor (pia.c: the
   motor line on or off), A8_FujiCommandFrame (a command frame: the command
   line, or a call through the SIO patch), A8_FujiStreamOut (a byte written
   to SEROUT), A8_FujiStreamWaiting (a byte for SERIN) and A8_FujiStreamIn
   (it, or -1: none) */
extern int A8_FujiStreamOn;
void A8_FujiMotor(int on);
void A8_FujiCommandFrame(void);
void A8_FujiStreamOut(UBYTE byte);
int A8_FujiStreamWaiting(void);
int A8_FujiStreamIn(void);
#endif
extern char SIO_filename[SIO_MAX_DRIVES][FILENAME_MAX];

#define SIO_LAST_READ 0
#define SIO_LAST_WRITE 1
extern int SIO_last_op;
extern int SIO_last_op_time;
extern unsigned SIO_op_count;   /* Pico2Atari8: disk operations so far */
extern int SIO_last_drive; /* 1 .. 8 */
extern int SIO_last_sector;

int SIO_Mount(int diskno, const char *filename, int b_open_readonly);
void SIO_Dismount(int diskno);
void SIO_DisableDrive(int diskno);
int SIO_RotateDisks(void);
void SIO_Handler(void);

UBYTE SIO_ChkSum(const UBYTE *buffer, int length);
void SIO_SwitchCommandFrame(int onoff);
#ifdef NETSIO
void NetSIO_PutByte(int byte);
#endif /* NETSIO */
void SIO_PutByte(int byte);
int SIO_GetByte(void);
int SIO_Initialise(int *argc, char *argv[]);
void SIO_Exit(void);

/* Some defines about the serial I/O timing. Currently fixed! */
#define SIO_XMTDONE_INTERVAL  15
#define SIO_SERIN_INTERVAL     8
#define SIO_SEROUT_INTERVAL    8
#define SIO_ACK_INTERVAL      36

/* These functions are also used by the 1450XLD Parallel disk device */
extern int SIO_format_sectorcount[SIO_MAX_DRIVES];
extern int SIO_format_sectorsize[SIO_MAX_DRIVES];
int SIO_ReadStatusBlock(int unit, UBYTE *buffer);
int SIO_FormatDisk(int unit, UBYTE *buffer, int sectsize, int sectcount);
void SIO_SizeOfSector(UBYTE unit, int sector, int *sz, ULONG *ofs);
int SIO_ReadSector(int unit, int sector, UBYTE *buffer);
int SIO_DriveStatus(int unit, UBYTE *buffer);
int SIO_WriteStatusBlock(int unit, const UBYTE *buffer);
int SIO_WriteSector(int unit, int sector, const UBYTE *buffer);
void SIO_StateSave(void);
void SIO_StateRead(void);

#endif	/* SIO_H_ */
