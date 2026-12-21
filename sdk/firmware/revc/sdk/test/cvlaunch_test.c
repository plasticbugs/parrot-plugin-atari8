// cvlaunch_test.c -- cvlaunch.h's blocks on the Mac (test/run.sh): a launch
// sealed and checked, a return with a note, and (api 3, firmware 1.26) a
// return that asks the menu to start a game: what a menu of each age makes
// of it, the paths it refuses, and that every field older firmware and
// plugins read is where it was.
#include <stdio.h>
#include <string.h>

#define CVL_BLOCK (&blk)
#include "cvlaunch.h"

static cvl_t blk;
static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

// what a menu at launch writes (sdplayer.c's launch_write), api as given
static void launch(uint32_t api) {
    memset(&blk, 0, sizeof blk);
    blk.magic = CVL_LAUNCH;
    blk.api = api;
    blk.seq = 1234;
    strcpy(blk.plugin, "parrotcart.lobby");
    blk.back = CVL_BACK_GROUP;
    blk.back_row = 3;
    blk.back_index = 3;
    strcpy(blk.back_dir, "/PLUGINS");
    cvl_seal(&blk);
}

int main(void) {
    // a launch, and a plain return
    launch(CVL_API);
    CHECK(cvl_ok(&blk) && blk.magic == CVL_LAUNCH && cvl_menu_starts(&blk) && !cvl_start_path(&blk));
    cvl_return(&blk, "Bye");
    CHECK(cvl_ok(&blk) && blk.magic == CVL_RETURN && blk.ret == CVL_R_BACK && !strcmp(blk.note, "Bye"));
    CHECK(!cvl_start_path(&blk));

    // a return that starts a game: path, the menu's place kept, the note for a failure
    launch(CVL_API);
    CHECK(cvl_return_start(&blk, "/FujiNet/ColecoVision/fujiblst.col", "Couldn't start FujiBlast"));
    CHECK(cvl_ok(&blk) && blk.magic == CVL_RETURN && blk.ret == CVL_R_START);
    CHECK(cvl_start_path(&blk) && !strcmp(cvl_start_path(&blk), "/FujiNet/ColecoVision/fujiblst.col"));
    CHECK(blk.back == CVL_BACK_GROUP && blk.back_index == 3 && !strcmp(blk.back_dir, "/PLUGINS") && blk.seq == 1234);
    CHECK(!strcmp(blk.note, "Couldn't start FujiBlast") && !blk.file_clus && !blk.file_size);
    // a later plain return clears it
    cvl_return(&blk, NULL);
    CHECK(cvl_ok(&blk) && !cvl_start_path(&blk) && !blk.note[0]);

    // paths it won't take: the block is left as it was
    launch(CVL_API);
    cvl_t before = blk;
    char long_path[300];
    memset(long_path, 'a', sizeof long_path);
    long_path[0] = '/';
    long_path[256] = 0;                     // 256 bytes: no room for its 0
    CHECK(!cvl_return_start(&blk, long_path, NULL));
    long_path[255] = 0;                     // 255: fits
    CHECK(!cvl_return_start(&blk, NULL, NULL) && !cvl_return_start(&blk, "", NULL) && !cvl_return_start(&blk, "/", NULL));
    CHECK(!cvl_return_start(&blk, "FujiNet/x.col", NULL) && !cvl_return_start(&blk, "/FujiNet/", NULL));
    CHECK(!memcmp(&blk, &before, sizeof blk));
    CHECK(cvl_return_start(&blk, long_path, NULL) && strlen(cvl_start_path(&blk)) == 255);
    // a long note is cut to 32
    launch(CVL_API);
    CHECK(cvl_return_start(&blk, "/a.col", "0123456789012345678901234567890123456789") && strlen(blk.note) == 32);

    // a block spoilt after sealing: not believed
    blk.path[1] ^= 1;
    CHECK(!cvl_ok(&blk) && !cvl_start_path(&blk));

    // an older menu (api 2): the plugin can tell, and what it would do with
    // such a return is go back (it doesn't read ret; the CRC and size check out)
    launch(2);
    CHECK(!cvl_menu_starts(&blk));
    CHECK(cvl_return_start(&blk, "/FujiNet/ColecoVision/mule.col", "Update the cart's firmware"));
    CHECK(cvl_ok(&blk) && blk.size == 624 && blk.back == CVL_BACK_GROUP);
    // an older plugin's return (it leaves ret as the menu wrote it: 0): back, never a start
    launch(CVL_API);
    blk.magic = CVL_RETURN;
    cvl_seal(&blk);
    CHECK(cvl_ok(&blk) && !cvl_start_path(&blk));
    // a menu from before 1.18 left flags and the padding 0, so ret is 0 there too
    CHECK(offsetof(cvl_t, ret) == 614 && offsetof(cvl_t, pad) == 615);

    // leaving (cvkernel.c, cvframes.c): a game to start is kept only with the console parked
    launch(CVL_API);
    cvl_leave(&blk, "Bye", true);           // a plain launch block: a return with the note
    CHECK(cvl_ok(&blk) && blk.magic == CVL_RETURN && blk.ret == CVL_R_BACK && !strcmp(blk.note, "Bye"));
    launch(CVL_API);
    CHECK(cvl_return_start(&blk, "/FujiNet/ColecoVision/barrage.col", "Couldn't start it"));
    cvl_t kept = blk;
    cvl_leave(&blk, "Couldn't start it", true);   // parked: as it was
    CHECK(!memcmp(&blk, &kept, sizeof blk) && cvl_start_path(&blk));
    cvl_leave(&blk, "Couldn't start it", false);  // the console off on the way: a plain return
    CHECK(cvl_ok(&blk) && blk.ret == CVL_R_BACK && !cvl_start_path(&blk) && !strcmp(blk.note, "Couldn't start it"));
    CHECK(blk.back == CVL_BACK_GROUP && blk.back_index == 3);   // (the menu's place kept)
    memset(&blk, 0, sizeof blk);
    cvl_leave(&blk, "x", true);             // no block (not started by the menu): nothing written
    CHECK(!blk.magic);

    printf("cvlaunch_test: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
