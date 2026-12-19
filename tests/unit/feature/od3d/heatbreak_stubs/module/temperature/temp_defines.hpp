#pragma once
#include <inc/MarlinConfig.h>
struct PID_t {
    float Kp = 0, Ki = 0, Kd = 0;
};
#define PID_dT        (16 * 10.f / 1000)
#define scalePID_i(i) (float(i) * PID_dT)
#define scalePID_d(d) (float(d) / PID_dT)
