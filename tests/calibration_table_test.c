/* Real FAL + FlashDB, only replace the on-chip flash and RTOS. */
#include "framework.h"
#include "calibration_table.h"
#include "calibration_update.h"
#include <string.h>
#include <assert.h>
#include <setjmp.h>

#define SECTOR (128U * 1024U)
static uint8_t flash[4 * SECTOR];
static int erases, cut = -1;
static jmp_buf reset;
static uint8_t snapshot[sizeof(flash)];
static bool idle = true;
bool message_motion_idle(void) { return idle; }
bool app_dma_stable(void) { return true; }

static int read_mem(long off, uint8_t *buf, size_t size)
{
    assert(off >= 2 * SECTOR && off + size <= sizeof(flash));
    memcpy(buf, flash + off, size);
    return size;
}
static int write_mem(long off, const uint8_t *buf, size_t size)
{
    assert(off >= 2 * SECTOR && off + size <= sizeof(flash));
    for (size_t i = 0; i < size; ++i) {
        if (cut == 0) longjmp(reset, 1);
        if (cut > 0) --cut;
        assert((flash[off+i] & buf[i]) == buf[i]);
        flash[off+i] = buf[i];
    }
    return size;
}
static int erase_mem(long off, size_t size)
{
    assert((off == 2 * SECTOR || off == 3 * SECTOR) && size == SECTOR);
    memset(flash + off, 255, size);
    ++erases;
    return size;
}
const struct fal_flash_dev onchip_flash = {
    "onchip", 0x08000000, sizeof(flash), 16384, {NULL,read_mem,write_mem,erase_mem}, 8
};

static calibration_config_t config;
static calibration_delta_t table[CAL_POINTS];
static uint32_t id;
static calibration_progress_t p;
static void send_to(unsigned limit)
{
    while (p.next < limit) {
        unsigned count = CAL_POINTS - p.next;
        if (count > CAL_BATCH) count = CAL_BATCH;
        assert(calibration_table_write(id, p.next, (uint8_t *)&table[p.next], count, &p) == CAL_OK);
    }
}

static void check_interrupted_checkpoint(void)
{
    /* Interrupt both the data block and the change of the progress key. */
    static const int cuts[] = {5, 122, 862, 870, 885, 902, 907, 908};
    memcpy(snapshot, flash, sizeof(flash));
    for (volatile unsigned i=0; i<sizeof(cuts)/sizeof(cuts[0]); ++i) {
        memcpy(flash, snapshot, sizeof(flash));
        assert(calibration_table_init(&config) && config.grid[0][0].du == 1);
        assert(calibration_table_begin(id,&p) == CAL_OK && p.next == CAL_BLOCK);
        if (!setjmp(reset)) {
            cut = cuts[i];
            send_to(2 * CAL_BLOCK);
            assert(0);
        }
        cut = -1;
        assert(calibration_table_init(&config) && config.grid[0][0].du == 1);
        assert(calibration_table_begin(id,&p) == CAL_OK);
        /* The final status byte can commit the new record before the old is deleted. */
        assert(p.next == CAL_BLOCK || (cuts[i] == 908 && p.next == 2 * CAL_BLOCK));
    }
    memcpy(flash, snapshot, sizeof(flash));
}

int main(int argc, char **argv)
{
    (void)argv;
    memset(flash, 255, sizeof(flash));
    flash[2*SECTOR] = 1;
    assert(!calibration_table_init(&config) && !erases);
    flash[2*SECTOR] = 255;
    assert(calibration_table_init(&config) && !config.grid);
    uint8_t in[64] = {0}, out[13];
    if (argc > 1) {
        /* Hex payload bridge for the browser test. */
        char line[140];
        while (fgets(line, sizeof(line), stdin)) {
            unsigned n = 0;
            if (line[0] == 'R') {
                assert(calibration_table_init(&config));
                puts("RESET");
            } else {
                while (n < 64 && sscanf(line + 2*n,"%2hhx",&in[n]) == 1) ++n;
                assert(calibration_update(n,in,out,sizeof(out)) == 13);
                for (unsigned i = 0; i < 13; ++i) printf("%02x",out[i]);
                puts("");
            }
            fflush(stdout);
        }
        return 0;
    }
    assert(calibration_update(8,in,out,13)==13 && out[0]==CAL_PACKET_CRC);
    uint32_t check = fdb_calc_crc32(0,in,4);
    memcpy(in+4,&check,4);
    idle = false;
    assert(calibration_update(8,in,out,13)==13 && out[0]==CAL_BUSY);
    idle = true;
    int first_erases = erases;
    for (int round = 1; round <= 12; ++round) {
        for (unsigned i = 0; i < CAL_POINTS; ++i)
            table[i] = (calibration_delta_t){i+round,-(int)i-round};
        id = fdb_calc_crc32(0,table,sizeof(table));
        assert(calibration_table_begin(id,&p) == CAL_OK && !p.next);
        assert(calibration_table_write(id,13,in,13,&p) == CAL_SEQUENCE);
        assert(calibration_table_write(id+1,0,in,13,&p) == CAL_SEQUENCE);
        assert(calibration_table_write(id,0,in,1,&p) == CAL_LENGTH);
        send_to(CAL_BLOCK + 13);
        assert(p.saved == CAL_BLOCK && p.next == CAL_BLOCK+13);
        if (round == 2) check_interrupted_checkpoint();
        assert(calibration_table_init(&config));
        if (round > 1) assert(config.grid && config.grid[0][0].du == round-1);
        else assert(!config.grid);
        assert(calibration_table_begin(id,&p) == CAL_OK && p.next == CAL_BLOCK);
        send_to(CAL_POINTS);
        assert(p.saved == CAL_POINTS && !memcmp(config.grid,table,sizeof(table)));
        assert(calibration_table_init(&config) && !memcmp(config.grid,table,sizeof(table)));
        assert(calibration_table_begin(id,&p) == CAL_OK && p.next == CAL_POINTS);
        calibration_delta_t delta;
        assert(calibration_table_read(6560,&delta) && delta.dv == -6560-round);
    }
    assert(erases > first_erases);
    ++id;
    assert(calibration_table_begin(id,&p)==CAL_OK);
    send_to(6552);
    assert(calibration_table_write(id,6552,(uint8_t *)&table[6552],9,&p)==CAL_TABLE_CRC);
    assert(calibration_table_init(&config) && !memcmp(config.grid,table,sizeof(table)));
    assert(calibration_table_begin(id,&p)==CAL_OK && !p.next);
    puts("PASS FlashDB GC, power cut, resume, version swap and CRC rejection");
}
