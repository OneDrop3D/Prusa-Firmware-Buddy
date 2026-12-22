#pragma once
// Ce que ffconf.h et usb_ahead_od3d.cpp demandent à FreeRTOS : la tâche courante est choisie par le test
#include <stddef.h>
#define portMAX_DELAY 0xffffffffu
typedef void *osSemaphoreId;
typedef void *TaskHandle_t;
#ifdef __cplusplus
extern "C" {
#endif
TaskHandle_t xTaskGetCurrentTaskHandle(void);
size_t xPortGetFreeHeapSize(void);
#ifdef __cplusplus
}
#endif
