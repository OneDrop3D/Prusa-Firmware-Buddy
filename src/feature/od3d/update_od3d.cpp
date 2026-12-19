/// @file
#include "update_od3d.hpp"

#include "sleep_od3d.hpp"
#include "store_od3d.hpp"
#include "update_key_od3d.hpp"
#include "update_math_od3d.hpp"
#include "update_signature_od3d.hpp"

#include <atomic>
#include <cstdlib>
#include <fcntl.h>
#include <memory>
#include <sys/stat.h>
#include <unistd.h>
#include <variant>

#include <common/heap.h>
#include <common/http/get_request.hpp>
#include <common/http/httpc.hpp>
#include <common/http/socket_connection_factory.hpp>
#include <common/marlin_vars.hpp>
#include <logging/log.hpp>
#include <marlin_client.hpp>
#include <mbedtls/sha256.h>
#include <option/has_indx.h>
#include <printers.h>
#include <raii/deleter.hpp>
#include <raii/scope_guard.hpp>
#include <state/printer_state.hpp>
#include <timing.h>
#include <transfers/monitor.hpp>
#include <version/version.hpp>

LOG_COMPONENT_DEF(Od3dUpdate, logging::Severity::info);

#if PRINTER_IS_PRUSA_COREONEL()
    #define OD3D_MODEL HAS_INDX() ? "coreonel_indx" : "coreonel"
#else
    #define OD3D_MODEL HAS_INDX() ? "coreone_indx" : "coreone"
#endif

namespace od3d::update {

namespace {

    constexpr const char *host = "od3d-maj.licences-relais-cloudflare.workers.dev";
    constexpr const char *model = OD3D_MODEL;
    constexpr const char *path = "/usb/OD3DMAJ.BBF"; ///< 12 caractères au plus, aucun « S » suivi d'un chiffre (M997)
    constexpr const char *install_gcode = "M997 /usb/OD3DMAJ.BBF";
    constexpr uint8_t timeout_s = 15;
    constexpr size_t block = 4096;

    constexpr uint8_t bit_automatic = 1 << 0;
    constexpr uint8_t bit_beta = 1 << 1;

    std::atomic<State> st_state = State::none;
    std::atomic<uint8_t> st_percent = 0;
    std::array<char, 16> st_version {}; ///< écrite avant de passer à no_usb, downloading ou ready
    std::atomic<bool> asked = false;

    void set_bit(uint8_t bit, bool set) {
        const uint8_t old = od3d_store().od3d_update.get();
        od3d_store().od3d_update.set(uint8_t(set ? old | bit : old & ~bit));
    }

    Printer printer() {
        auto &vars = marlin_vars();
        auto &hotend = vars.active_hotend();
        return {
            // Ni impression, ni question, ni G-code, ni fichier en cours de réception, ni chauffe demandée
            .ready = printer_state::remote_print_ready(true) && !vars.is_processing.get() && !transfers::Monitor::instance.id().has_value()
                && hotend.target_nozzle.get() == 0 && vars.target_bed.get() == 0,
            .asleep = sleep::asleep(),
            .quiet_for_ms = sleep::quiet_ms(),
            .nozzle_c = hotend.temp_nozzle.get(),
            .heatbreak_c = hotend.temp_heatbreak.get(),
            .bed_c = vars.temp_bed.get(),
        };
    }

    bool usb() { return marlin_vars().media_inserted.get() != 0; }

    /// Le téléchargement et la relecture s'arrêtent dès que quelqu'un se sert de l'imprimante
    bool may_go_on() { return usb() && printer().ready; }

    using Buffer = std::unique_ptr<void, FreeDeleter>;

    /// Le fichier de la clé est celui de l'annonce, octet pour octet
    bool on_usb(const Manifest &m, uint8_t *buffer) {
        struct stat info {};
        if (stat(path, &info) != 0 || uint32_t(info.st_size) != m.size) {
            return false;
        }
        const int fd = open(path, O_RDONLY);
        if (fd < 0) {
            return false;
        }
        ScopeGuard close_file = [&] { close(fd); };
        mbedtls_sha256_context sha;
        mbedtls_sha256_init(&sha);
        ScopeGuard free_sha = [&] { mbedtls_sha256_free(&sha); };
        mbedtls_sha256_starts_ret(&sha, 0);
        for (uint32_t done = 0; done < m.size;) {
            const ssize_t n = read(fd, buffer, block);
            if (n <= 0 || !may_go_on()) {
                return false;
            }
            mbedtls_sha256_update_ret(&sha, buffer, size_t(n));
            done += uint32_t(n);
        }
        std::array<uint8_t, 32> hash;
        mbedtls_sha256_finish_ret(&sha, hash.data());
        return hash == m.sha256;
    }

    /// @return l'annonce a été lue (qu'il y ait une version ou non)
    bool check(Manifest &found) {
        st_state = State::checking;
        found = {};
        http::SocketConnectionFactory factory(host, 80, timeout_s);
        http::HttpClient client(factory);
        std::array<char, 40> url;
        snprintf(url.data(), url.size(), "/v1/%s/%s", model, beta() ? "beta" : "stable");
        http::GetRequest request(url.data());
        auto answer = client.send(request);
        auto *response = std::get_if<http::Response>(&answer);
        if (!response || response->status != http::Status::Ok) {
            st_state = State::offline;
            return false;
        }
        std::array<uint8_t, 320> text;
        const auto size = response->read_all(text.data(), text.size());
        if (!std::holds_alternative<size_t>(size)) {
            st_state = State::offline;
            return false;
        }
        const auto m = parse({ reinterpret_cast<const char *>(text.data()), std::get<size_t>(size) }, model);
        if (!m || !signature_ok(m->signed_text, m->signature, public_key)) {
            log_error(Od3dUpdate, "manifest refused");
            st_state = State::failed;
            return false;
        }
        if (int64_t(m->build) <= int64_t(version::project_build_number)) {
            st_state = State::up_to_date;
            return true;
        }
        log_info(Od3dUpdate, "version %s found", m->version.data());
        found = *m;
        found.signed_text = found.signature = {}; // dans text, qui disparaît
        st_version = found.version;
        return true;
    }

    /// @return le fichier est sur la clé, relu et bon
    bool download(const Manifest &m) {
        const Buffer memory(malloc_fallible(block));
        uint8_t *buffer = static_cast<uint8_t *>(memory.get());
        if (!buffer) {
            return false;
        }
        st_percent = 0;
        st_state = State::downloading;
        if (on_usb(m, buffer)) {
            return true; // déjà téléchargé avant un redémarrage
        }
        http::SocketConnectionFactory factory(host, 80, timeout_s);
        http::HttpClient client(factory);
        std::array<char, 40> url;
        snprintf(url.data(), url.size(), "/v1/%s/%s/bbf", model, beta() ? "beta" : "stable");
        http::GetRequest request(url.data());
        auto answer = client.send(request);
        auto *response = std::get_if<http::Response>(&answer);
        if (!response || response->status != http::Status::Ok || response->content_length() != m.size) {
            return false;
        }
        {
            const int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0666);
            if (fd < 0) {
                return false;
            }
            ScopeGuard close_file = [&] { close(fd); };
            for (uint32_t done = 0; done < m.size;) {
                const auto n = response->read_body(buffer, block);
                const size_t *size = std::get_if<size_t>(&n);
                if (!size || *size == 0 || !may_go_on() || write(fd, buffer, *size) != ssize_t(*size)) {
                    return false;
                }
                done += uint32_t(*size);
                st_percent = uint8_t(uint64_t(done) * 100 / m.size);
            }
        }
        return on_usb(m, buffer);
    }

    /// Relu une dernière fois : la clé a pu être changée depuis. M997 redémarre aussitôt
    bool install(const Manifest &m) {
        const Buffer memory(malloc_fallible(block));
        if (!memory || !on_usb(m, static_cast<uint8_t *>(memory.get()))) {
            return false;
        }
        const Printer p = printer();
        if (!p.ready || !is_cold(p)) {
            return true; // quelqu'un vient de s'en servir : au prochain tour
        }
        od3d_store().od3d_update_tried.set(m.build);
        log_info(Od3dUpdate, "installing %s", m.version.data());
        (void)marlin_client::gcode_try(install_gcode);
        return true;
    }

} // namespace

Status status() {
    Status s { .state = st_state.load(), .percent = st_percent.load() };
    if (s.state == State::no_usb || s.state == State::downloading || s.state == State::ready) {
        s.version = st_version;
    }
    return s;
}

bool automatic() {
    return od3d_store().od3d_update.get() & bit_automatic;
}
void set_automatic(bool set) {
    set_bit(bit_automatic, set);
}
bool beta() {
    return od3d_store().od3d_update.get() & bit_beta;
}
void set_beta(bool set) {
    set_bit(bit_beta, set);
}

void ask() {
    asked = true;
}

void network_step() {
    if constexpr (!has_key) {
        return;
    }
    static Schedule schedule;
    static Manifest found;
    static uint32_t on_usb_build = 0;
    static bool wanted = false; ///< demandée à l'écran : installée sans attendre les 10 minutes
    static bool restarted = true;

    const uint32_t tried = od3d_store().od3d_update_tried.get();
    if (restarted && usb()) {
        restarted = false;
        if (tried == uint32_t(version::project_build_number)) {
            unlink(path); // installée : sa copie ne sert plus
        } else if (tried > uint32_t(version::project_build_number)) {
            st_state = State::failed; // refusée au redémarrage : plus tentée seule
        }
    }

    const bool now_asked = asked.exchange(false);
    wanted |= now_asked;
    if (automatic() ? schedule.due(ticks_ms(), sleep::asleep()) || now_asked : now_asked) {
        if (!check(found)) {
            schedule.failed();
        }
        if (!found.build) {
            wanted = false;
        }
    }
    if (!found.build || !(automatic() || wanted)) {
        return;
    }
    if (!usb()) {
        on_usb_build = 0;
        st_state = State::no_usb;
        return;
    }
    const Printer p = printer();
    if (on_usb_build != found.build) {
        if (!p.ready) {
            return;
        }
        if (!download(found)) {
            // Interrompue parce qu'on se sert de l'imprimante : reprise quand elle est libre ; sinon, à la prochaine recherche
            if (may_go_on()) {
                st_state = State::failed;
                found = {};
                wanted = false;
            }
            return;
        }
        on_usb_build = found.build;
    }
    st_state = State::ready;
    if (wanted ? p.ready && is_cold(p) : may_install(p, found.build, tried)) {
        wanted = false;
        if (!install(found)) {
            on_usb_build = 0; // le fichier n'est plus le bon
        }
    }
}

} // namespace od3d::update
