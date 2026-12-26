/// @file
/// OneDrop3D : std::atomic sans barrière matérielle (dmb).
///
/// La carte n'a qu'un cœur (Cortex-M4), qui garde l'ordre de ses accès : entre deux tâches, ou avec une interruption, il
/// suffit que le compilateur garde le sien. GCC met un dmb avant et après chaque accès à une variable atomique et, la
/// fonction devenant trop longue pour être recopiée sur place, l'appelle : environ 9 Ko de flash, et des cycles dans les
/// interruptions des moteurs. std::atomic_thread_fence garde son dmb.
///
/// La bibliothèque standard inclut <bits/atomic_base.h> : ce fichier est trouvé d'abord (include_directories), puis le sien.
#pragma once
#pragma GCC system_header

#ifdef __ARM_ARCH_7EM__
    #define OD3D_ORDER(order)    ((order) != __ATOMIC_RELAXED ? __atomic_signal_fence(__ATOMIC_SEQ_CST) : void())
    #define OD3D_DO(order, ...)  ({ OD3D_ORDER(order); __VA_ARGS__; OD3D_ORDER(order); })
    #define OD3D_GET(order, ...) ({ OD3D_ORDER(order); auto od3d_value = __VA_ARGS__; OD3D_ORDER(order); od3d_value; })

    #define __atomic_load_n(from, order)             OD3D_GET(order, __atomic_load_n(from, __ATOMIC_RELAXED))
    #define __atomic_load(from, to, order)           OD3D_DO(order, __atomic_load(from, to, __ATOMIC_RELAXED))
    #define __atomic_store_n(to, value, order)       OD3D_DO(order, __atomic_store_n(to, value, __ATOMIC_RELAXED))
    #define __atomic_store(to, from, order)          OD3D_DO(order, __atomic_store(to, from, __ATOMIC_RELAXED))
    #define __atomic_exchange_n(at, value, order)    OD3D_GET(order, __atomic_exchange_n(at, value, __ATOMIC_RELAXED))
    #define __atomic_exchange(at, value, old, order) OD3D_DO(order, __atomic_exchange(at, value, old, __ATOMIC_RELAXED))
    #define __atomic_compare_exchange_n(at, expected, value, weak, done, failed) \
        OD3D_GET((done) | (failed), __atomic_compare_exchange_n(at, expected, value, weak, __ATOMIC_RELAXED, __ATOMIC_RELAXED))
    #define __atomic_compare_exchange(at, expected, value, weak, done, failed) \
        OD3D_GET((done) | (failed), __atomic_compare_exchange(at, expected, value, weak, __ATOMIC_RELAXED, __ATOMIC_RELAXED))
    #define __atomic_test_and_set(at, order)     OD3D_GET(order, __atomic_test_and_set(at, __ATOMIC_RELAXED))
    #define __atomic_clear(at, order)            OD3D_DO(order, __atomic_clear(at, __ATOMIC_RELAXED))
    #define __atomic_fetch_add(at, value, order) OD3D_GET(order, __atomic_fetch_add(at, value, __ATOMIC_RELAXED))
    #define __atomic_fetch_sub(at, value, order) OD3D_GET(order, __atomic_fetch_sub(at, value, __ATOMIC_RELAXED))
    #define __atomic_fetch_and(at, value, order) OD3D_GET(order, __atomic_fetch_and(at, value, __ATOMIC_RELAXED))
    #define __atomic_fetch_or(at, value, order)  OD3D_GET(order, __atomic_fetch_or(at, value, __ATOMIC_RELAXED))
    #define __atomic_fetch_xor(at, value, order) OD3D_GET(order, __atomic_fetch_xor(at, value, __ATOMIC_RELAXED))
    #define __atomic_add_fetch(at, value, order) OD3D_GET(order, __atomic_add_fetch(at, value, __ATOMIC_RELAXED))
    #define __atomic_sub_fetch(at, value, order) OD3D_GET(order, __atomic_sub_fetch(at, value, __ATOMIC_RELAXED))
    #define __atomic_and_fetch(at, value, order) OD3D_GET(order, __atomic_and_fetch(at, value, __ATOMIC_RELAXED))
    #define __atomic_or_fetch(at, value, order)  OD3D_GET(order, __atomic_or_fetch(at, value, __ATOMIC_RELAXED))
    #define __atomic_xor_fetch(at, value, order) OD3D_GET(order, __atomic_xor_fetch(at, value, __ATOMIC_RELAXED))
#endif

#include_next <bits/atomic_base.h>
