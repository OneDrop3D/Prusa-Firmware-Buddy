#pragma once
#include <cmsis_os.h>
/// Les piles des tâches sont en CCM sur la carte : ici, une adresse de la pile compte pour de la CCM (hote.cpp)
bool banc_in_stack(const void *address);
template <class T>
bool can_be_used_by_dma(T *address) {
    return !banc_in_stack(address);
}
