/// @file
/// Nos fonctions sous un autre nom, pour les comparer à celles du PC. Après les en-têtes : renommées avant (-D), exp et hypot
/// n'y ont plus leur déclaration vectorielle de glibc (__DECL_SIMD_exp), et l'essai ne se compile pas sous Linux.
#include <math.h>
#include <stdlib.h>
#define exp    od3d_exp
#define hypot  od3d_hypot
#define strtod od3d_strtod
#define strtof od3d_strtof
