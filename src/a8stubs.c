// SPDX-License-Identifier: GPL-3.0-only
// a8stubs.c: the parts of atari800 the plugin doesn't build. From
// Pico2Atari8's a8_stubs.c (alijani1/Pico2Atari8, GPL-3.0).
//
// The H:/P:/R: host devices (devices.c: there's no host file system or
// printer), the monitor, saved states and the acid-test harness.
#include "config.h"
#include <stdio.h>
#include "atari.h"
#include "devices.h"
#include "monitor.h"
#include "statesav.h"
#include "acidtest.h"

int Devices_enable_h_patch = FALSE;
int Devices_enable_p_patch = FALSE;
int Devices_enable_r_patch = FALSE;
int Devices_enable_b_patch = FALSE;
char Devices_atari_h_dir[4][FILENAME_MAX];
int Devices_h_read_only = TRUE;
char Devices_h_exe_path[FILENAME_MAX];
char Devices_h_device_name = 'H';
char Devices_h_current_dir[4][FILENAME_MAX];
char Devices_print_command[256];

int Devices_Initialise(int *argc, char *argv[]) { (void)argc; (void)argv; return TRUE; }
void Devices_Exit(void) {}
int Devices_PatchOS(void) { return FALSE; }
void Devices_Frame(void) {}
void Devices_UpdatePatches(void) {}
int Devices_SetPrintCommand(const char *command) { (void)command; return FALSE; }

void MONITOR_Exit(void) {}

int StateSav_ReadAtariState(const char *filename, const char *mode) {
    (void)filename;
    (void)mode;
    return FALSE;
}

int ACIDTEST_enabled = FALSE;
void ACIDTEST_Init(const char *filename) { (void)filename; }
void ACIDTEST_Frame(void) {}

// Saved states: never made or read here. The cart's build drops the chips'
// state functions that call these (nothing calls them); the Mac's linker
// keeps them, so they need something to call.
void StateSav_SaveUBYTE(const UBYTE *data, int num) { (void)data; (void)num; }
void StateSav_SaveUWORD(const UWORD *data, int num) { (void)data; (void)num; }
void StateSav_SaveINT(const int *data, int num) { (void)data; (void)num; }
void StateSav_SaveFNAME(const char *filename) { (void)filename; }
void StateSav_ReadUBYTE(UBYTE *data, int num) { (void)data; (void)num; }
void StateSav_ReadUWORD(UWORD *data, int num) { (void)data; (void)num; }
void StateSav_ReadINT(int *data, int num) { (void)data; (void)num; }
void StateSav_ReadFNAME(char *filename) { (void)filename; }
