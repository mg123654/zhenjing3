#ifndef APP_PARSER_H
#define APP_PARSER_H
#include "message.h"

/* 0 时收发均省略 CRC 字节，1 时在帧尾前添加 CRC-8/ATM。 */
#ifndef PARSER_CRC_ENABLE
#define PARSER_CRC_ENABLE 0
#endif

bool parser_start(void);
bool parser_pack(const cmd_msg_t *msg, tx_msg_t *tx);
#endif
