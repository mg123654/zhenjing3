/* Real FAL + FlashDB, only replace the on-chip flash and RTOS. */
#include "framework.h"
#include "calibration_table.h"
#include "calibration_update.h"
#include <string.h>
#include <assert.h>
#include <setjmp.h>
#include <math.h>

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
static bool boot(void)
{
    bool mounted = pram_init();
    config.params = g_pram;
    return calibration_table_init(&config) && mounted;
}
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
        assert(boot() && config.grid[0][0].du == 1);
        assert(calibration_table_begin(id,&p) == CAL_OK && p.next == CAL_BLOCK);
        if (!setjmp(reset)) {
            cut = cuts[i];
            send_to(2 * CAL_BLOCK);
            assert(0);
        }
        cut = -1;
        assert(boot() && config.grid[0][0].du == 1);
        assert(calibration_table_begin(id,&p) == CAL_OK);
        /* The final status byte can commit the new record before the old is deleted. */
        assert(p.next == CAL_BLOCK || (cuts[i] == 908 && p.next == 2 * CAL_BLOCK));
    }
    memcpy(flash, snapshot, sizeof(flash));
}

static uint8_t set_params(float x, float y, float half)
{
    uint8_t in[17] = {1}, reply[34];
    float values[] = {x, y, half};
    memcpy(in + 1, values, 12);
    uint32_t crc = fdb_calc_crc32(0, in, 13);
    memcpy(in + 13, &crc, 4);
    uint8_t n = pram_write_cmd(sizeof(in), in, reply, sizeof(reply));
    if (n == 1) return reply[0];
    assert(n == 34 && reply[0] == 1 && reply[1] == 1 && !memcmp(reply+2,values,12));
    memcpy(&crc, reply+30, 4);
    assert(crc == fdb_calc_crc32(0,reply,30));
    return 0;
}

static void check_pram(void)
{
    uint8_t reply[34], bad[17] = {1};
    assert(pram_read_cmd(0,NULL,reply,34)==34 && reply[1]==0);
    assert(g_pram->z_ref_mm==1000 && g_pram->angle_max_deg==22);
    assert(pram_write_cmd(16,bad,reply,34)==1 && reply[0]==2);
    assert(pram_write_cmd(17,bad,reply,34)==1 && reply[0]==6);
    assert(set_params(NAN,0,0)==7 && set_params(0,INFINITY,0)==7);
    assert(set_params(0,0,400)==7 && set_params(0,0,-1)==7);
    idle=false;
    assert(set_params(2,3,200)==8 && g_pram->center_x_mm==0);
    idle=true;
    assert(!set_params(2,3,200));
    assert(!set_params(4,-6,250));
    assert(boot() && config.params==g_pram && g_pram->center_x_mm==4);
    memcpy(snapshot,flash,sizeof(flash));
    assert(!set_params(4,-6,250) && !memcmp(flash,snapshot,sizeof(flash)));
    if (!setjmp(reset)) {
        cut=40;
        set_params(5,8,150);
        assert(0);
    }
    cut=-1;
    assert(boot() && g_pram->center_x_mm==4 && g_pram->center_y_mm==-6 &&
           g_pram->work_half_mm==250);
    puts("PASS pram defaults, CRC, range, busy, readback, unchanged write and power cut");
}

int main(int argc, char **argv)
{
    (void)argv;
    memset(flash, 255, sizeof(flash));
    flash[2*SECTOR] = 1;
    assert(!boot() && !erases && set_params(2,3,200)==9);
    flash[2*SECTOR] = 255;
    assert(boot() && !config.grid);
    uint8_t in[64] = {0}, out[34];
    if (argc > 1) {
        /* Hex payload bridge for the browser test. */
        char line[140];
        while (fgets(line, sizeof(line), stdin)) {
            unsigned n = 0;
            if (line[0] == 'R') {
                assert(boot());
                puts("RESET");
            } else {
                int read = line[0]=='P', write = line[0]=='W';
                char *payload = line + (read || write);
                while (n < 64 && sscanf(payload + 2*n,"%2hhx",&in[n]) == 1) ++n;
                unsigned len = read ? pram_read_cmd(n,in,out,sizeof(out)) :
                               write ? pram_write_cmd(n,in,out,sizeof(out)) :
                                       calibration_update(n,in,out,sizeof(out));
                for (unsigned i = 0; i < len; ++i) printf("%02x",out[i]);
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
    check_pram();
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
        assert(boot());
        if (round > 1) assert(config.grid && config.grid[0][0].du == round-1);
        else assert(!config.grid);
        assert(calibration_table_begin(id,&p) == CAL_OK && p.next == CAL_BLOCK);
        send_to(CAL_POINTS);
        assert(p.saved == CAL_POINTS && !memcmp(config.grid,table,sizeof(table)));
        assert(boot() && !memcmp(config.grid,table,sizeof(table)));
        assert(g_pram->center_x_mm==4 && g_pram->work_half_mm==250);
        assert(calibration_table_begin(id,&p) == CAL_OK && p.next == CAL_POINTS);
        calibration_delta_t delta;
        assert(calibration_table_read(6560,&delta) && delta.dv == -6560-round);
    }
    assert(erases > first_erases);
    assert(!set_params(10,-10,0));
    assert(boot() && !memcmp(config.grid,table,sizeof(table)) && g_pram->center_x_mm==10);
    ++id;
    assert(calibration_table_begin(id,&p)==CAL_OK);
    send_to(6552);
    assert(calibration_table_write(id,6552,(uint8_t *)&table[6552],9,&p)==CAL_TABLE_CRC);
    assert(boot() && !memcmp(config.grid,table,sizeof(table)));
    assert(calibration_table_begin(id,&p)==CAL_OK && !p.next);
    puts("PASS FlashDB GC, power cut, resume, version swap and CRC rejection");
}
