// OneDrop3D (préréglages prioritaires) : la vraie file des commandes de Marlin (queue.cpp) dit laquelle vient du fichier.
// Une consigne de Connect, de la console ou d'un G-code du firmware n'est jamais remplacée par un préréglage.
#include "gcode/queue.h"
#include <gcode/inject_queue.hpp>

#include <catch2/catch_test_macros.hpp>
#include <utility>
#include <vector>

InjectQueue inject_queue;
bool InjectQueue::try_push(InjectQueueRecord record) {
    return queue.try_put(record);
}
std::expected<const char *, InjectQueue::GetGCodeError> InjectQueue::get_gcode() {
    InjectQueueRecord item;
    if (!queue.try_get(item)) {
        return std::unexpected(GetGCodeError::empty);
    }
    return static_cast<const char *>(std::get<GCodeLiteral>(item).gcode);
}

void Suite::process_next_command() {
    parser.parse(queue.command_buffer[queue.index_r]);
    process_parsed_command();
}

namespace {

using Run = std::vector<std::pair<std::string, bool>>; ///< commande exécutée, lue dans le fichier
Run run;

void execute(const std::string &command) {
    run.push_back({ command, queue.od3d_from_file() });
    if (command == "G80") { // son M109 remet la température d'impression
        char sub[] = "M109 S215 T0";
        gcode.process_subcommands_now(sub);
        run.push_back({ "G80 fin", queue.od3d_from_file() });
    }
}

/// Comme media_print_loop(), puis la boucle de Marlin
void from_file(const char *command, uint32_t position) {
    queue.sdpos = position;
    REQUIRE(queue.od3d_enqueue_from_file(command));
}

void start() {
    run.clear();
    gcode.f = execute;
    queue.clear();
}

} // namespace

TEST_CASE("file queue: a Connect command injected before a file command") {
    start();
    from_file("M141 S20", 100);
    REQUIRE(queue.inject(GCodeLiteral { "M141 S35" }));
    queue.advance();
    queue.advance();
    CHECK(run == Run { { "M141 S35", false }, { "M141 S20", true } });
}

TEST_CASE("file queue: console commands, also after a pause") {
    start();
    from_file("M104 S230", 200);
    REQUIRE(queue.enqueue_one("M104 S200"));
    from_file("M109 S230", 210);
    for (int i = 0; i < 3; ++i) {
        queue.advance();
    }
    // Pause : file vidée, puis une commande de la console avant la suite du fichier
    from_file("G1 X1", 220);
    queue.clear();
    REQUIRE(queue.enqueue_one("M104 S190"));
    from_file("M104 S230", 220); // reprise à la même position
    queue.advance();
    queue.advance();
    CHECK(run == Run { { "M104 S230", true }, { "M104 S200", false }, { "M109 S230", true }, { "M104 S190", false }, { "M104 S230", true } });
}

TEST_CASE("file queue: a command run by a file command") {
    start();
    from_file("G80", 300);
    queue.advance();
    CHECK(run == Run { { "G80", true }, { "M109 S215 T0", false }, { "G80 fin", true } });
    CHECK_FALSE(queue.od3d_from_file()); // file vide
}

TEST_CASE("file queue: the whole ring") {
    start();
    Run expected;
    for (uint32_t i = 0; i < 20; ++i) {
        const std::string command = "G1 X" + std::to_string(i);
        const bool file = i % 3 != 0;
        if (file) {
            from_file(command.c_str(), 400 + i);
        } else {
            REQUIRE(queue.enqueue_one(command.c_str()));
        }
        expected.push_back({ command, file });
        queue.advance();
    }
    CHECK(run == expected);
}
