/* Host-only FreeRTOS task creation stub. */
#include <stddef.h>
#ifdef TEST_FLASHDB
#include "flashdb.h"
#define vTaskSuspendAll() ((void)0)
#define xTaskResumeAll() ((void)0)
#endif
#include "../../framework/component/cmd/cmd.h"
typedef void (*TaskHandle_t)(void *);
#define pdPASS 1
int xTaskCreate(TaskHandle_t entry, const char *name, unsigned depth,
                void *arg, unsigned priority, TaskHandle_t *handle);
