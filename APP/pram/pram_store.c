#include "pram_store.h"
#include "framework.h"
#include <string.h>

#define SECTOR_BYTES (128U * 1024U)
static struct fdb_kvdb db;

bool pram_store_ready(void)
{
    return db.parent.init_ok;
}

bool pram_store_read(const char *key, void *data, size_t len)
{
    if (!pram_store_ready() || !key || !data || !len) return false;
    struct fdb_blob blob;
    struct fdb_kv kv;
    if (!fdb_kv_get_obj(&db, key, &kv) || !kv.crc_is_ok ||
        kv.status != FDB_KV_WRITE || kv.value_len != len) return false;
    fdb_kv_to_blob(&kv, fdb_blob_make(&blob, data, len));
    return fdb_blob_read(&db.parent, &blob) == len;
}

bool pram_store_write(const char *key, const void *data, size_t len)
{
    if (!pram_store_ready() || !key || !data || !len) return false;
    struct fdb_blob blob;
    return fdb_kv_set_blob(&db, key, fdb_blob_make(&blob, data, len)) == FDB_NO_ERR;
}

/* 只允许空白分区或已有 FlashDB 2.2 (8 bit 写粒度) 的分区自动修复扇区。 */
static bool known_partition(const struct fal_partition *part)
{
    if (!part || part->offset != 2 * SECTOR_BYTES || part->len != 2 * SECTOR_BYTES)
        return false;
    uint32_t words[32];
    for (unsigned i = 0; i < part->len; i += SECTOR_BYTES) {
        if (fal_partition_read(part, i, (uint8_t *)words, 12) != 12) return false;
        if (words[2] == 0x30424446U) return true; /* FDB0 */
    }
    for (unsigned i = 0; i < part->len; i += sizeof(words)) {
        if (fal_partition_read(part, i, (uint8_t *)words, sizeof(words)) != sizeof(words))
            return false;
        for (unsigned j = 0; j < 32; ++j) if (words[j] != UINT32_MAX) return false;
    }
    return true;
}

bool pram_store_init(void)
{
    memset(&db, 0, sizeof(db));
    if (fal_init() <= 0 || !known_partition(fal_partition_find("fdb"))) return false;
    uint32_t sector = SECTOR_BYTES;
    fdb_kvdb_control(&db, FDB_KVDB_CTRL_SET_SEC_SIZE, &sector);
    return fdb_kvdb_init(&db, "app", "fdb", NULL, NULL) == FDB_NO_ERR;
}
