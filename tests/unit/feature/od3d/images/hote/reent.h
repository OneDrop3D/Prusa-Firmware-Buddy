#pragma once
// newlib, réduit à ce que libsysbase et les pilotes de fichiers de l'imprimante demandent
#include <errno.h>
#include <stddef.h>
#include <sys/types.h>
#include <time.h>
struct _reent {
    int _errno;
};
#ifdef __cplusplus
extern "C" {
#endif
extern struct _reent banc_reent;
#ifdef __cplusplus
}
#endif
#define _REENT (&banc_reent)
// newlib : errno est celui de _reent (readdir et LazyDirView en dépendent)
#undef errno
#define errno (banc_reent._errno)
typedef int _LOCK_T;
typedef int _LOCK_RECURSIVE_T;
#define __LOCK_INIT(c, n) c int n
#define __lock_acquire(l) (void)(l)
#define __lock_release(l) (void)(l)
