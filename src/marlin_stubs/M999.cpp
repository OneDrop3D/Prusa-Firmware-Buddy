/**
 * @file
 */
#include "../../lib/Marlin/Marlin/src/gcode/queue.h"
#include "PrusaGcodeSuite.hpp"
#include <common/sys.hpp>
#include "data_exchange.hpp"

/** \addtogroup G-Codes
 * @{
 */

/**
 *### M999: Reset MCU <a href="https://reprap.org/wiki/G-code#M999:_Restart_after_being_stopped_by_error">M999: Restart after being stopped by error</a>
 *
 *#### Usage
 *
 *    M999
 */
void PrusaGcodeSuite::M999() {
    queue.ok_to_send();
    osDelay(1000);
    data_exchange::set_thumb_guard(false); // OneDrop3D : redémarrage voulu, pas un plantage (audit du 25/12, B10)
    sys_reset();
}

/** @}*/
