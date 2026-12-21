#pragma once
#include <cstdint>
#include <cstring>
using U = uint32_t;
using I = int32_t;
using L = int64_t;
using Q = uint64_t;
extern U r[16], v[64];
extern unsigned char mem[67108864];
extern bool N, Z, C, V;
extern U recent[256], cursor;
void call(U);
U impactDrawScale(U object, U scale);
[[noreturn]] void fail(U);
inline unsigned char *spanAt(U a, U n) {
    if (n > sizeof(mem) || a > sizeof(mem) - n)
        fail(a);
    return mem + a;
}
inline U &M(U a) {
    if (a > sizeof(mem) - 4)
        fail(a);
    return *(U *)(mem + a);
}
inline uint16_t &H(U a) {
    if (a > sizeof(mem) - 2)
        fail(a);
    return *(uint16_t *)(mem + a);
}
inline uint8_t &B(U a) {
    if (a >= sizeof(mem))
        fail(a);
    return mem[a];
}
inline U nz(U x) {
    Z = x == 0;
    N = I(x) < 0;
    return x;
}
inline U plus32(U x, U y) {
    U z = x + y;
    C = z < x;
    V = I((x ^ z) & (y ^ z)) < 0;
    return nz(z);
}
inline U minus32(U x, U y) {
    U z = x - y;
    C = x >= y;
    V = I((x ^ y) & (x ^ z)) < 0;
    return nz(z);
}
inline U lsl(U x, U y) { return (y & 255) < 32 ? x << (y & 31) : 0; }
inline U lsr(U x, U y) { return (y & 255) < 32 ? x >> (y & 31) : 0; }
inline U asr(U x, U y) { return I(x) >> ((y & 255) < 32 ? y & 31 : 31); }
inline float &F(int i) { return *(float *)&v[i]; }
inline double &D(int i) { return *(double *)&v[i]; }
inline U wide(U &lo, U &hi, Q x) {
    lo = x;
    hi = x >> 32;
    return lo;
}
bool graphics(U);
void sound(int);
void music(int, bool loop = true);
void mute(bool);
void shutdownAudio();
