#pragma once
#include "usbh_core.h"
typedef struct {
    struct {
        uint32_t block_nbr;
        uint32_t block_size;
    } capacity;
    struct {
        uint8_t asc;
    } sense;
} MSC_LUNTypeDef;
#define SCSI_ASC_LOGICAL_UNIT_NOT_READY    4
#define SCSI_ASC_MEDIUM_NOT_PRESENT        0x3a
#define SCSI_ASC_NOT_READY_TO_READY_CHANGE 0x28
#define SCSI_ASC_WRITE_PROTECTED           0x27
#ifdef __cplusplus
extern "C" {
#endif
USBH_StatusTypeDef USBH_MSC_Read(USBH_HandleTypeDef *h, uint8_t lun, uint32_t sector, uint8_t *data, uint32_t count);
USBH_StatusTypeDef USBH_MSC_Write(USBH_HandleTypeDef *h, uint8_t lun, uint32_t sector, uint8_t *data, uint32_t count);
USBH_StatusTypeDef USBH_MSC_GetLUNInfo(USBH_HandleTypeDef *h, uint8_t lun, MSC_LUNTypeDef *info);
int USBH_MSC_UnitIsReady(USBH_HandleTypeDef *h, uint8_t lun);
#ifdef __cplusplus
}
#endif
