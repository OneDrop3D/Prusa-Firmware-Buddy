// Valeurs de Configuration_COREONE.h pour heatbreak_regulator.cpp
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#define ENABLED(x)                        ENABLED_##x
#define DISABLED(x)                       (!ENABLED_##x)
#define ENABLED_PIDTEMPHEATBREAK          1
#define ENABLED_PID_OPENLOOP              0
#define ENABLED_PID_HEATBREAK_DEBUG       0
#define HOTENDS                           1
#define MAX_HEATBREAK_POWER               255
#define MIN_START_HEATBREAK_POWER         255
#define MIN_STOP_HEATBREAK_POWER          55
#define HEATBREAK_FAN_KICK_CYCLES         -1
#define HEATBREAK_FAN_ALWAYS_ON_NOZZLE_TEMPERATURE 45
#define HEATBREAK_PID_K1                  0.995f
#define HEATBREAK_PID_K2                  (1 - HEATBREAK_PID_K1)
#define DEFAULT_heatbreakKp               25.50
#define DEFAULT_heatbreakKi               5.00
#define DEFAULT_heatbreakKd               300.00
