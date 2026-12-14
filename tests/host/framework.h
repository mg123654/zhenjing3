/* Host-only FreeRTOS task creation stub. */
#include <stddef.h>
#include "../../framework/component/cmd/cmd.h"
typedef void (*TaskHandle_t)(void *);
#define pdPASS 1
int xTaskCreate(TaskHandle_t entry, const char *name, unsigned depth,
                void *arg, unsigned priority, TaskHandle_t *handle);
