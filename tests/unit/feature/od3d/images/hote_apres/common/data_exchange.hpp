#pragma once
// La petite mémoire qui survit à un redémarrage
namespace data_exchange {
inline bool thumb_guard = false;
inline bool is_thumb_guard_set() { return thumb_guard; }
inline void set_thumb_guard(bool on) { thumb_guard = on; }
} // namespace data_exchange
