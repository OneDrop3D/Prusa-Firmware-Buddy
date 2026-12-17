// OneDrop3D : ce que queue.cpp de Marlin demande à l'imprimante, réduit au nécessaire pour l'exécuter sur l'ordinateur.
// Copié par CMake à la place de chacun de ses en-têtes (d'où la garde par macro)
#ifndef OD3D_FILE_QUEUE_STUBS
#define OD3D_FILE_QUEUE_STUBS

#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>

#define BUFSIZE            8
#define MAX_CMD_SIZE       96
#define NUM_SERIAL         1
#define HAS_SERIAL_PRINT() 0
#define PGM_P              const char *
#define PSTR(s)            (s)
#define DISABLED(x)        0
#define ENABLED(x)         0
#define FORCE_INLINE       inline
#define COUNT(a)           (sizeof(a) / sizeof((a)[0]))
#define NUMERIC(c)         ((c) >= '0' && (c) <= '9')
#define pgm_read_byte(p)   (*(p))
#define memcpy_P           memcpy
#define strstr_P           strstr
#define PORT_REDIRECT(p)
#define SERIAL_ECHO_START()
#define SERIAL_ERROR_START()
#define SERIAL_EOL()
#define SERIAL_FLUSH()
#define SERIAL_ECHOPGM(x)
#define SERIAL_ECHOLN(x)
#define SERIAL_ECHO_MSG(x)
#define SERIAL_ECHOLNPAIR(...)
#define MSG_ERR_LINE_NO           ""
#define MSG_ERR_CHECKSUM_MISMATCH ""
#define MSG_ERR_NO_CHECKSUM       ""

using millis_t = uint32_t;
inline void delay(int) {}
inline void idle(bool) {}
inline void serialprintPGM(const char *) {}

struct Parser {
    static inline char *command_ptr = nullptr;
    static void parse(char *p) { command_ptr = p; } // comme GCodeParser, qui saute en plus les espaces et le numéro de ligne
};
inline Parser parser;

/// f voit chaque commande au moment où son G-code s'exécute
struct Suite {
    static inline void (*f)(const std::string &) = nullptr;
    static void process_parsed_command() { f(parser.command_ptr); }
    static void process_next_command();
    static void process_subcommands_now(char *cmd) {
        char *const saved = parser.command_ptr;
        parser.parse(cmd);
        process_parsed_command();
        parser.parse(saved);
    }
};
inline Suite gcode;

struct Thermal {
    void manage_heater() {}
};
inline Thermal thermalManager;
inline bool wait_for_heatup = false;
inline void kill(const char *, const char *, bool) {}
inline void quickstop_stepper() {}

struct Serial {
    bool available() { return false; }
    int read() { return -1; }
};
inline Serial MYSERIAL0;

enum class WarningType { GcodeCropped };
namespace marlin_server {
inline void set_warning(WarningType) {}
} // namespace marlin_server
namespace buddy::cork {
struct Tracker {
    void clear() {}
};
inline Tracker tracker;
} // namespace buddy::cork

#endif
