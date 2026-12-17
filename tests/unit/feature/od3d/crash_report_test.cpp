// OneDrop3D : la dernière erreur telle qu'elle sort de l'imprimante, dans OD3D_ERR.TXT et par PrusaLink
// (doc/od3d/ERREURS.md § 5)
#include <link_content/od3d_error_json.h>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstring>
#include <string>

using namespace od3d;
using crash_dump::MsgType;

namespace {

crash::Report report() {
    crash::Report r {};
    r.id = 123457;
    r.time = 1797516180; // 2026-12-17 14:03 UTC
    r.type = MsgType::BSOD;
    r.code = crash::code_our_file;
    strcpy(r.title, "screen_home_od3d.cpp:120");
    strcpy(r.message, "bad \"name\" in C:\\x");
    strcpy(r.version, "9.1.0+17900.OD3D.52");
    r.model = "CORE One";
    return r;
}

std::string text(const crash::Report &r, time_t local) {
    std::array<char, crash::text_size> buffer;
    StringBuilder sb(buffer);
    crash::write_text(sb, r, local);
    REQUIRE(sb.is_ok());
    return sb.str();
}

/// Le JSON rendu par morceaux de size octets, comme les paquets de la pile réseau
std::string json_by(const crash::Report &r, size_t size) {
    std::string out;
    size_t resume_point = 0;
    for (int i = 0; i < 100; ++i) {
        std::vector<uint8_t> buffer(size);
        size_t rest = size;
        json::JsonOutput output(buffer.data(), rest, resume_point);
        const json::JsonResult result = nhttp::link_content::render_error_json(r, resume_point, output);
        REQUIRE(result != json::JsonResult::Abort);
        out.append(reinterpret_cast<const char *>(buffer.data()), size - rest);
        if (result == json::JsonResult::Complete) {
            return out;
        }
    }
    FAIL("JSON sans fin");
    return {};
}

} // namespace

TEST_CASE("crash report: the paragraph of OD3D_ERR.TXT") {
    crash::Report r = report();
    CHECK(text(r, r.time + 3600)
        == "=== OneDrop3D error 60901 ===\n"
           "Date: 2026-12-17 15:03\n"
           "Type: BSOD\n"
           "Title: screen_home_od3d.cpp:120\n"
           "Message: bad \"name\" in C:\\x\n"
           "Firmware: 9.1.0+17900.OD3D.52\n"
           "Printer: CORE One\n"
           "Id: 123457\n"
           "Help: https://onedrop3d.github.io/e/#60901\n\n");
    r.time = 0; // heure jamais réglée
    r.type = MsgType::RSOD;
    r.code = 31204;
    const std::string red = text(r, 3600);
    CHECK(red.find("Date: unknown\n") != red.npos);
    CHECK(red.find("Help: https://prusa.io/31204\n") != red.npos);
}

TEST_CASE("crash report: the longest paragraph fits in its buffer") {
    crash::Report r = report();
    r.type = MsgType::STACK_OVF;
    r.id = 0xffffffff;
    memset(r.title, 'x', sizeof(r.title) - 1);
    memset(r.message, 'x', sizeof(r.message) - 1);
    memset(r.version, 'x', sizeof(r.version) - 1);
    r.model = "CORE One+ Gen2 INDX plus";
    CHECK(text(r, r.time).size() < crash::text_size);
}

TEST_CASE("crash report: the JSON of PrusaLink, quotes included, whatever the packet size") {
    const std::string expected = R"({"id":123457,"time":1797516180,"type":"BSOD","code":60901,"title":"screen_home_od3d.cpp:120",)"
                                 R"("message":"bad \"name\" in C:\\x","version":"9.1.0+17900.OD3D.52","model":"CORE One"})";
    CHECK(json_by(report(), 1000) == expected);
    CHECK(json_by(report(), 60) == expected);
}

TEST_CASE("crash report: only real errors are reported") {
    CHECK(crash::reportable(MsgType::RSOD));
    CHECK(crash::reportable(MsgType::BSOD));
    CHECK(crash::reportable(MsgType::IWDGW));
    CHECK(crash::reportable(MsgType::STACK_OVF));
    CHECK(!crash::reportable(MsgType::FACTORY_RESET));
    CHECK(!crash::reportable(MsgType::FATAL_WARNING));
    CHECK(!crash::reportable(MsgType::EMPTY));
}
