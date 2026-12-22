#pragma once
// Un seul fil : verrous et tâches ne font rien, une demande à la clé est servie sur place (hote.cpp)
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
typedef void *osSemaphoreId;
typedef void *osThreadId;
typedef void *QueueHandle_t;
typedef void *SemaphoreHandle_t;
typedef void *TimerHandle_t;
typedef int BaseType_t;
typedef struct {
    int x;
} StaticQueue_t;
#define pdPASS                                     1
#define pdTRUE                                     1
#define portMAX_DELAY                              0xffffffffu
#define portTICK_PERIOD_MS                         1
#define configASSERT(x)                            (void)(x)
#define xSemaphoreCreateMutex()                    ((void *)1)
#define vSemaphoreDelete(s)                        (void)(s)
#define xSemaphoreTake(s, t) ((void)(s), banc_verrou(1)) // un verrou repris sans avoir été rendu : la carte se figerait
#define xSemaphoreGive(s) ((void)(s), banc_verrou(0))
#define xQueueCreateStatic(n, size, area, q)       ((void)(area), (void *)(q))
#define osThreadCCMDef(name, fn, prio, inst, size) [[maybe_unused]] void (*os_##name)(void const *) = fn
#define osThread(name)                             0
#define osThreadCreate(d, a)                       nullptr
#define TASK_PRIORITY_USB_MSC_WORKER_HIGH          0
#ifdef __cplusplus
extern "C" {
#endif
int banc_verrou(int prendre);
BaseType_t xQueueSend(QueueHandle_t queue, const void *item, uint32_t ticks);
BaseType_t xQueueReceive(QueueHandle_t queue, void *item, uint32_t ticks);
#ifdef __cplusplus
}
#endif
