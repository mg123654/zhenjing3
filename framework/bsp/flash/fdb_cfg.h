#ifndef _FDB_CFG_H_
#define _FDB_CFG_H_

/* FlashDB 用户配置（对应官方 inc/fdb_cfg_template.h）。
 * 本工程只用到 KVDB + FAL 模式，TSDB 和文件模式不开。 */

/* 启用 KV 数据库 */
#define FDB_USING_KVDB

/* 启用 FAL 存储模式（底层走 FAL 的 fal_partition_read/write/erase） */
#define FDB_USING_FAL_MODE

#ifdef FDB_USING_FAL_MODE
/* flash 写入粒度，单位 bit。STM32F4 支持按字节编程 → 8 */
#define FDB_WRITE_GRAN                8
#endif

/* 不用时序数据库 */
/* #define FDB_USING_TSDB */

/* 不用文件模式（依赖 POSIX，裸机无） */
/* #define FDB_USING_FILE_LIBC_MODE */
/* #define FDB_USING_FILE_POSIX_MODE */

/* STM32 小端，不定义 FDB_BIG_ENDIAN */

/* USART1 保留给二进制帧。缓存覆盖两组 32 个块及其清单。 */
#define FDB_PRINT(...) ((void)0)
#define FDB_KV_CACHE_TABLE_SIZE 80

#endif /* _FDB_CFG_H_ */