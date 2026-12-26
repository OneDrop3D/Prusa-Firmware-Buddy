/// @file
/// Fonctions de newlib sans ce que l'imprimante n'emploie jamais (15 Ko de flash). L'éditeur de liens prend celles-ci à la
/// place de celles de libc.a et de libm.a (même nom). Compilé sans LTO ni contraction en FMA (CMakeLists.txt).
/// - sin, cos, tan : la réduction modulo pi/2 à précision multiple des très grands angles et ses tables ; exp : ses cas
///   spéciaux. Mêmes opérations dans le même ordre, donc mêmes bits
/// - strtod, strtof : l'arithmétique à précision multiple, les nombres hexadécimaux, « inf » et « nan » (non lus)
/// - hypot : l'échelle des nombres de plus de 1e150
/// - int64_t vers float (libgcc) : l'addition de float émulée, rangée dans le même fichier, alors que la puce a la sienne
/// Si l'éditeur de liens refuse deux fonctions du même nom : du code neuf tire le fichier de newlib (strtold, sscanf("%f")...)

#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>

typedef union {
    double d;
    uint64_t u;
} Double;

typedef union {
    float f;
    uint32_t u;
} Float;

static uint32_t high(double x) {
    return (uint32_t)(((Double) { .d = x }).u >> 32);
}

/// x = n·pi/2 + y[0] + y[1] ; rend n (sin, cos et tan n'en lisent que les 2 derniers bits)
/// shortcut: au-delà de 2^19·pi/2 (823 000 rad) la précision baisse, et sin(3e9) rend n'importe quoi ; personne n'y va
int32_t __ieee754_rem_pio2(double x, double *y) {
    static const double part[3][2] = {
        // pi/2 par tranches de 33 bits, et ce qui reste après chacune
        { 1.57079632673412561417e+00, 6.07710050650619224932e-11 },
        { 6.07710050630396597660e-11, 2.02226624879595063154e-21 },
        { 2.02226624871116645580e-21, 8.47842766036889956997e-32 },
    };
    const double t = __builtin_fabs(x);
    const int32_t n = (int32_t)(t * 6.36619772367581382433e-01 + 0.5);
    const double fn = n;
    double r = t - fn * part[0][0];
    double w = fn * part[0][1];
    // Trop de bits perdus par la soustraction : une tranche de plus. Seuils de newlib, qui ne regarde que si x ressemble à
    // n·pi/2 (mot de poids fort) quand n < 32
    if (n >= 32 || high(t) == high(fn * 1.57079632679489655800e+00)) {
        for (int i = 1; i < 3 && (int)(high(t) >> 20) - (int)(high(r - w) >> 20 & 0x7ff) > (i == 1 ? 16 : 49); ++i) {
            const double before = r;
            w = fn * part[i][0];
            r = before - w;
            w = fn * part[i][1] - ((before - r) - w);
        }
    }
    y[0] = r - w;
    y[1] = (r - y[0]) - w;
    if (x < 0) {
        y[0] = -y[0];
        y[1] = -y[1];
        return -n;
    }
    return n;
}

int32_t __ieee754_rem_pio2f(float x, float *y) {
    static const float part[3][2] = {
        // pi/2 par tranches de 17 bits
        { 1.5707855225e+00f, 1.0804334124e-05f },
        { 1.0804273188e-05f, 6.0770999344e-11f },
        { 6.0770943833e-11f, 6.1232342629e-17f },
    };
    const Float t = { .f = __builtin_fabsf(x) };
    if (t.u > 0x43490f80) { // plus de 2^7·pi/2 : en double, plus juste et plus rapide que les tables de newlib
        double d[2];
        const int32_t n = __ieee754_rem_pio2(x, d);
        y[0] = (float)d[0];
        y[1] = (float)(d[0] - y[0]);
        return n;
    }
    const int32_t n = (int32_t)__builtin_fmaf(t.f, 6.3661980629e-01f, 0.5f);
    const float fn = (float)n;
    float r = t.f - fn * part[0][0];
    float w = fn * part[0][1];
    const Float near = { .f = fn * 1.57079637e+00f };
    if (n >= 32 || !((near.u ^ t.u) >> (n == 1 ? 4 : 8))) {
        for (int i = 1; i < 3; ++i) {
            const Float left = { .f = r - w };
            if ((int)(t.u >> 23) - (int)(left.u >> 23 & 0xff) <= (i == 1 ? 8 : 25)) {
                break;
            }
            const float before = r;
            w = fn * part[i][0];
            r = before - w;
            w = __builtin_fmaf(fn, part[i][1], -((before - r) - w));
        }
    }
    y[0] = r - w;
    y[1] = (r - y[0]) - w;
    if (x < 0) {
        y[0] = -y[0];
        y[1] = -y[1];
        return -n;
    }
    return n;
}

double exp(double x) {
    if (!(x > -708.0)) {
        return x != x ? x : 0; // moins de 3e-308 (newlib : les nombres dénormalisés, inutiles ici)
    }
    if (x > 7.09782712893383973096e+02) {
        return HUGE_VAL;
    }
    const int k = (int)(x * 1.44269504088896338700e+00 + (x < 0 ? -0.5 : 0.5));
    const double hi = x - k * 6.93147180369123816490e-01;
    const double lo = k * 1.90821492927058770002e-10;
    const double r = hi - lo;
    const double t = r * r;
    const double c = r - t * (1.66666666666666019037e-01 + t * (-2.77777777770155933842e-03 + t * (6.61375632143793436117e-05 + t * (-1.65339022054652515390e-06 + t * 4.13813679705723846039e-08))));
    Double y = { .d = 1.0 - ((lo - (r * c) / (2.0 - c)) - hi) };
    y.u += (uint64_t)(int64_t)k << 52;
    return y.d;
}

float __aeabi_ul2f(uint64_t x) {
    float unit = 1;
    for (; x >> 32; unit *= 2) {
        x = x >> 1 | (x & 1); // un bit perdu reste collé au dernier : un seul arrondi, celui de la conversion
    }
    return (float)(uint32_t)x * unit;
}

float __aeabi_l2f(int64_t x) {
    return x < 0 ? -__aeabi_ul2f(-(uint64_t)x) : __aeabi_ul2f((uint64_t)x);
}

double hypot(double x, double y) {
    return sqrt(x * x + y * y);
}

/// Au bit près jusqu'à 15 chiffres et 10^±22 : une seule opération arrondit. Au-delà, juste à 1e-15 près
double strtod(const char *text, char **end) {
    const char *p = text;
    while (*p == ' ' || (unsigned)(*p - '\t') < 5) {
        ++p;
    }
    const bool negative = *p == '-';
    if (negative || *p == '+') {
        ++p;
    }
    uint64_t digits = 0;
    int exponent = 0;
    bool any = false, point = false;
    for (;; ++p) {
        const unsigned digit = (unsigned)(*p - '0');
        if (digit < 10) {
            any = true;
            if (digits >> 60) { // 18 chiffres retenus : les suivants ne comptent plus que pour l'ordre de grandeur
                exponent += !point;
            } else {
                digits = digits * 10 + digit;
                exponent -= point;
            }
        } else if (*p == '.' && !point) {
            point = true;
        } else {
            break;
        }
    }
    if (!any) {
        if (end) {
            *end = (char *)text;
        }
        return 0;
    }
    if ((*p | 0x20) == 'e') {
        const char *q = p + 1;
        const bool below = *q == '-';
        if (below || *q == '+') {
            ++q;
        }
        int e = 0;
        for (; (unsigned)(*q - '0') < 10; p = ++q) {
            e = e < 1000 ? e * 10 + (*q - '0') : e;
        }
        exponent += below ? -e : e;
    }
    if (end) {
        *end = (char *)p;
    }
    double value = (double)digits;
    if (digits) {
        double power = 1;
        for (int i = abs(exponent); i > 0; --i) {
            power *= 10;
        }
        value = exponent < 0 ? value / power : value * power;
    }
    return negative ? -value : value;
}

float strtof(const char *text, char **end) {
    return (float)strtod(text, end);
}
