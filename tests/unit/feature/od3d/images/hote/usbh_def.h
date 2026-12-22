#pragma once
#include "cmsis_os.h"
#include "ff.h"
typedef enum { USBH_OK = 0,
    USBH_BUSY,
    USBH_FAIL } USBH_StatusTypeDef;
typedef struct {
    int class_mutex;
} USBH_HandleTypeDef;
#define USBH_ErrLog(...) (void)0
