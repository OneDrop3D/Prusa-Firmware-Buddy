#include <catch2/catch_test_macros.hpp>

#include <mmu2_mk4.h>
#include <algorithm>
#include <inttypes.h>
#include "mmu2_supported_version.h"
#include "stubs/stub_interfaces.h"
#include "../../../../../src/feature/od3d/load_cancel_od3d.hpp" // OneDrop3D (T95)

// @@TODO bugs:
// [ ] ReportErrorHook is being called 3x after the error occurs and even more often while the error is active
//     - ideally, the error hook shall be called only upon change
//     - but - MK3 abuses the error hooks for keeping the UI responsive
// [ ] Unload calls MakeSound before processing the request - do we want that?
// [x] Retry via a Button makes some strange call sequence:
//     - MMU button pushed (OK)
//     - Cooldown flag cleared (OK)
//     - Button (OK)
//     - Cooling timer stopped (OK)
//     - Saving and parking (WTF?) - it's because of a default buttonpressed handling - need an ugly hack to prevent this
//     - Heater cooldown pending (WTF?)
//     - Cooling timeout started (WTF?)
//
// TODO:
// [ ] heating in general - Check heating timeout - if the recovery heats up and proceeds correctly
// [ ] Autoretry procedure (should be the same like an ordinary button
// [ ] Command error
// [ ] Communication error + recovery

// workaround for unsupported constexpr constructors for basic_string and other STL containers in gcc < 12.x
#if __GNUC_PREREQ(12, 0)
// If  gcc_version >= 12.0
    #define constexpr_workaround constexpr
#else
    #define constexpr_workaround /* */
#endif

// if anything chokes here, all the unit tests need their MakeRegistersCommand and MakeRegistersQuery updated, otherwise the unit tests may cycle indefinitely
static_assert(MMU2::ProtocolLogic::regs8Count == 3);
static_assert(MMU2::ProtocolLogic::regs16Count == 3);
static_assert(MMU2::ProtocolLogic::initRegs8Count == 4);

void SimulateCommStart(MMU2::MMU2 &mmu) {
    mmu.Start();
    // functions that were mandatory to execute
    REQUIRE(mockLog.Matches({ "SetHotendTargetTemp(0)", "SetHotendCurrentTemp(0)", "MMU2Serial::begin", "power_on", "MMU2Serial::flush" }));

    // make sure the calls get into the "expected" sequence for later evaluation
    // it's a bit of a hack but these records must happen every time the MMU is starting
    mockLog.expected = mockLog.log;
    CHECK(mmu.State() == MMU2::xState::Connecting);

    // what appeared on the mmu-serial
    CHECK(mmu2SerialSim.TxBuffMatchesCRC("S0"));

    // mmu response on the mmu-serial
    mmu2SerialSim.SetRxBuffCRC("S0 A3");
    static_assert(MMU2::mmuVersionMajor == 3);
    mmu2SerialSim.txbuffQ.clear();
    mmu.mmu_loop();
    mmu2SerialSim.SetRxBuffCRC("S1 A0");
    static_assert(MMU2::mmuVersionMinor == 0);
    mmu2SerialSim.txbuffQ.clear();
    mmu.mmu_loop();
    mmu2SerialSim.SetRxBuffCRC("S2 A4");
    static_assert(MMU2::mmuVersionPatch == 4);
    mmu2SerialSim.txbuffQ.clear();
    mmu.mmu_loop();
    mmu2SerialSim.SetRxBuffCRC("S3 A912");
    mmu2SerialSim.txbuffQ.clear();
    mmu.mmu_loop();
    mmu2SerialSim.SetRxBuffCRC("Wb A");
    mmu2SerialSim.txbuffQ.clear();
    mmu.mmu_loop();
    mmu2SerialSim.SetRxBuffCRC("W14 A");
    mmu2SerialSim.txbuffQ.clear();
    mmu.mmu_loop();
    mmu2SerialSim.SetRxBuffCRC("W11 A"); // OneDrop3D (N4) : vitesse de la poulie au chargement
    mmu2SerialSim.txbuffQ.clear();
    mmu.mmu_loop();
    mmu2SerialSim.SetRxBuffCRC("Wd A"); // OneDrop3D (N4) : et au déchargement
    mmu2SerialSim.txbuffQ.clear();
    mmu.mmu_loop();
    mmu2SerialSim.SetRxBuffCRC("f0 A");
    mmu2SerialSim.txbuffQ.clear();
    mmu.mmu_loop();
}

constexpr_workaround std::string ToHex(uint16_t c) {
    char tmp[16];
    snprintf(tmp, sizeof(tmp), "%x", c);
    return std::string(tmp);
}

constexpr_workaround std::string FormatReportProgressHook(char command, ProgressCode pc) {
    char tmp[32];
    snprintf(tmp, sizeof(tmp), "ReportProgressHook(%c, %" PRIu16 ")", command, (uint16_t)pc);
    return std::string(tmp);
}

constexpr_workaround std::string FormatReportErrorHook(char command, ErrorCode pc) {
    char tmp[32];
    snprintf(tmp, sizeof(tmp), "ReportErrorHook(%c, %" PRIu16 ")", command, (uint16_t)pc);
    return std::string(tmp);
}

constexpr_workaround std::string FormatBeginReport(char command) {
    char tmp[32];
    snprintf(tmp, sizeof(tmp), "BeginReport(%c, 1)", command);
    return std::string(tmp);
}

constexpr_workaround std::string FormatEndReport(char command) {
    char tmp[32];
    snprintf(tmp, sizeof(tmp), "EndReport(%c, 0)", command);
    return std::string(tmp);
}

constexpr_workaround IOSimRec MakeQueryResponseProgressM(const char *command, ProgressCode pc, std::vector<std::string> s, IOSimRec::WorkFunc w = nullptr) {
    return { "Q0", s, {}, std::string(command) + " P" + ToHex((uint16_t)pc), 1, w };
}

constexpr_workaround IOSimRec MakeQueryResponseProgress(const char *command, ProgressCode pc, IOSimRec::WorkFunc w = nullptr) {
    //    return { "Q0", { FormatReportProgressHook(command[0], pc) }, {}, std::string(command) + " P" + ToHex((uint16_t)pc), 1, w };
    return MakeQueryResponseProgressM(command, pc, { FormatReportProgressHook(command[0], pc) }, w);
}

constexpr_workaround IOSimRec MakeQueryResponseProgressToolChangeOpt(const char *command, ProgressCode pc, IOSimRec::WorkFunc w = nullptr) {
    return MakeQueryResponseProgressM(command, pc, { FormatReportProgressHook('x', pc) }, w);
}

constexpr_workaround IOSimRec MakeLogEntry(const char *logEntry) {
    return { .mock = { logEntry } };
}

constexpr_workaround IOSimRec MakeCommandWithoutBeginReport(const char *command, IOSimRec::WorkFunc w = nullptr) {
    return { command, {}, { "" }, std::string(command) + " A1", MMU2::heartBeatPeriod_ms + 1, w };
}

constexpr_workaround IOSimRec MakeQueryResponseError(const char *command, ErrorCode pc, IOSimRec::WorkFunc w = nullptr) {
    return { "Q0", { "IncrementMMUFails", "ButtonAvailable", FormatReportErrorHook(command[0], pc) }, {}, std::string(command) + " E" + ToHex((uint16_t)pc), 1, w };
}

constexpr_workaround IOSimRec MakeQueryResponseErrorWithMaintenance(const char *command, ErrorCode pc, IOSimRec::WorkFunc w = nullptr) {
    return { "Q0", { "TrackMaintenance", "IncrementMMUFails", "ButtonAvailable", FormatReportErrorHook(command[0], pc) }, {}, std::string(command) + " E" + ToHex((uint16_t)pc), 1, w };
}

constexpr_workaround IOSimRec MakeQueryResponseErrorNoIncMMUFails(const char *command, ErrorCode pc, IOSimRec::WorkFunc w = nullptr) {
    return { "Q0", { "ButtonAvailable", FormatReportErrorHook(command[0], pc) }, {}, std::string(command) + " E" + ToHex((uint16_t)pc), 1, w };
}

constexpr_workaround IOSimRec MakeQueryResponseErrorButton(const char *command, ErrorCode pc, uint16_t button, IOSimRec::WorkFunc w = nullptr) {
    return { "Q0", { FormatReportErrorHook(command[0], pc) }, {}, std::string(command) + " B" + ToHex(button), 1, w };
}

constexpr_workaround IOSimRec MakeAcceptButton(uint16_t button, IOSimRec::WorkFunc w = nullptr) {
    return { std::string("B") + ToHex(button), {}, {}, std::string("B") + ToHex(button) + " A", 1, w };
}

constexpr_workaround IOSimRec MakeQueryResponseFinished(const char *command, IOSimRec::WorkFunc w = nullptr) {
    return { "Q0", { "MakeSound", FormatEndReport(command[0]), "ScreenUpdateEnable" }, {}, std::string(command) + " F0", 1, w };
}

constexpr_workaround IOSimRec MakeQueryResponseFinishedToolChangeOpt(const char *command, IOSimRec::WorkFunc w = nullptr) {
    return { "Q0", {}, {}, std::string(command) + " F0", 1, w };
}

constexpr_workaround IOSimRec MakeQueryResponseToolChangeFinished(const char *command, IOSimRec::WorkFunc w = nullptr) {
    return { "Q0", { "TryLoadUnloadReporter::TryLoadUnloadReporter", "planner_any_moves", "TryLoadUnloadReporter::DumpToSerial", "IncrementMMUChanges", FormatEndReport(command[0]) }, {}, std::string(command) + " F0", 1, w };
}

constexpr_workaround IOSimRec MakeQueryResponseToolChangePrematureFinished(const char *command, ProgressCode pc, IOSimRec::WorkFunc w = nullptr) {
    return { "Q0", { "TryLoadUnloadReporter::TryLoadUnloadReporter", "planner_any_moves", "TryLoadUnloadReporter::DumpToSerial", "IncrementMMUChanges", FormatEndReport(command[0]), FormatReportProgressHook('x' /*command[0]*/, pc) }, {}, std::string(command) + " P" + ToHex((uint16_t)pc), 1, w };
}

constexpr_workaround IOSimRec MakeFSensorAccepted(uint8_t state, IOSimRec::WorkFunc w = nullptr) {
    if (state) {
        return { "f1", {}, {}, "f1 A", 1, w };
    } else {
        return { "f0", {}, {}, "f0 A", 1, w };
    }
}

constexpr_workaround IOSimRec MakeQueryResponseReadRegister(uint8_t addr, uint16_t value, uint32_t timeout = 1, IOSimRec::WorkFunc w = nullptr) {
    return { std::string("R") + ToHex(addr), {}, {}, std::string("R") + ToHex(addr) + " A" + ToHex((uint16_t)value), timeout, w };
}

constexpr_workaround IOSimRec MakeCommandAccepted(const char *command, const char *fullScreenMsg, IOSimRec::WorkFunc w = nullptr) {
    return { command, { fullScreenMsg, FormatBeginReport(command[0]) }, { "" }, std::string(command) + " A1", MMU2::heartBeatPeriod_ms + 1, w };
}

constexpr_workaround IOSimRec MakeCommandAccepted(const char *command, IOSimRec::WorkFunc w = nullptr) {
    return { command, { FormatBeginReport(command[0]) }, { "" }, std::string(command) + " A1", MMU2::heartBeatPeriod_ms + 1, w };
}

uint8_t selectorSlot = 5, idlerSlot = 5;

#define MakeRegistersQuery(finda, selector, idler, errors, pulley, bowden, timeout) \
    MakeQueryResponseReadRegister(0x08, finda),                                     \
        MakeQueryResponseReadRegister(0x1b, selector),                              \
        MakeQueryResponseReadRegister(0x1c, idler),                                 \
        MakeQueryResponseReadRegister(0x04, errors),                                \
        MakeQueryResponseReadRegister(0x1a, pulley),                                \
        MakeQueryResponseReadRegister(0x22, bowden, timeout)

#define MakeRegistersCommand(fsensor, finda, selector, idler, errors, pulley, bowden, timeout) \
    MakeFSensorAccepted(fsensor),                                                              \
        MakeQueryResponseReadRegister(0x08, finda),                                            \
        MakeQueryResponseReadRegister(0x1b, selector),                                         \
        MakeQueryResponseReadRegister(0x1c, idler),                                            \
        MakeQueryResponseReadRegister(0x04, errors),                                           \
        MakeQueryResponseReadRegister(0x1a, pulley),                                           \
        MakeQueryResponseReadRegister(0x22, bowden, timeout)

#define MakeInitialQuery(timeout) \
    { "Q0", {}, {}, "X0 F0", 1 }, \
        MakeRegistersQuery(0, 5, 5, 0, 0, 360, timeout)

void SimulateQuery(MMU2::MMU2 &mmu) {
    IOSimStart({ MakeInitialQuery(1) });

    while (ioSimI != ioSim.cend()) {
        mmu.mmu_loop();
    }
}

TEST_CASE("Marlin::MMU2::MMU2 start", "[Marlin][MMU2]") {
    InitEnvironment(MMU2::FilamentState::NOT_PRESENT);
    MMU2::MMU2 mmu;
    SimulateCommStart(mmu);
    SimulateQuery(mmu);
}

void MMU2StartTimeoutStep(MMU2::MMU2 &mmu) {
    IncMillis(MMU2::linkLayerTimeout_ms);
    mmu.mmu_loop();
    CHECK(mmu2SerialSim.TxBuffMatchesCRC("S0"));
    mmu2SerialSim.txbuffQ.clear();
}

TEST_CASE("Marlin::MMU2::MMU2 start timeout", "[Marlin][MMU2]") {
    InitEnvironment(MMU2::FilamentState::NOT_PRESENT);
    MMU2::MMU2 mmu;
    mmu.Start();

    mockLog.Clear();
    for (size_t i = 0; i < MMU2::DropOutFilter::maxOccurrences - 1; ++i) {
        MMU2StartTimeoutStep(mmu);
        mockLog.expected.push_back("MMU2Serial::flush");
        REQUIRE(mockLog.log.size() == i + 1U);
    }
    // the last step should report an error - which has been broken before the unit tests btw. :)
    MMU2StartTimeoutStep(mmu);
    mockLog.expected.push_back("ButtonAvailable");
    static constexpr char reh[] = "ReportErrorHook(x, 32814)";
    mockLog.expected.push_back(reh);
    mockLog.expected.push_back(reh); // @TODO deduplicate error reporting

    // we should have an error screen reported
    REQUIRE(mockLog.log.size() >= MMU2::DropOutFilter::maxOccurrences + 1);
    // Bugs:
    // [ ] We have a problem - BeginReport hasn't been called (it should have, especially on MK4)
    // [ ] Currently, there is a minor bug that the ReportErrorHook gets called 2x (or even worse - many times in some scenarios)

    // Temporarily, deduplicate mockLog.log and expected until error reporting gets fixed (on 8bit primarily!)
    mockLog.DeduplicateLog();
    mockLog.DeduplicateExpected();

    CHECK(mockLog.MatchesExpected());

    // it should continue trying though
    MMU2StartTimeoutStep(mmu);
}

TEST_CASE("Marlin::MMU2::MMU2 preload", "[Marlin][MMU2]") {
    InitEnvironment(MMU2::FilamentState::NOT_PRESENT);
    SimulateCommStart(MMU2::mmu2);

    // issue a Preload command
    // since this is a blocking call, we need to prepare all the stuff around it
    static constexpr char cmd[] = "L0";
    IOSimStart({
        MakeInitialQuery(1),

        MakeCommandAccepted(cmd, "FullScreenMsgLoad"),
        MakeQueryResponseProgress(cmd, ProgressCode::EngagingIdler),
        MakeRegistersCommand(0, 0, 5, 5, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),
        MakeQueryResponseProgress(cmd, ProgressCode::FeedingToFinda),
        MakeRegistersCommand(0, 1, 0, 0, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),
        MakeQueryResponseProgress(cmd, ProgressCode::RetractingFromFinda),
        MakeRegistersCommand(0, 0, 0, 0, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),
        MakeQueryResponseFinished(cmd),
    });
    MMU2::mmu2.load_filament(0);
    CHECK(mockLog.MatchesExpected());
}

TEST_CASE("Marlin::MMU2::MMU2 unload", "[Marlin][MMU2]") {
    InitEnvironment(MMU2::FilamentState::AT_FSENSOR);
    SimulateCommStart(MMU2::mmu2);
    static constexpr char cmd[] = "U0";
    IOSimStart({
        MakeInitialQuery(1),

        MakeCommandAccepted(cmd),
        MakeLogEntry("MakeSound"),

        MakeQueryResponseProgress(cmd, ProgressCode::EngagingIdler),
        MakeRegistersCommand(1, 1, 5, 5, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),
        MakeQueryResponseProgress(cmd, ProgressCode::UnloadingToFinda),
        MakeRegistersCommand(1, 1, 0, 0, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),
        MakeQueryResponseProgress(cmd, ProgressCode::UnloadingToFinda, []() { MMU2::fs = MMU2::FilamentState::NOT_PRESENT; }),
        MakeRegistersCommand(0, 1, 0, 0, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),
        MakeQueryResponseProgress(cmd, ProgressCode::RetractingFromFinda),
        MakeRegistersCommand(0, 0, 0, 0, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),
        MakeQueryResponseProgress(cmd, ProgressCode::DisengagingIdler),
        MakeRegistersCommand(0, 0, 0, 0, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),
        MakeQueryResponseFinished(cmd),
    });
    MMU2::mmu2.unload();
    // ReportErrorHook would have been called multiple times if the code didn't have a protection against it
    // -> remove duplicit consecutive records in the expected sequence ;)
    mockLog.DeduplicateExpected();
    mockLog.DeduplicateLog();
    CHECK(mockLog.MatchesExpected());
}

TEST_CASE("Marlin::MMU2::MMU2 unload failed", "[Marlin][MMU2]") {
    InitEnvironment(MMU2::FilamentState::AT_FSENSOR);
    SimulateCommStart(MMU2::mmu2);

    static constexpr char cmd[] = "U0";
    IOSimStart({
        MakeInitialQuery(1),

        MakeCommandAccepted(cmd),
        MakeLogEntry("MakeSound"),

        MakeQueryResponseProgress(cmd, ProgressCode::EngagingIdler),
        MakeRegistersQuery(1, 5, 5, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),
        MakeQueryResponseProgress(cmd, ProgressCode::UnloadingToFinda, []() { MMU2::fs = MMU2::FilamentState::NOT_PRESENT; }),
        MakeRegistersCommand(0, 1, 0, 0, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),
        MakeQueryResponseProgress(cmd, ProgressCode::UnloadingToFinda),
        MakeRegistersCommand(0, 1, 0, 0, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),
        MakeQueryResponseProgress(cmd, ProgressCode::ERRDisengagingIdler),
        MakeRegistersCommand(0, 1, 0, 0, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),
        MakeQueryResponseErrorWithMaintenance(cmd, ErrorCode::FINDA_DIDNT_SWITCH_OFF),
        MakeRegistersCommand(0, 1, 0, 0, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),

        // press middle button and resolve the error - we can fake it through MMU communication
        MakeQueryResponseErrorButton(cmd, ErrorCode::FINDA_DIDNT_SWITCH_OFF, 1),
        // after button gets received from the MMU, registers are queried
        MakeRegistersCommand(0, 1, 0, 0, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),
        // next, the button gets sent back to the MMU - need to ack-it
        MakeAcceptButton(1),
        // after the button, registers are queried again
        MakeRegistersCommand(0, 1, 0, 0, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),

        MakeQueryResponseProgress(cmd, ProgressCode::ERREngagingIdler),
        MakeRegistersCommand(0, 1, 0, 0, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),

        // let it finish normally
        MakeQueryResponseProgress(cmd, ProgressCode::UnloadingToFinda),
        MakeRegistersCommand(0, 1, 0, 0, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),
        MakeQueryResponseProgress(cmd, ProgressCode::RetractingFromFinda),
        MakeRegistersCommand(0, 0, 0, 0, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),
        MakeQueryResponseProgress(cmd, ProgressCode::DisengagingIdler),
        MakeRegistersCommand(0, 0, 0, 0, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),
        MakeQueryResponseFinished(cmd),
    });
    MMU2::mmu2.unload();
    mockLog.DeduplicateLog();
    mockLog.DeduplicateExpected();
    INFO(mockLog.InfoText());
    CHECK(mockLog.MatchesExpected());
}

TEST_CASE("Marlin::MMU2::MMU2 cut", "[Marlin][MMU2]") {
    InitEnvironment(MMU2::FilamentState::NOT_PRESENT);
    SimulateCommStart(MMU2::mmu2);

    static constexpr char cmd[] = "K0";
    IOSimStart({
        MakeInitialQuery(1),

        MakeCommandAccepted(cmd, "FullScreenMsgCut"),
        MakeQueryResponseProgress(cmd, ProgressCode::SelectingFilamentSlot),
        MakeRegistersCommand(0, 0, 5, 5, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),
        MakeQueryResponseProgress(cmd, ProgressCode::FeedingToFinda),
        MakeRegistersCommand(0, 0, 0, 0, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),
        MakeQueryResponseProgress(cmd, ProgressCode::RetractingFromFinda),
        MakeRegistersCommand(0, 1, 0, 0, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),
        MakeQueryResponseProgress(cmd, ProgressCode::PreparingBlade),
        MakeRegistersCommand(0, 0, 0, 0, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),
        MakeQueryResponseProgress(cmd, ProgressCode::PushingFilament),
        MakeRegistersCommand(0, 0, 0, 0, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),
        MakeQueryResponseProgress(cmd, ProgressCode::DisengagingIdler),
        MakeRegistersCommand(0, 0, 0, 0, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),
        MakeQueryResponseProgress(cmd, ProgressCode::PerformingCut),
        MakeRegistersCommand(0, 0, 0, 0, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),
        MakeQueryResponseProgress(cmd, ProgressCode::Homing),
        MakeRegistersCommand(0, 0, 0, 0, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),
        MakeQueryResponseProgress(cmd, ProgressCode::ReturningSelector),
        MakeRegistersCommand(0, 0, 0, 0, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),
        MakeQueryResponseFinished(cmd),
    });
    MMU2::mmu2.cut_filament(0, true);
    mockLog.DeduplicateExpected();
    mockLog.DeduplicateLog();
    CHECK(mockLog.MatchesExpected());
}

TEST_CASE("Marlin::MMU2::MMU2 eject", "[Marlin][MMU2]") {
    InitEnvironment(MMU2::FilamentState::NOT_PRESENT);
    SimulateCommStart(MMU2::mmu2);

    static constexpr char cmd[] = "E0";
    IOSimStart({
        MakeInitialQuery(1),

        MakeCommandAccepted(cmd, "FullScreenMsgEject"),
        MakeQueryResponseProgress(cmd, ProgressCode::ParkingSelector),
        MakeRegistersCommand(0, 0, 5, 5, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),
        MakeQueryResponseProgress(cmd, ProgressCode::EngagingIdler),
        MakeRegistersCommand(0, 0, 0, 0, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),
        MakeQueryResponseProgress(cmd, ProgressCode::EjectingFilament),
        MakeRegistersCommand(0, 0, 0, 0, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),
        MakeQueryResponseProgress(cmd, ProgressCode::ERRDisengagingIdler),
        MakeRegistersCommand(0, 0, 0, 0, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),

        MakeQueryResponseErrorNoIncMMUFails(cmd, ErrorCode::FILAMENT_EJECTED),
        MakeRegistersCommand(0, 0, 0, 0, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),

        // press middle button - filament eject has been completed
        MakeQueryResponseErrorButton(cmd, ErrorCode::FILAMENT_EJECTED, 1),
        MakeRegistersCommand(0, 0, 0, 0, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),
        MakeAcceptButton(1),
        MakeRegistersCommand(0, 0, 0, 0, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),

        MakeQueryResponseFinished(cmd),
    });
    MMU2::mmu2.eject_filament(0, true);
    mockLog.DeduplicateExpected();
    mockLog.DeduplicateLog();
    CHECK(mockLog.MatchesExpected());
}

namespace od3d::filament_memory {
extern int forgotten_start_purges; // filament_memory_stub.cpp
}

TEST_CASE("Marlin::MMU2::MMU2 toolchange", "[Marlin][MMU2]") {
    InitEnvironment(MMU2::FilamentState::NOT_PRESENT);
    SimulateCommStart(MMU2::mmu2);

    // @@TODO need to setup the "extruder" index in mmu2 - that's also a bug ;)
    SetMarlinIsPrinting(true);

    static constexpr char cmd[] = "T0";
    IOSimStart({
        MakeInitialQuery(1),

        MakeCommandAccepted(cmd),
        MakeQueryResponseProgress(cmd, ProgressCode::EngagingIdler),
        MakeRegistersCommand(0, 0, 5, 5, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),
        MakeQueryResponseProgress(cmd, ProgressCode::FeedingToFinda),
        MakeRegistersCommand(0, 0, 0, 0, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),
        MakeQueryResponseProgress(cmd, ProgressCode::FeedingToBondtech),
        MakeRegistersCommand(0, 1, 0, 0, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),
        MakeQueryResponseProgress(cmd, ProgressCode::FeedingToFSensor, []() { MMU2::fs = MMU2::FilamentState::AT_FSENSOR; }),
        MakeRegistersCommand(1, 1, 0, 0, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),
        MakeQueryResponseToolChangePrematureFinished(cmd, ProgressCode::FeedingToNozzle),
        MakeRegistersCommand(1, 1, 0, 0, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),
        MakeQueryResponseProgressToolChangeOpt(cmd, ProgressCode::DisengagingIdler),
        MakeRegistersCommand(1, 1, 0, 0, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),

        // need to hand-craft the terminal stage of toolchange, the sequence of steps is different from other operations
        // several finished records
        MakeQueryResponseFinishedToolChangeOpt(cmd),
        MakeRegistersCommand(1, 1, 0, 0, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),
        MakeQueryResponseFinishedToolChangeOpt(cmd),
        MakeRegistersCommand(1, 1, 0, 0, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),
        MakeQueryResponseFinishedToolChangeOpt(cmd),
        MakeRegistersCommand(1, 1, 0, 0, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),
    });

    const int forgotten = od3d::filament_memory::forgotten_start_purges;
    MMU2::mmu2.tool_change(0);
    CHECK(od3d::filament_memory::forgotten_start_purges == forgotten + 1); // PURGE-12 : la purge raccourcie de la bobine d'avant

    // The toolchange call finishes before the MMU actually accomplished the task
    // - we need to wait for it here to pick up all the relevant procedure steps
    // But, it needs to be hidden inside the toolchange command-in-progress guard somehow or workaround the fact in the unit tests
    // Therefore there are MakeQueryResponseFinished2 which report the progress as if we were out of an active command.
    // Note: this only applies to unit tests. In reality, while the Idler is being disengaged, the printer is pushing filament into the nozzle
    CHECK(MMU2::mmu2.manage_response(true, true));

    mockLog.DeduplicateExpected();
    mockLog.DeduplicateLog();
    CHECK(mockLog.MatchesExpected());
}

TEST_CASE("Marlin::MMU2::MMU2 unload with preheat", "[Marlin][MMU2]") {
    InitEnvironment(MMU2::FilamentState::AT_FSENSOR);
    SimulateCommStart(MMU2::mmu2);

    SetHotendTargetTemp(215);
    mockLog.expected.push_back("SetHotendTargetTemp(215)");
    static constexpr char cmd[] = "U0";
    IOSimStart({
        MakeInitialQuery(MMU2::heartBeatPeriod_ms + 1),

        MakeLogEntry("BeginReport(U, 1)"),

        // heat up POC
        MakeLogEntry("ReportProgressHook(U, 37)"),
        MakeQueryResponseProgressM("X0", ProgressCode::OK, { "SetHotendCurrentTemp(50)" }, []() { SetHotendCurrentTemp(50); }),
        MakeRegistersQuery(1, 5, 5, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),
        MakeLogEntry("ReportProgressHook(U, 37)"),
        MakeQueryResponseProgressM("X0", ProgressCode::OK, { "SetHotendCurrentTemp(100)" }, []() { SetHotendCurrentTemp(100); }),
        MakeRegistersQuery(1, 5, 5, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),
        MakeLogEntry("ReportProgressHook(U, 37)"),
        MakeQueryResponseProgressM("X0", ProgressCode::OK, { "SetHotendCurrentTemp(150)" }, []() { SetHotendCurrentTemp(150); }),
        MakeRegistersQuery(1, 5, 5, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),
        MakeLogEntry("ReportProgressHook(U, 37)"),
        MakeQueryResponseProgressM("X0", ProgressCode::OK, { "SetHotendCurrentTemp(200)" }, []() { SetHotendCurrentTemp(200); }),
        MakeRegistersQuery(1, 5, 5, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),
        MakeLogEntry("ReportProgressHook(U, 37)"),
        MakeQueryResponseProgressM("X0", ProgressCode::OK, { "SetHotendCurrentTemp(215)" }, []() { SetHotendCurrentTemp(215); }),
        MakeRegistersQuery(1, 5, 5, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),
        MakeLogEntry("ReportProgressHook(U, 37)"),

        MakeCommandWithoutBeginReport(cmd),
        MakeLogEntry("MakeSound"),

        //        MakeRegistersCommand(1, 1, 5, 5, 0, 0, MMU2::heartBeatPeriod + 1),
        MakeQueryResponseProgress(cmd, ProgressCode::EngagingIdler),
        MakeRegistersCommand(1, 1, 5, 5, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),
        MakeQueryResponseProgress(cmd, ProgressCode::UnloadingToFinda),
        MakeRegistersCommand(1, 1, 0, 0, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),
        MakeQueryResponseProgress(cmd, ProgressCode::UnloadingToFinda, []() { MMU2::fs = MMU2::FilamentState::NOT_PRESENT; }),
        MakeRegistersCommand(0, 1, 0, 0, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),
        MakeQueryResponseProgress(cmd, ProgressCode::RetractingFromFinda),
        MakeRegistersCommand(0, 0, 0, 0, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),
        MakeQueryResponseProgress(cmd, ProgressCode::DisengagingIdler),
        MakeRegistersCommand(0, 0, 0, 0, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),
        MakeQueryResponseFinished(cmd),
    });
    MMU2::mmu2.unload();
    // ReportErrorHook would have been called multiple times if the code didn't have a protection against it
    // -> remove duplicit consecutive records in the expected sequence ;)
    mockLog.DeduplicateExpected();
    mockLog.DeduplicateLog();
    CHECK(mockLog.MatchesExpected());
}

// ---- OneDrop3D (T95) : « Annuler » pendant un chargement par le MMU (feature/od3d/load_cancel_od3d.hpp) ----

/// Requêtes envoyées au MMU pendant l'essai (« >B2*61. » : B2), dans l'ordre
static std::vector<std::string> SentRequests() {
    std::vector<std::string> sent;
    for (const auto &s : marlinLogSim.log) {
        if (s.size() > 1 && s[0] == '>') {
            sent.push_back(s.substr(1, s.find('*') - 1));
        }
    }
    return sent;
}

static size_t CountSent(const char *rq) {
    const auto sent = SentRequests();
    return std::count(sent.begin(), sent.end(), std::string(rq));
}

// Préchargement annulé : pendant l'avance vers le FINDA, l'imprimante appuie une fois sur le bouton gauche du MMU (B2),
// qui arrête l'avance, recule le filament et finit la commande (MMU-116)
TEST_CASE("Marlin::MMU2::MMU2 preload cancelled", "[Marlin][MMU2]") {
    InitEnvironment(MMU2::FilamentState::NOT_PRESENT);
    SimulateCommStart(MMU2::mmu2);
    marlinLogSim.log.clear();

    const od3d::load_cancel::Scope scope(true, od3d::load_cancel::Kind::preload);
    REQUIRE(od3d::load_cancel::instance.request());

    static constexpr char cmd[] = "L0";
    IOSimStart({
        MakeInitialQuery(1),

        MakeCommandAccepted(cmd, "FullScreenMsgLoad"),
        MakeQueryResponseProgress(cmd, ProgressCode::FeedingToFinda),
        MakeRegistersCommand(0, 0, 0, 0, 0, 0, 360, 1),
        MakeAcceptButton(2),
        MakeRegistersCommand(0, 0, 0, 0, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),
        MakeQueryResponseProgress(cmd, ProgressCode::RetractingFromFinda),
        MakeRegistersCommand(0, 0, 0, 0, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),
        MakeQueryResponseProgress(cmd, ProgressCode::DisengagingIdler),
        MakeRegistersCommand(0, 0, 0, 0, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),
        MakeQueryResponseFinished(cmd),
    });
    CHECK(MMU2::mmu2.load_filament(0));
    CHECK(CountSent("L0") == 1);
    CHECK(CountSent("B2") == 1); // un seul appui : la commande a quitté l'avance aussitôt
    CHECK(mockLog.MatchesExpected());
}

// Préchargement non annulé : aucun appui
TEST_CASE("Marlin::MMU2::MMU2 preload in a cancel scope, not cancelled", "[Marlin][MMU2]") {
    InitEnvironment(MMU2::FilamentState::NOT_PRESENT);
    SimulateCommStart(MMU2::mmu2);
    marlinLogSim.log.clear();

    const od3d::load_cancel::Scope scope(true, od3d::load_cancel::Kind::preload);
    static constexpr char cmd[] = "L0";
    IOSimStart({
        MakeInitialQuery(1),

        MakeCommandAccepted(cmd, "FullScreenMsgLoad"),
        MakeQueryResponseProgress(cmd, ProgressCode::FeedingToFinda),
        MakeRegistersCommand(0, 1, 0, 0, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),
        MakeQueryResponseProgress(cmd, ProgressCode::RetractingFromFinda),
        MakeRegistersCommand(0, 0, 0, 0, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),
        MakeQueryResponseFinished(cmd),
    });
    CHECK(MMU2::mmu2.load_filament(0));
    CHECK(CountSent("B2") == 0);
    CHECK(mockLog.MatchesExpected());
}

// Retour du 19/12 : filament bloqué au préchargement. « Annuler » sur l'écran de l'erreur : le MMU redémarre, et la commande
// interrompue n'est pas relancée (avant : L0 repartait sans fin, il fallait éteindre l'imprimante)
TEST_CASE("Marlin::MMU2::MMU2 preload given up on an error", "[Marlin][MMU2]") {
    InitEnvironment(MMU2::FilamentState::NOT_PRESENT);
    SimulateCommStart(MMU2::mmu2);
    marlinLogSim.log.clear();

    const od3d::load_cancel::Scope scope(true, od3d::load_cancel::Kind::preload);
    static constexpr char cmd[] = "L0";
    IOSimStart({
        MakeInitialQuery(1),

        MakeCommandAccepted(cmd, "FullScreenMsgLoad"),
        MakeQueryResponseProgress(cmd, ProgressCode::FeedingToFinda),
        MakeRegistersCommand(0, 0, 0, 0, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),
        MakeQueryResponseErrorWithMaintenance(cmd, ErrorCode::FINDA_DIDNT_SWITCH_ON),
        MakeFSensorAccepted(0, []() { MMU2::mmu2.GiveUp(); }), // l'appui, lu pendant que l'erreur est à l'écran
    });
    CHECK_FALSE(MMU2::mmu2.load_filament(0));
    CHECK(CountSent("L0") == 1);
    CHECK(std::ranges::count(mockLog.log, "power_off") == 1); // redémarré
    CHECK(MMU2::mmu2.State() == MMU2::xState::Connecting);
}

// Déchargement abandonné depuis l'erreur : le filament est peut-être encore dans la buse, son emplacement reste noté
TEST_CASE("Marlin::MMU2::MMU2 unload given up on an error keeps the loaded slot", "[Marlin][MMU2]") {
    InitEnvironment(MMU2::FilamentState::AT_FSENSOR);
    SimulateCommStart(MMU2::mmu2);
    MMU2::mmu2.RestoreLoadedTool(2);
    marlinLogSim.log.clear();

    const od3d::load_cancel::Scope scope(true, od3d::load_cancel::Kind::load);
    static constexpr char cmd[] = "U0";
    IOSimStart({
        MakeInitialQuery(1),

        MakeCommandAccepted(cmd),
        MakeQueryResponseProgress(cmd, ProgressCode::UnloadingToFinda),
        MakeRegistersCommand(1, 1, 0, 0, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),
        MakeQueryResponseError(cmd, ErrorCode::FINDA_DIDNT_SWITCH_OFF),
        MakeFSensorAccepted(1, []() { MMU2::mmu2.GiveUp(); }),
    });
    CHECK_FALSE(MMU2::mmu2.unload());
    CHECK(CountSent("U0") == 1);
    CHECK(MMU2::mmu2.get_current_tool() == 2);
}

// MMU-1 : déchargement de l'aperçu (M702 W0), « Arrêter l'impression » depuis l'erreur. Kind::error_only : pas d'« Annuler »
// aux étapes (l'impression partirait), mais l'abandon arrête U0, qui repartait sans fin tant que le bourrage durait
TEST_CASE("Marlin::MMU2::MMU2 preview unload given up on an error", "[Marlin][MMU2]") {
    InitEnvironment(MMU2::FilamentState::AT_FSENSOR);
    SimulateCommStart(MMU2::mmu2);
    MMU2::mmu2.RestoreLoadedTool(2);
    marlinLogSim.log.clear();

    const od3d::load_cancel::Scope scope(true, od3d::load_cancel::Kind::error_only);
    CHECK_FALSE(od3d::load_cancel::instance.available());
    REQUIRE(od3d::load_cancel::instance.can_give_up());
    static constexpr char cmd[] = "U0";
    IOSimStart({
        MakeInitialQuery(1),

        MakeCommandAccepted(cmd),
        MakeQueryResponseProgress(cmd, ProgressCode::UnloadingToFinda),
        MakeRegistersCommand(1, 1, 0, 0, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),
        MakeQueryResponseError(cmd, ErrorCode::FINDA_DIDNT_SWITCH_OFF),
        MakeFSensorAccepted(1, []() { MMU2::mmu2.GiveUp(); }),
    });
    CHECK_FALSE(MMU2::mmu2.unload());
    CHECK(CountSent("U0") == 1);
    CHECK(MMU2::mmu2.get_current_tool() == 2);
}

// MMU-3 : « Arrêter l'impression » sur une erreur du déchargement : la file se vide (planner_draining) et le MMU redémarre.
// Le filament est peut-être encore dans la buse : son emplacement reste noté
TEST_CASE("Marlin::MMU2::MMU2 print stopped on an unload error keeps the loaded slot", "[Marlin][MMU2]") {
    InitEnvironment(MMU2::FilamentState::AT_FSENSOR);
    SimulateCommStart(MMU2::mmu2);
    MMU2::mmu2.RestoreLoadedTool(2);
    marlinLogSim.log.clear();

    static constexpr char cmd[] = "U0";
    IOSimStart({
        MakeInitialQuery(1),

        MakeCommandAccepted(cmd),
        MakeQueryResponseProgress(cmd, ProgressCode::UnloadingToFinda),
        MakeRegistersCommand(1, 1, 0, 0, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),
        MakeQueryResponseError(cmd, ErrorCode::FINDA_DIDNT_SWITCH_OFF),
        MakeFSensorAccepted(1, []() { SetPlannerDraining(true); }),
    });
    MMU2::mmu2.unload();
    SetPlannerDraining(false);
    CHECK(CountSent("U0") == 1);
    CHECK(MMU2::mmu2.get_current_tool() == 2);

    MMU2::mmu2.restart_keep_slot();
    CHECK(std::ranges::count(mockLog.log, "power_off") == 1);
    CHECK(MMU2::mmu2.get_current_tool() == 2);
}

namespace od3d::filament_memory {
extern bool print_start;
extern int starts_done;
} // namespace od3d::filament_memory

// 28/12 : « Arrêter » pendant que le premier T sort l'autre filament, avant que le MMU ait commencé : rien ne lui est demandé, ni U
// (le filament est encore dans les roues), ni T (il se chargerait après l'arrêt)
TEST_CASE("Marlin::MMU2::MMU2 print stopped while the start toolchange unloads the previous filament", "[Marlin][MMU2]") {
    namespace fm = od3d::filament_memory;
    InitEnvironment(MMU2::FilamentState::AT_FSENSOR);
    SimulateCommStart(MMU2::mmu2);
    MMU2::mmu2.RestoreLoadedTool(2);
    marlinLogSim.log.clear();
    fm::print_start = true;
    fm::starts_done = 0;

    SetMarlinIsPrinting(true);
    SetPlannerDraining(true);
    CHECK(MMU2::mmu2.tool_change(1));
    SetPlannerDraining(false);
    SetMarlinIsPrinting(false);
    CHECK(CountSent("U0") == 0);
    CHECK(CountSent("T1") == 0);
    CHECK(MMU2::mmu2.logic.plannedRq.code == modules::protocol::RequestMsgCodes::unknown); // ni en attente d'envoi
    CHECK(MMU2::mmu2.get_current_tool() == 2);
    CHECK_FALSE(fm::print_start); // pris une seule fois
    CHECK(fm::starts_done == 0); // une coupure de courant le refait
}

// 28/12 : de même pour un chargement jusqu'à la buse (mesure du PA au départ) et une éjection : l'autre filament est encore dedans
TEST_CASE("Marlin::MMU2::MMU2 print stopped while a load or an eject unloads the previous filament", "[Marlin][MMU2]") {
    InitEnvironment(MMU2::FilamentState::AT_FSENSOR);
    SimulateCommStart(MMU2::mmu2);
    MMU2::mmu2.RestoreLoadedTool(2);
    marlinLogSim.log.clear();
    SetPlannerDraining(true);
    std::ignore = MMU2::mmu2.load_filament_to_nozzle(1);
    CHECK(MMU2::mmu2.logic.plannedRq.code == modules::protocol::RequestMsgCodes::unknown);
    std::ignore = MMU2::mmu2.eject_filament(1);
    CHECK(MMU2::mmu2.logic.plannedRq.code == modules::protocol::RequestMsgCodes::unknown);
    SetPlannerDraining(false);
    CHECK(MMU2::mmu2.get_current_tool() == 2);
}

// Préchargement annulé, puis le MMU signale une erreur : pas de nouvel essai, pas d'écran d'erreur
TEST_CASE("Marlin::MMU2::MMU2 preload cancelled, then an error", "[Marlin][MMU2]") {
    InitEnvironment(MMU2::FilamentState::NOT_PRESENT);
    SimulateCommStart(MMU2::mmu2);
    marlinLogSim.log.clear();

    const od3d::load_cancel::Scope scope(true, od3d::load_cancel::Kind::preload);
    static constexpr char cmd[] = "L0";
    IOSimStart({
        MakeInitialQuery(1),

        MakeCommandAccepted(cmd, "FullScreenMsgLoad"),
        MakeQueryResponseProgress(cmd, ProgressCode::RetractingFromFinda, []() { od3d::load_cancel::instance.request(); }),
        MakeRegistersCommand(0, 0, 0, 0, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),
        MakeQueryResponseError(cmd, ErrorCode::FINDA_DIDNT_SWITCH_OFF),
    });
    CHECK_FALSE(MMU2::mmu2.load_filament(0));
    CHECK(CountSent("L0") == 1);
    CHECK(std::ranges::none_of(mockLog.log, [](const std::string &l) { return l.starts_with("ReportErrorHook"); }));
}

// Chargement jusqu'à la buse annulé pendant la chauffe : aucun T n'est envoyé, rien n'est chargé
TEST_CASE("Marlin::MMU2::MMU2 load to nozzle cancelled while heating", "[Marlin][MMU2]") {
    InitEnvironment(MMU2::FilamentState::NOT_PRESENT);
    SimulateCommStart(MMU2::mmu2);
    SetHotendTargetTemp(215);
    marlinLogSim.log.clear();

    const od3d::load_cancel::Scope scope(true, od3d::load_cancel::Kind::load);
    REQUIRE(od3d::load_cancel::instance.request());
    IOSimStart({
        MakeInitialQuery(1),
    });
    CHECK_FALSE(MMU2::mmu2.load_filament_to_nozzle(0));
    CHECK(CountSent("T0") == 0);
    CHECK(MMU2::mmu2.get_current_tool() == (uint8_t)MMU2::FILAMENT_UNKNOWN); // aucun emplacement chargé
}

// Déchargement annulé pendant la chauffe : aucun U n'est envoyé
TEST_CASE("Marlin::MMU2::MMU2 unload cancelled while heating", "[Marlin][MMU2]") {
    InitEnvironment(MMU2::FilamentState::AT_FSENSOR);
    SimulateCommStart(MMU2::mmu2);
    SetHotendTargetTemp(215);
    marlinLogSim.log.clear();

    const od3d::load_cancel::Scope scope(true, od3d::load_cancel::Kind::load);
    REQUIRE(od3d::load_cancel::instance.request());
    IOSimStart({
        MakeInitialQuery(1),
    });
    MMU2::mmu2.unload();
    CHECK(CountSent("U0") == 0);
}

// Chargement jusqu'à la buse annulé pendant le T : le MMU le finit (il ne sait pas l'arrêter), puis le filament revient à
// la poulie (U0), sans aller dans la buse ; rien n'est chargé
TEST_CASE("Marlin::MMU2::MMU2 load to nozzle cancelled during the toolchange", "[Marlin][MMU2]") {
    InitEnvironment(MMU2::FilamentState::NOT_PRESENT);
    SimulateCommStart(MMU2::mmu2);
    marlinLogSim.log.clear();

    const od3d::load_cancel::Scope scope(true, od3d::load_cancel::Kind::load);
    static constexpr char cmd[] = "T0";
    static constexpr char unload[] = "U0";
    IOSimStart({
        MakeInitialQuery(1),

        MakeCommandAccepted(cmd, "FullScreenMsgLoad"),
        MakeQueryResponseProgress(cmd, ProgressCode::FeedingToFinda, []() { od3d::load_cancel::instance.request(); }),
        MakeRegistersCommand(0, 0, 0, 0, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),
        MakeQueryResponseProgress(cmd, ProgressCode::FeedingToBondtech),
        MakeRegistersCommand(0, 1, 0, 0, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),
        MakeQueryResponseProgress(cmd, ProgressCode::FeedingToFSensor, []() { MMU2::fs = MMU2::FilamentState::AT_FSENSOR; }),
        MakeRegistersCommand(1, 1, 0, 0, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),
        MakeQueryResponseProgress(cmd, ProgressCode::FeedingToNozzle),
        MakeRegistersCommand(1, 1, 0, 0, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),
        MakeQueryResponseProgress(cmd, ProgressCode::DisengagingIdler),
        MakeRegistersCommand(1, 1, 0, 0, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),
        MakeQueryResponseFinishedToolChangeOpt(cmd),

        // l'extrudeur relâche le filament, puis le MMU le ramène à la poulie
        MakeCommandWithoutBeginReport(unload),
        MakeQueryResponseProgress(unload, ProgressCode::UnloadingToFinda, []() { MMU2::fs = MMU2::FilamentState::NOT_PRESENT; }),
        MakeRegistersCommand(0, 1, 0, 0, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),
        MakeQueryResponseProgress(unload, ProgressCode::RetractingFromFinda),
        MakeRegistersCommand(0, 0, 0, 0, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),
        MakeQueryResponseProgress(unload, ProgressCode::DisengagingIdler),
        MakeRegistersCommand(0, 0, 0, 0, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),
        MakeQueryResponseFinishedToolChangeOpt(unload),
        MakeRegistersCommand(0, 0, 0, 0, 0, 0, 360, MMU2::heartBeatPeriod_ms + 1),
    });
    CHECK_FALSE(MMU2::mmu2.load_filament_to_nozzle(0));
    const auto sent = SentRequests();
    const auto t = std::find(sent.begin(), sent.end(), std::string(cmd));
    const auto u = std::find(sent.begin(), sent.end(), std::string(unload));
    CHECK(t != sent.end());
    CHECK(u > t); // le U après le T, une fois le T fini
    CHECK(CountSent(cmd) == 1); // pas de nouvel essai du T
    CHECK(MMU2::mmu2.get_current_tool() == (uint8_t)MMU2::FILAMENT_UNKNOWN);
}
