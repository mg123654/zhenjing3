#ifndef APP_PRAM_STORE_H
#define APP_PRAM_STORE_H
#include <stdbool.h>
#include <stddef.h>

/* 参数和校正表共用同一 KVDB。启动时挂载，运行期仅由命令任务访问。 */
bool pram_store_init(void);
bool pram_store_ready(void);
bool pram_store_read(const char *key, void *data, size_t len);
bool pram_store_write(const char *key, const void *data, size_t len);
#endif
