#pragma once
#include <cmsis_os.h>
typedef void *TaskHandle_t;
TaskHandle_t xTaskGetCurrentTaskHandle();
#ifdef __cplusplus
extern "C"
#endif
size_t xPortGetFreeHeapSize(void);
