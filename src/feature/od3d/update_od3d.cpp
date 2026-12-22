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
#include <option/has_door_sensor.h>
#include <option/has_indx.h>
#include <printers.h>
#include <raii/deleter.hpp>
#include <raii/scope_guard.hpp>
#include <state/printer_state.hpp>
#include <timing.h>
#include <transfers/monitor.hpp>
#include <version/version.hpp>
#if HAS_DOOR_SENSOR()
    #include <buddy/door_sensor.hpp>
#endif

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
    constexpr uint32_t download_timeout_ms = 15u * 60'000;

    constexpr uint8_t bit_automatic = 1 << 0;
    constexpr uint8_t bit_beta = 1 << 1;

    std::atomic<State> st_state = State::none;
    std::atomic<uint8_t> st_percent = 0;
    std::array<char, 16> st_version {}; ///< écrite avant de passer à found ou plus loin
    std::atomic<bool> started = false;
    std::atomic<bool> look_asked = false;
    std::atomic<bool> install_asked = false;
    std::atomic<bool> installing = false; ///< « Installer » confirmé à l'écran ; écrit par le fil réseau
    std::atomic<bool> forget_asked = false;
    std::atomic<bool> channel_changed = false;

    uint32_t own_release() { return release_of(version::project_version_full); }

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
#if HAS_DOOR_SENSOR()
            .door_open = buddy::door_sensor().state() == buddy::DoorSensor::State::door_open,
#endif
            .quiet_for_ms = sleep::quiet_ms(),
            .nozzle_c = hotend.temp_nozzle.get(),
#if HAS_TEMP_HEATBREAK
            .heatbreak_c = hotend.temp_heatbreak.get(),
#endif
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
        http::SocketConnectionFactory factory(host, 80, timeout_s);
        http::HttpClient client(factory);
        std::array<char, 40> url;
        snprintf(url.data(), url.size(), "/v1/%s/%s", model, beta() ? "beta" : "stable");
        http::GetRequest request(url.data());
        auto answer = client.send(request);
        auto *response = std::get_if<http::Response>(&answer);
        if (response && response->status == http::Status::NotFound) {
            st_state = State::up_to_date; // dernière version sortie sans annonce : rien à proposer
            found = {};
            return true;
        }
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
            st_state = State::refused;
            return false;
        }
        if (!newer(*m, own_release(), uint32_t(version::project_build_number))) {
            st_state = State::up_to_date;
            found = {};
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
                st_state = State::usb_error; // REGL-23
                return false;
            }
            ScopeGuard close_file = [&] { close(fd); };
            const uint32_t start_ms = ticks_ms();
            for (uint32_t done = 0; done < m.size;) {
                const auto n = response->read_body(buffer, block);
                const size_t *size = std::get_if<size_t>(&n);
                if (!size || *size == 0 || ticks_ms() - start_ms > download_timeout_ms || !may_go_on()) {
                    return false;
                }
                if (write(fd, buffer, *size) != ssize_t(*size)) {
                    st_state = State::usb_error; // REGL-23 : clé pleine ou protégée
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
        if (!free_and_cold() || forget_asked) {
            return true; // quelqu'un vient de s'en servir, ou y renonce : au prochain tour
        }
        const uint32_t before = od3d_store().od3d_update_tried.get();
        od3d_store().od3d_update_tried.set(m.release); // avant : M997 redémarre aussitôt
        log_info(Od3dUpdate, "installing %s", m.version.data());
        if (marlin_client::gcode_try(install_gcode) != marlin_client::GcodeTryResult::Submitted) {
            od3d_store().od3d_update_tried.set(before); // file pleine : au prochain tour
        }
        return true;
    }

} // namespace

Status status() {
    Status s { .state = st_state.load(), .percent = st_percent.load() };
    if (s.state >= State::found && s.state <= State::ready) {
        s.version = st_version;
        s.asked = (installing || install_asked) && !forget_asked;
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
    channel_changed = true;
}

void look() {
    look_asked = true;
}
void install_now() {
    forget_asked = false;
    install_asked = true;
}
void forget_install() {
    forget_asked = true;
}
bool free_and_cold() {
    const Printer p = printer();
    return p.ready && is_cold(p);
}
void start() {
    started = true;
}

void network_step() {
    if constexpr (!has_key) {
        return;
    }
    if (!started) {
        return;
    }
    static Schedule schedule;
    static Manifest found;
    static uint32_t on_usb_release = 0;
    static bool restarted = true;

    if (restarted) {
        // La version en place compte comme tentée : la quitter à la main pour une plus ancienne ne la fait pas revenir seule
        if (own_release() > od3d_store().od3d_update_tried.get()) {
            od3d_store().od3d_update_tried.set(own_release());
        }
        if (usb()) {
            restarted = false;
            if (own_release() && own_release() == od3d_store().od3d_update_tried.get()) {
                unlink(path); // installée : sa copie ne sert plus
            }
        }
    }

    if (channel_changed.exchange(false)) {
        found = {}; // une bêta prête ne s'installe pas après avoir coupé les bêta
        unlink(path); // REGL-9 : ni proposée par le bootloader au démarrage suivant
        on_usb_release = 0;
        installing = false;
        st_state = State::none;
    }
    if (forget_asked.exchange(false)) {
        install_asked = installing = false;
    }
    const bool look_now = look_asked.exchange(false);
    // Rien pendant une impression : un relais injoignable bloquerait Connect
    if (!marlin_client::is_printing() && (look_now || (!installing && automatic() && schedule.due(ticks_ms(), sleep::asleep())))) {
        if (check(found)) {
            schedule.succeeded();
        } else {
            schedule.failed();
        }
    }
    if (!found.build) {
        installing = false;
        return;
    }

    const uint32_t tried = od3d_store().od3d_update_tried.get();
    const bool alone = automatic() && own_release() && found.release > tried;
    const Printer p = printer();
    // FLASH-3 : gardée pendant une chauffe (la question promet « dès qu'elle est froide ») ; une impression l'annule
    installing = (installing || install_asked.exchange(false)) && !marlin_client::is_printing();
    if (!alone && !installing) { // STY-8 : « Chercher maintenant » annonce, le téléchargement attend « Installer »
        st_state = State::manual;
        return;
    }
    if (!usb()) {
        on_usb_release = 0;
        st_state = State::no_usb;
        return;
    }
    if (on_usb_release != found.release) {
        if (!p.ready) {
            st_state = State::found;
            return;
        }
        if (download(found)) {
            on_usb_release = found.release;
            st_state = alone || installing ? State::ready : State::manual; // STYLO-9 : « Installer » confirmé, elle attend
        } else if (may_go_on()) { // sinon interrompu parce qu'on se sert de l'imprimante : repris quand elle est libre
            unlink(path);
            if (st_state != State::usb_error) { // REGL-23 : la cause reste dite
                st_state = State::failed;
            }
            found = {};
        } else {
            st_state = State::found;
        }
        return; // un tour de Connect avant d'installer : un ordre a pu arriver
    }
    st_state = alone || installing ? State::ready : State::manual;
    if (installing ? p.ready && is_cold(p) : alone && may_install(p, found.release, own_release(), tried)) {
        if (!install(found)) {
            on_usb_release = 0; // le fichier n'est plus le bon
        }
    }
}

} // namespace od3d::update
