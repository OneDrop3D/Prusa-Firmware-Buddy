/// La LittleFS du dépôt sur une W25X simulée (1980 blocs de 4 Ko), réglée comme littlefs_flash_device.hpp
#pragma once

extern "C" {
#include <lfs.h>
}

#include <cstdint>
#include <cstring>
#include <vector>

struct LfsSim {
    static constexpr lfs_size_t block = 4096, blocks = 1980;
    std::vector<uint8_t> flash = std::vector<uint8_t>(block * blocks, 0xff);
    long reads = 0, erases = 0;
    long programs_left = -1; ///< coupure de courant : au-delà, plus rien ne s'écrit (-1 : jamais)
    bool dead = false; ///< tout effacement échoue
    lfs_t lfs {};
    lfs_config config {};

    explicit LfsSim(lfs_size_t metadata_max = 1024) {
        config.context = this;
        config.read = [](const lfs_config *c, lfs_block_t b, lfs_off_t off, void *to, lfs_size_t size) {
            LfsSim &s = *static_cast<LfsSim *>(c->context);
            ++s.reads;
            memcpy(to, &s.flash[b * block + off], size);
            return 0;
        };
        config.prog = [](const lfs_config *c, lfs_block_t b, lfs_off_t off, const void *from, lfs_size_t size) {
            LfsSim &s = *static_cast<LfsSim *>(c->context);
            for (lfs_size_t i = 0; i < size && s.programs_left != 0; ++i) {
                s.flash[b * block + off + i] &= static_cast<const uint8_t *>(from)[i];
                s.programs_left -= s.programs_left > 0;
            }
            return s.programs_left == 0 ? int(LFS_ERR_IO) : 0;
        };
        config.erase = [](const lfs_config *c, lfs_block_t b) {
            LfsSim &s = *static_cast<LfsSim *>(c->context);
            if (s.programs_left == 0 || s.dead) {
                return int(LFS_ERR_IO);
            }
            ++s.erases;
            memset(&s.flash[b * block], 0xff, block);
            return 0;
        };
        config.sync = [](const lfs_config *) { return 0; };
        config.read_size = config.prog_size = 1;
        config.block_size = block;
        config.block_count = blocks;
        config.block_cycles = 500;
        config.cache_size = 512;
        config.lookahead_size = 256;
        config.metadata_max = metadata_max;
        lfs_format(&lfs, &config);
        lfs_mount(&lfs, &config);
    }
    ~LfsSim() { lfs_unmount(&lfs); }
    LfsSim(const LfsSim &) = delete;
    LfsSim &operator=(const LfsSim &) = delete;

    /// Redémarrage, avec une autre version du firmware au besoin
    int remount(lfs_size_t metadata_max) {
        lfs_unmount(&lfs);
        config.metadata_max = metadata_max;
        return lfs_mount(&lfs, &config);
    }
};
