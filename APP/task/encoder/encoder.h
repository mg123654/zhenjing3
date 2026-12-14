#ifndef APP_ENCODER_H
#define APP_ENCODER_H

#include "message.h"

bool encoder_start(void);
void encode_center(uint32_t out[ENCODE_FRAME_WORDS]);

#endif
