/* fd_prelude.h: the types and helpers of fast-decomp's C-like output (docs/internals/EMIT.md).
 *
 * The dialect is C as gcc compiles it for x86-64 with -fwrapv -fno-strict-aliasing: arithmetic
 * on a printed type is modular, a conversion to a signed type keeps the low bits, `>>` of a
 * negative value is arithmetic. With this header, emitted functions that use only scalar
 * integer operations compile; the integer helpers are checked against the IR's semantics by
 * fd-emit's tests (compiled and run on random inputs). Float helpers follow the IR's
 * definitions but are not executed by those tests; lane-wise (`v_*`) and wider-than-128-bit
 * operations are named in the text but not defined here.
 *
 * Every helper is exact on all inputs: shift counts at or above the width, the most negative
 * value, zero operands of bit counts. Helpers named with a width (`rol32`) take and return
 * values of that width; the `_w` forms take values of a width C has no type for in a wider
 * container, with the width as last argument, and return the exact zero-extended result.
 */
#ifndef FD_PRELUDE_H
#define FD_PRELUDE_H

/* Only headers that declare no function: decompiled functions may be named like libc's. */
#include <stdbool.h>
#include <stdint.h>

/* <stddef.h>'s null pointer constant (<stddef.h> declares no function either). */
#include <stddef.h>

typedef unsigned __int128 uint128_t;
typedef __int128 int128_t;
typedef uint64_t v128_t __attribute__((vector_size(16)));
typedef uint64_t v128_u __attribute__((vector_size(16), aligned(1)));
typedef uint32_t v4u32_t __attribute__((vector_size(16)));
typedef uint32_t v4u32_u __attribute__((vector_size(16), aligned(1)));
typedef uint32_t v8u32_t __attribute__((vector_size(32)));
typedef uint32_t v8u32_u __attribute__((vector_size(32), aligned(1)));
typedef uint64_t v256_t __attribute__((vector_size(32)));
typedef uint64_t v512_t __attribute__((vector_size(64)));
typedef uint64_t v256_u __attribute__((vector_size(32), aligned(1)));
typedef uint64_t v512_u __attribute__((vector_size(64), aligned(1)));
#define fd_gs_base() (*(uint64_t __seg_gs *)0x30)
#define fd_fs_base() (*(uint64_t __seg_fs *)0x0)
#define v256(l3, l2, l1, l0) ((v256_t){ (l0), (l1), (l2), (l3) })
#define v512(l7, l6, l5, l4, l3, l2, l1, l0) ((v512_t){ (l0), (l1), (l2), (l3), (l4), (l5), (l6), (l7) })
#ifdef __cplusplus
#define FD_ANYARGS ...
#else
#define FD_ANYARGS
#endif
typedef uint64_t (*fn_t)(FD_ANYARGS);
/* A virtual call through slot k of the vtable of the object at p (its vtable pointer is the
   8 bytes at p), when the object's class is not known; VTCALL takes the vtable pointer itself.
   With a known class the text calls through the class layout instead: p->vt->vf35(p, ..). */
#define VCALL(p, k) ((fn_t)*(uint64_u *)(*(uint64_u *)(p) + 8 * (k)))
#define VTCALL(vt, k) ((fn_t)*(uint64_u *)((char *)(vt) + 8 * (k)))
/* Memory is accessed through types of alignment 1: machine code may use any address. */
typedef uint16_t __attribute__((aligned(1))) uint16_u;
typedef uint32_t __attribute__((aligned(1))) uint32_u;
typedef uint64_t __attribute__((aligned(1))) uint64_u;
typedef uint128_t __attribute__((aligned(1))) uint128_u;
typedef int16_t __attribute__((aligned(1))) int16_u;
typedef int32_t __attribute__((aligned(1))) int32_u;
typedef int64_t __attribute__((aligned(1))) int64_u;
typedef float __attribute__((aligned(1))) float_u;
typedef double __attribute__((aligned(1))) double_u;
typedef void *__attribute__((aligned(1))) ptr_u;
_Static_assert(sizeof(ptr_u) == 8 && _Alignof(ptr_u) == 1, "ptr_u: 8 bytes at any address");
typedef struct { uint128_t reg[16]; } __regs_t;

#define FD_INLINE static inline __attribute__((unused, always_inline))

/* ---- literals and markers ---- */

FD_INLINE uint128_t u128(uint64_t high, uint64_t low) { return (uint128_t)high << 64 | low; }

/* What the machine does is not modelled here; the arguments are what it reads. */
void __fdp_unknown(const char *what, ...);
#define __unknown(...) __fdp_unknown(__VA_ARGS__)
_Noreturn void __indirect_jump(uint64_t target, ...);
_Noreturn void __fdp_trap(const char *kind);
#define __trap(kind) __fdp_trap(kind)
#define __unreachable() __builtin_unreachable()
#ifdef __cplusplus
template <class... T> FD_INLINE __regs_t fdp_regsn(T... v) { __regs_t r = {}; int i = 0; ((r.reg[i++] = (uint128_t)v), ...); return r; }
#define __regs(...) fdp_regsn(__VA_ARGS__)
#else
#define __regs(...) ((__regs_t){ { __VA_ARGS__ } })
#endif
/* A tail call returns whatever the callee returns. When the callee's prototype in scope is
 * `void` (a library function), the value is unknown; these forms compile either way and
 * evaluate the call once: `__tailcall` in a function returning several registers,
 * `__tailcall_value(T, ..)` in one returning an integer of type `T`. */
#ifdef __cplusplus
#define __fd_is_void(call) __is_same(__typeof__(call), void)
#define __fd_is_regs(call) __is_same(__typeof__(call), __regs_t)
struct fd_any { void *p; template <class T> operator T *() const { return (T *)p; } };
#define FD_ANY(x) (fd_any{ (void *)(x) })
#else
#define __fd_is_void(call) __builtin_types_compatible_p(__typeof__(call), void)
#define __fd_is_regs(call) __builtin_types_compatible_p(__typeof__(call), __regs_t)
#endif
#define __fd_value(call) __builtin_choose_expr(__fd_is_void(call), 0, (call))
#define __fd_scalar(call) __builtin_choose_expr(__fd_is_void(call) || __fd_is_regs(call), 0, (call))
#define __tailcall(call)                                                                        \
    __builtin_choose_expr(__fd_is_void(call), ((call), (__regs_t){ { 0 } }),                    \
        __builtin_choose_expr(__fd_is_regs(call), (call), ((__regs_t){ { (uint128_t)__fd_scalar(call) } })))
#define __tailcall_value(T, call) ((T)__builtin_choose_expr(__fd_is_void(call), ((call), 0), (call)))

/* What a call or unknown effect left in a register it clobbers (premise P1): a value nothing
 * meaningful depends on, named after the register. The x86-64 ones; another ISA declares its own. */
#define FD_CLOBBERED(T, R) extern const T __clobbered_##R;
#define FD_CLOBBERED_GPRS(X) X(uint64_t, rax) X(uint64_t, rcx) X(uint64_t, rdx) X(uint64_t, rbx) \
    X(uint64_t, rsp) X(uint64_t, rbp) X(uint64_t, rsi) X(uint64_t, rdi) X(uint64_t, r8) X(uint64_t, r9) \
    X(uint64_t, r10) X(uint64_t, r11) X(uint64_t, r12) X(uint64_t, r13) X(uint64_t, r14) X(uint64_t, r15) \
    X(bool, cf) X(bool, pf) X(bool, af) X(bool, zf) X(bool, sf) X(bool, of)
FD_CLOBBERED_GPRS(FD_CLOBBERED)
#define FD_CLOBBERED_XMM(X) X(uint128_t, xmm0) X(uint128_t, xmm1) X(uint128_t, xmm2) X(uint128_t, xmm3) \
    X(uint128_t, xmm4) X(uint128_t, xmm5) X(uint128_t, xmm6) X(uint128_t, xmm7) X(uint128_t, xmm8) \
    X(uint128_t, xmm9) X(uint128_t, xmm10) X(uint128_t, xmm11) X(uint128_t, xmm12) X(uint128_t, xmm13) \
    X(uint128_t, xmm14) X(uint128_t, xmm15)
FD_CLOBBERED_XMM(FD_CLOBBERED)
#define FD_CLOBBERED_YMMH(X) X(uint128_t, ymm0h) X(uint128_t, ymm1h) X(uint128_t, ymm2h) X(uint128_t, ymm3h) \
    X(uint128_t, ymm4h) X(uint128_t, ymm5h) X(uint128_t, ymm6h) X(uint128_t, ymm7h) X(uint128_t, ymm8h) \
    X(uint128_t, ymm9h) X(uint128_t, ymm10h) X(uint128_t, ymm11h) X(uint128_t, ymm12h) X(uint128_t, ymm13h) \
    X(uint128_t, ymm14h) X(uint128_t, ymm15h)
FD_CLOBBERED_YMMH(FD_CLOBBERED)

/* A stack argument of a call the analysis did not find written; `where` names its slot. */
#define __unset(where) __undef64()

/* A position of a call's argument list that the callee does not read (an unused parameter of
 * its list, below a used one): nothing is passed there. The same name at every such position,
 * no register: it names no variable and stands for no value of the caller. */
#define __noarg __undef64()

/* Some value: architecturally undefined or not modelled (an `undef` of the IR). */
FD_INLINE uint8_t __undef8(void) { _Pragma("clang diagnostic push") _Pragma("clang diagnostic ignored \"-Wuninitialized\"") uint8_t u_; return u_; _Pragma("clang diagnostic pop") }
FD_INLINE uint16_t __undef16(void) { _Pragma("clang diagnostic push") _Pragma("clang diagnostic ignored \"-Wuninitialized\"") uint16_t u_; return u_; _Pragma("clang diagnostic pop") }
FD_INLINE uint32_t __undef32(void) { _Pragma("clang diagnostic push") _Pragma("clang diagnostic ignored \"-Wuninitialized\"") uint32_t u_; return u_; _Pragma("clang diagnostic pop") }
FD_INLINE uint64_t __undef64(void) { _Pragma("clang diagnostic push") _Pragma("clang diagnostic ignored \"-Wuninitialized\"") uint64_t u_; return u_; _Pragma("clang diagnostic pop") }
FD_INLINE uint128_t __undef128(void) { _Pragma("clang diagnostic push") _Pragma("clang diagnostic ignored \"-Wuninitialized\"") uint128_t u_; return u_; _Pragma("clang diagnostic pop") }

/* ---- reinterpretation ---- */

FD_INLINE float as_f32(uint32_t bits) { float f; __builtin_memcpy(&f, &bits, 4); return f; }
FD_INLINE double as_f64(uint64_t bits) { double f; __builtin_memcpy(&f, &bits, 8); return f; }
FD_INLINE uint32_t as_u32(float f) { uint32_t bits; __builtin_memcpy(&bits, &f, 4); return bits; }
FD_INLINE uint64_t as_u64(double f) { uint64_t bits; __builtin_memcpy(&bits, &f, 8); return bits; }
#define as_u128(x) _Generic((x), float: (uint128_t)as_u32((float)(x)), double: (uint128_t)as_u64((double)(x)), default: (uint128_t)(x))
#define fd_bits128(x) ({ __typeof__(x) fd_b_ = (x); uint128_t fd_r_ = 0; __builtin_memcpy(&fd_r_, &fd_b_, sizeof(fd_b_) < 16 ? sizeof(fd_b_) : 16); fd_r_; })
#define as_v128(x) ((v128_t)fd_bits128(x))
#define low_u32(x) ((uint32_t)fd_bits128(x))
#define low_u64(x) ((uint64_t)fd_bits128(x))
#define low_f32(x) as_f32(low_u32(x))
#define low_f64(x) as_f64(low_u64(x))

/* ---- widths without a C type ---- */

FD_INLINE uint128_t fdp_mask(unsigned bits) { return bits >= 128 ? ~(uint128_t)0 : ((uint128_t)1 << bits) - 1; }
/* The low `bits` bits of `x` read as a signed number. */
FD_INLINE int128_t sext(uint128_t x, unsigned bits) {
    return (int128_t)(x << (128 - bits)) >> (128 - bits);
}
FD_INLINE void store_w(void *addr, uint128_t value, unsigned bytes) { __builtin_memcpy(addr, &value, bytes); }
FD_INLINE uint128_t load_w(const void *addr, unsigned bytes) {
    uint128_t value = 0;
    __builtin_memcpy(&value, addr, bytes);
    return value;
}
FD_INLINE uint128_t insert128(uint128_t a, uint128_t b, unsigned lo, unsigned bits) {
    uint128_t m = fdp_mask(bits) << lo;
    return (a & ~m) | ((b << lo) & m);
}

/* ---- per standard width ---- */

#if defined(__clang__) || defined(__GNUC__)
#define FD_INT_BITS(W, U)                                                                          \
    FD_INLINE U popcnt##W(U a) {                                                                 \
        return (U)(W <= 32 ? __builtin_popcount((uint32_t)a) : __builtin_popcountll((uint64_t)a)); \
    }                                                                                            \
    FD_INLINE U clz##W(U a) {                                                                    \
        return a == 0 ? (U)W                                                                     \
            : (U)(W <= 32 ? __builtin_clz((uint32_t)a) - (32 - W) : __builtin_clzll((uint64_t)a)); \
    }                                                                                            \
    FD_INLINE U ctz##W(U a) {                                                                    \
        return a == 0 ? (U)W                                                                     \
            : (U)(W <= 32 ? __builtin_ctz((uint32_t)a) : __builtin_ctzll((uint64_t)a));          \
    }                                                                                            \
    FD_INLINE U bswap##W(U a) {                                                                  \
        return W == 8 ? a : W == 16 ? (U)__builtin_bswap16((uint16_t)a)                          \
            : W == 32 ? (U)__builtin_bswap32((uint32_t)a) : (U)__builtin_bswap64((uint64_t)a);   \
    }
#else
#define FD_INT_BITS(W, U)                                                                          \
    FD_INLINE U popcnt##W(U a) {                                                                 \
        U n = 0;                                                                                 \
        for (; a; a &= (U)(a - 1)) n++;                                                          \
        return n;                                                                                \
    }                                                                                            \
    FD_INLINE U clz##W(U a) {                                                                    \
        U n = 0;                                                                                 \
        for (U bit = (U)1 << (W - 1); bit && !(a & bit); bit >>= 1) n++;                        \
        return n;                                                                                \
    }                                                                                            \
    FD_INLINE U ctz##W(U a) {                                                                    \
        U n = 0;                                                                                 \
        for (U bit = 1; bit && !(a & bit); bit = (U)(bit << 1)) n++;                            \
        return n;                                                                                \
    }                                                                                            \
    FD_INLINE U bswap##W(U a) {                                                                  \
        U r = 0;                                                                                 \
        for (int i = 0; i < W / 8; i++) r = (U)(r << 8 | ((U)(a >> (8 * i)) & 0xff));           \
        return r;                                                                                \
    }
#endif

#define FD_INT(W, U, S)                                                                            \
    FD_INLINE U shl##W(U a, uint128_t n) { return n >= W ? 0 : (U)(a << n); }                    \
    FD_INLINE U lshr##W(U a, uint128_t n) { return n >= W ? 0 : (U)(a >> n); }                   \
    FD_INLINE U ashr##W(U a, uint128_t n) { return (U)((S)a >> (n >= W ? W - 1 : (unsigned)n)); } \
    FD_INLINE U rol##W(U a, uint128_t n) {                                                       \
        unsigned k = (unsigned)(n % W);                                                         \
        return k == 0 ? a : (U)(a << k | a >> (W - k));                                         \
    }                                                                                            \
    FD_INLINE U ror##W(U a, uint128_t n) {                                                       \
        unsigned k = (unsigned)(n % W);                                                         \
        return k == 0 ? a : (U)(a >> k | a << (W - k));                                         \
    }                                                                                            \
    FD_INLINE U umin##W(U a, U b) { return a < b ? a : b; }                                      \
    FD_INLINE U umax##W(U a, U b) { return a > b ? a : b; }                                      \
    FD_INLINE U smin##W(U a, U b) { return (S)a < (S)b ? a : b; }                                \
    FD_INLINE U smax##W(U a, U b) { return (S)a > (S)b ? a : b; }                                \
    FD_INLINE U addsat_u##W(U a, U b) { U s = (U)(a + b); return s < a ? (U)~(U)0 : s; }       \
    FD_INLINE U subsat_u##W(U a, U b) { return a > b ? (U)(a - b) : 0; }                         \
    FD_INLINE U addsat_s##W(U a, U b) {                                                          \
        U s = (U)(a + b);                                                                        \
        if ((S)((s ^ a) & (s ^ b)) < 0) return (S)a < 0 ? (U)1 << (W - 1) : ((U)1 << (W - 1)) - 1; \
        return s;                                                                                \
    }                                                                                            \
    FD_INLINE U subsat_s##W(U a, U b) {                                                          \
        U d = (U)(a - b);                                                                        \
        if ((S)((a ^ b) & (a ^ d)) < 0) return (S)a < 0 ? (U)1 << (W - 1) : ((U)1 << (W - 1)) - 1; \
        return d;                                                                                \
    }                                                                                            \
    FD_INT_BITS(W, U)                                                                            \
    FD_INLINE bool add_carry_u##W(U a, U b) { return (U)(a + b) < a; }                          \
    FD_INLINE bool adc_carry_u##W(U a, U b, bool c) {                                            \
        U s = (U)(a + b);                                                                        \
        return s < a || (U)(s + c) < s;                                                          \
    }                                                                                            \
    FD_INLINE bool sub_borrow_u##W(U a, U b) { return a < b; }                                   \
    FD_INLINE bool sbb_borrow_u##W(U a, U b, bool c) { return a < b || (U)(a - b) < (U)c; }     \
    FD_INLINE bool adc_overflow_s##W(U a, U b, bool c) {                                         \
        U s = (U)(a + b + c);                                                                    \
        return (S)((s ^ a) & (s ^ b)) < 0;                                                       \
    }                                                                                            \
    FD_INLINE bool add_overflow_s##W(U a, U b) { return adc_overflow_s##W(a, b, 0); }           \
    FD_INLINE bool sbb_overflow_s##W(U a, U b, bool c) {                                         \
        U d = (U)(a - b - c);                                                                    \
        return (S)((a ^ b) & (a ^ d)) < 0;                                                       \
    }                                                                                            \
    FD_INLINE bool sub_overflow_s##W(U a, U b) { return sbb_overflow_s##W(a, b, 0); }           \
    FD_INLINE U truncsat_u##W(uint128_t a) { return a > (U)~(U)0 ? (U)~(U)0 : (U)a; }          \
    FD_INLINE U truncsat_s##W(int128_t a) {                                                      \
        int128_t hi = (int128_t)fdp_mask(W - 1), lo = -hi - 1;                                     \
        return (U)(a < lo ? lo : a > hi ? hi : a);                                               \
    }                                                                                            \
    FD_INLINE U truncsat_su##W(int128_t a) { return a < 0 ? 0 : (uint128_t)a > (U)~(U)0 ? (U)~(U)0 : (U)a; }

FD_INT(8, uint8_t, int8_t)
FD_INT(16, uint16_t, int16_t)
FD_INT(32, uint32_t, int32_t)
FD_INT(64, uint64_t, int64_t)

FD_INLINE uint8_t mulhi_u8(uint8_t a, uint8_t b) { return (uint8_t)((unsigned)a * b >> 8); }
FD_INLINE uint8_t mulhi_s8(uint8_t a, uint8_t b) { return (uint8_t)((int)(int8_t)a * (int8_t)b >> 8); }
FD_INLINE uint16_t mulhi_u16(uint16_t a, uint16_t b) { return (uint16_t)((uint32_t)a * b >> 16); }
FD_INLINE uint16_t mulhi_s16(uint16_t a, uint16_t b) { return (uint16_t)((int32_t)(int16_t)a * (int16_t)b >> 16); }
FD_INLINE uint32_t mulhi_u32(uint32_t a, uint32_t b) { return (uint32_t)((uint64_t)a * b >> 32); }
FD_INLINE uint32_t mulhi_s32(uint32_t a, uint32_t b) { return (uint32_t)((int64_t)(int32_t)a * (int32_t)b >> 32); }
FD_INLINE uint64_t mulhi_u64(uint64_t a, uint64_t b) { return (uint64_t)((uint128_t)a * b >> 64); }
FD_INLINE uint64_t mulhi_s64(uint64_t a, uint64_t b) { return (uint64_t)((int128_t)(int64_t)a * (int64_t)b >> 64); }

FD_INLINE bool parity8(uint128_t a) { return !(popcnt8((uint8_t)a) & 1); }

/* ---- the same in a container: `bits` < the container's width ---- */

FD_INLINE uint128_t shl_w(uint128_t a, uint128_t n, unsigned bits) { return n >= bits ? 0 : (a << n) & fdp_mask(bits); }
FD_INLINE uint128_t lshr_w(uint128_t a, uint128_t n, unsigned bits) { return n >= bits ? 0 : (a & fdp_mask(bits)) >> n; }
FD_INLINE uint128_t ashr_w(uint128_t a, uint128_t n, unsigned bits) {
    return (uint128_t)(sext(a, bits) >> (n >= bits ? bits - 1 : (unsigned)n)) & fdp_mask(bits);
}
FD_INLINE uint128_t rol_w(uint128_t a, uint128_t n, unsigned bits) {
    unsigned k = (unsigned)(n % bits);
    a &= fdp_mask(bits);
    return k == 0 ? a : ((a << k) | (a >> (bits - k))) & fdp_mask(bits);
}
FD_INLINE uint128_t ror_w(uint128_t a, uint128_t n, unsigned bits) { return rol_w(a, bits - n % bits, bits); }
FD_INLINE uint128_t umin_w(uint128_t a, uint128_t b, unsigned bits) { a &= fdp_mask(bits); b &= fdp_mask(bits); return a < b ? a : b; }
FD_INLINE uint128_t umax_w(uint128_t a, uint128_t b, unsigned bits) { a &= fdp_mask(bits); b &= fdp_mask(bits); return a > b ? a : b; }
FD_INLINE uint128_t smin_w(uint128_t a, uint128_t b, unsigned bits) { return (sext(a, bits) < sext(b, bits) ? a : b) & fdp_mask(bits); }
FD_INLINE uint128_t smax_w(uint128_t a, uint128_t b, unsigned bits) { return (sext(a, bits) > sext(b, bits) ? a : b) & fdp_mask(bits); }
FD_INLINE uint128_t addsat_u_w(uint128_t a, uint128_t b, unsigned bits) {
    uint128_t s = (a & fdp_mask(bits)) + (b & fdp_mask(bits));
    return s > fdp_mask(bits) ? fdp_mask(bits) : s;
}
FD_INLINE uint128_t subsat_u_w(uint128_t a, uint128_t b, unsigned bits) {
    a &= fdp_mask(bits); b &= fdp_mask(bits);
    return a > b ? a - b : 0;
}
FD_INLINE uint128_t fdp_clamp_s(int128_t v, unsigned bits) {
    int128_t hi = (int128_t)fdp_mask(bits - 1), lo = -hi - 1;
    return (uint128_t)(v < lo ? lo : v > hi ? hi : v) & fdp_mask(bits);
}
FD_INLINE uint128_t addsat_s_w(uint128_t a, uint128_t b, unsigned bits) { return fdp_clamp_s(sext(a, bits) + sext(b, bits), bits); }
FD_INLINE uint128_t subsat_s_w(uint128_t a, uint128_t b, unsigned bits) { return fdp_clamp_s(sext(a, bits) - sext(b, bits), bits); }
FD_INLINE uint128_t popcnt_w(uint128_t a, unsigned bits) {
    a &= fdp_mask(bits);
    unsigned n = 0;
    for (; a; a &= a - 1) n++;
    return n;
}
FD_INLINE uint128_t clz_w(uint128_t a, unsigned bits) {
    unsigned n = 0;
    while (n < bits && !(a >> (bits - 1 - n) & 1)) n++;
    return n;
}
FD_INLINE uint128_t ctz_w(uint128_t a, unsigned bits) {
    unsigned n = 0;
    while (n < bits && !(a >> n & 1)) n++;
    return n;
}
FD_INLINE uint128_t bswap_w(uint128_t a, unsigned bits) {
    uint128_t r = 0;
    for (unsigned i = 0; i < bits / 8; i++) r = r << 8 | (a >> (8 * i) & 0xff);
    return r;
}
FD_INLINE uint128_t mulhi_u_w(uint128_t a, uint128_t b, unsigned bits) {
    /* bits <= 63: the product fits 126 bits. */
    return ((a & fdp_mask(bits)) * (b & fdp_mask(bits))) >> bits & fdp_mask(bits);
}
FD_INLINE uint128_t mulhi_s_w(uint128_t a, uint128_t b, unsigned bits) {
    return (uint128_t)((sext(a, bits) * sext(b, bits)) >> bits) & fdp_mask(bits);
}
FD_INLINE uint128_t truncsat_u_w(uint128_t a, unsigned bits) { return a > fdp_mask(bits) ? fdp_mask(bits) : a; }
FD_INLINE uint128_t truncsat_s_w(int128_t a, unsigned bits) { return fdp_clamp_s(a, bits); }
FD_INLINE uint128_t truncsat_su_w(int128_t a, unsigned bits) {
    return a < 0 ? 0 : (uint128_t)a > fdp_mask(bits) ? fdp_mask(bits) : (uint128_t)a;
}
FD_INLINE bool add_carry_u_w(uint128_t a, uint128_t b, unsigned bits) {
    return (a & fdp_mask(bits)) + (b & fdp_mask(bits)) > fdp_mask(bits);
}
FD_INLINE bool adc_carry_u_w(uint128_t a, uint128_t b, bool c, unsigned bits) {
    return (a & fdp_mask(bits)) + (b & fdp_mask(bits)) + c > fdp_mask(bits);
}
FD_INLINE bool sub_borrow_u_w(uint128_t a, uint128_t b, unsigned bits) { return (a & fdp_mask(bits)) < (b & fdp_mask(bits)); }
FD_INLINE bool sbb_borrow_u_w(uint128_t a, uint128_t b, bool c, unsigned bits) {
    return (a & fdp_mask(bits)) < (b & fdp_mask(bits)) + c;
}
FD_INLINE bool adc_overflow_s_w(uint128_t a, uint128_t b, bool c, unsigned bits) {
    int128_t s = sext(a, bits) + sext(b, bits) + c;
    return s != sext((uint128_t)s, bits);
}
FD_INLINE bool add_overflow_s_w(uint128_t a, uint128_t b, unsigned bits) { return adc_overflow_s_w(a, b, 0, bits); }
FD_INLINE bool sbb_overflow_s_w(uint128_t a, uint128_t b, bool c, unsigned bits) {
    int128_t d = sext(a, bits) - sext(b, bits) - c;
    return d != sext((uint128_t)d, bits);
}
FD_INLINE bool sub_overflow_s_w(uint128_t a, uint128_t b, unsigned bits) { return sbb_overflow_s_w(a, b, 0, bits); }

/* ---- 128 bits ---- */

FD_INT(128, uint128_t, int128_t)

FD_INLINE uint128_t mulhi_u128(uint128_t a, uint128_t b) {
    uint128_t al = (uint64_t)a, ah = a >> 64, bl = (uint64_t)b, bh = b >> 64;
    uint128_t ll = al * bl, lh = al * bh, hl = ah * bl, hh = ah * bh;
    uint128_t mid = (ll >> 64) + (uint64_t)lh + (uint64_t)hl;
    return hh + (lh >> 64) + (hl >> 64) + (mid >> 64);
}
FD_INLINE uint128_t mulhi_s128(uint128_t a, uint128_t b) {
    uint128_t high = mulhi_u128(a, b);
    if ((int128_t)a < 0) high -= b;
    if ((int128_t)b < 0) high -= a;
    return high;
}

/* ---- floats (IR semantics under the default environment; compile with -ffp-contract=off) ----
 * A NaN result is the NaN operand quieted (`a + a` on x86), as the IR's evaluator gives it. */

#define FD_FLOAT(F, T, SUFFIX)                                                                     \
    FD_INLINE T F##_abs(T a) { return __builtin_fabs##SUFFIX(a); }                                \
    FD_INLINE T F##_sqrt(T a) { return __builtin_sqrt##SUFFIX(a); }                               \
    FD_INLINE T F##_fma(T a, T b, T c) { return __builtin_fma##SUFFIX(a, b, c); }                 \
    FD_INLINE T F##_round_nearest(T a) { return __builtin_isnan(a) ? a + a : __builtin_nearbyint##SUFFIX(a); } \
    FD_INLINE T F##_round_trunc(T a) { return __builtin_isnan(a) ? a + a : __builtin_trunc##SUFFIX(a); } \
    FD_INLINE T F##_round_floor(T a) { return __builtin_isnan(a) ? a + a : __builtin_floor##SUFFIX(a); } \
    FD_INLINE T F##_round_ceil(T a) { return __builtin_isnan(a) ? a + a : __builtin_ceil##SUFFIX(a); } \
    FD_INLINE T F##_round_away(T a) { return __builtin_isnan(a) ? a + a : __builtin_round##SUFFIX(a); } \
    FD_INLINE bool F##_lessgreater(T a, T b) { return __builtin_islessgreater(a, b); }            \
    FD_INLINE bool F##_unordered(T a, T b) { return __builtin_isunordered(a, b); }               \
    /* x86 MINSS/MAXSS: the second operand when either is a NaN or both are zeros. */            \
    FD_INLINE T F##_min_x86(T a, T b) { return a < b ? a : b; }                                   \
    FD_INLINE T F##_max_x86(T a, T b) { return a > b ? a : b; }                                   \
    FD_INLINE T F##_min_ieee(T a, T b) { return fdp_##F##_nan2(a, b, F##_lt_ieee(a, b) ? a : b); } \
    FD_INLINE T F##_max_ieee(T a, T b) { return fdp_##F##_nan2(a, b, F##_lt_ieee(b, a) ? a : b); } \
    FD_INLINE T F##_min_num(T a, T b) { return fdp_##F##_num(a, b) ? fdp_##F##_numpick(a, b) : F##_min_ieee(a, b); } \
    FD_INLINE T F##_max_num(T a, T b) { return fdp_##F##_num(a, b) ? fdp_##F##_numpick(a, b) : F##_max_ieee(a, b); }
/* AArch64 FMIN/FMAX (`ieee`): a NaN operand gives a quiet NaN, a signalling one first, then the
 * first operand; -0 < +0. FMINNM/FMAXNM (`num`): exactly one quiet NaN operand is ignored. */
#define FD_FLOAT_NAN(F, T, U, AS_U, AS_F, QUIET)                                                   \
    FD_INLINE bool fdp_##F##_snan(T a) { return __builtin_isnan(a) && !(AS_U(a) & QUIET); }        \
    FD_INLINE T fdp_##F##_quiet(T a) { return AS_F(AS_U(a) | QUIET); }                              \
    FD_INLINE T fdp_##F##_nan2(T a, T b, T otherwise) {                                             \
        if (fdp_##F##_snan(a)) return fdp_##F##_quiet(a);                                           \
        if (fdp_##F##_snan(b)) return fdp_##F##_quiet(b);                                           \
        if (__builtin_isnan(a)) return fdp_##F##_quiet(a);                                         \
        if (__builtin_isnan(b)) return fdp_##F##_quiet(b);                                         \
        return otherwise;                                                                        \
    }                                                                                            \
    /* a < b with -0 below +0 (neither is a NaN). */                                             \
    FD_INLINE bool F##_lt_ieee(T a, T b) {                                                       \
        return a < b || (a == b && __builtin_signbit(a) && !__builtin_signbit(b));                \
    }                                                                                            \
    FD_INLINE bool fdp_##F##_qnan(T a) { return __builtin_isnan(a) && !fdp_##F##_snan(a); }        \
    FD_INLINE bool fdp_##F##_num(T a, T b) {                                                      \
        return (fdp_##F##_qnan(a) && !__builtin_isnan(b)) || (fdp_##F##_qnan(b) && !__builtin_isnan(a)); \
    }                                                                                            \
    FD_INLINE T fdp_##F##_numpick(T a, T b) { return __builtin_isnan(a) ? b : a; }
FD_FLOAT_NAN(f32, float, uint32_t, as_u32, as_f32, 0x400000u)
FD_FLOAT_NAN(f64, double, uint64_t, as_u64, as_f64, 0x8000000000000ull)

FD_FLOAT(f32, float, f)
FD_FLOAT(f64, double, )

/* Float to integer: round with the named mode; out of range and NaN give the "integer
 * indefinite" value (x86), or with `_sat` the nearest bound and 0 for NaN. */
/* The results are unsigned like every helper's: `(int32_t)f32_to_i32_trunc(x)` reads them signed. */
#define FD_FTOI_PLAIN_trunc 1
#define FD_FTOI_PLAIN_nearest 0
#define FD_FTOI_PLAIN_floor 0
#define FD_FTOI_PLAIN_ceil 0
#define FD_FTOI_PLAIN_away 0
#define FD_FTOI_PLAIN(M) FD_FTOI_PLAIN_##M
#define FD_FTOI_MODE(F, FN, W, KIND, T, LO, HI, MAX, INDEF, MODE, ROUND)                           \
    FD_INLINE uint##W##_t F##_to_##KIND##W##_##MODE(FN x) {                                       \
        FN r = ROUND(x);                                                                         \
        return FD_FTOI_PLAIN(MODE) ? (uint##W##_t)(T)x : r >= LO && r < HI ? (uint##W##_t)(T)r : (uint##W##_t)(INDEF); \
    }                                                                                            \
    FD_INLINE uint##W##_t F##_to_##KIND##W##_##MODE##_sat(FN x) {                                 \
        FN r = ROUND(x);                                                                         \
        return __builtin_isnan(r) ? 0 : r < LO ? (uint##W##_t)(T)(LO) : r >= HI ? (uint##W##_t)(MAX) : (uint##W##_t)(T)r; \
    }
#define FD_FTOI(F, FN, W, KIND, T, LO, HI, MAX, INDEF)                                             \
    FD_FTOI_MODE(F, FN, W, KIND, T, LO, HI, MAX, INDEF, trunc, __builtin_trunc)                   \
    FD_FTOI_MODE(F, FN, W, KIND, T, LO, HI, MAX, INDEF, nearest, __builtin_nearbyint)             \
    FD_FTOI_MODE(F, FN, W, KIND, T, LO, HI, MAX, INDEF, floor, __builtin_floor)                   \
    FD_FTOI_MODE(F, FN, W, KIND, T, LO, HI, MAX, INDEF, ceil, __builtin_ceil)                     \
    FD_FTOI_MODE(F, FN, W, KIND, T, LO, HI, MAX, INDEF, away, __builtin_round)
FD_FTOI(f32, float, 32, i, int32_t, -2147483648.0f, 2147483648.0f, INT32_MAX, INT32_MIN)
FD_FTOI(f64, double, 32, i, int32_t, -2147483648.0, 2147483648.0, INT32_MAX, INT32_MIN)
FD_FTOI(f32, float, 64, i, int64_t, -9223372036854775808.0f, 9223372036854775808.0f, INT64_MAX, INT64_MIN)
FD_FTOI(f64, double, 64, i, int64_t, -9223372036854775808.0, 9223372036854775808.0, INT64_MAX, INT64_MIN)
FD_FTOI(f32, float, 32, u, uint32_t, 0.0f, 4294967296.0f, UINT32_MAX, UINT32_MAX)
FD_FTOI(f64, double, 32, u, uint32_t, 0.0, 4294967296.0, UINT32_MAX, UINT32_MAX)
FD_FTOI(f32, float, 64, u, uint64_t, 0.0f, 18446744073709551616.0f, UINT64_MAX, UINT64_MAX)
FD_FTOI(f64, double, 64, u, uint64_t, 0.0, 18446744073709551616.0, UINT64_MAX, UINT64_MAX)


/* ---- lane-wise operations on 128-bit values: v_<op><lane bits>x<lanes> ----
 * Lane 0 is the least significant. Inside a body, `a`, `b` (and `m`) are the lanes zero-extended
 * to 128 bits and `bits_` is the lane width; the result is cut to the lane. 256- and 512-bit
 * vectors (AVX) are named in the text but not defined here. */

#if defined(__x86_64__) && defined(__clang__) && defined(__AVX2__) && !defined(FD_NO_VNATIVE)
#define FD_VNATIVE 1
#endif
#define FD_LANE(x_, i_, L) (((x_) >> ((L) * (i_))) & fdp_mask(L))
#define FD_V1(NAME, L, N, BODY)                                                                    \
    FD_INLINE uint128_t v_##NAME##L##x##N(uint128_t a_) {                                        \
        const unsigned bits_ = L;                                                                \
        uint128_t r_ = 0;                                                                        \
        for (unsigned i_ = 0; i_ < N; i_++) {                                                    \
            uint128_t a = FD_LANE(a_, i_, L);                                                    \
            r_ |= ((uint128_t)(BODY) & fdp_mask(L)) << (L * i_);                                  \
        }                                                                                        \
        (void)bits_;                                                                             \
        return r_;                                                                               \
    }
#define FD_V2(NAME, L, N, BODY)                                                                    \
    FD_INLINE uint128_t v_##NAME##L##x##N(uint128_t a_, uint128_t b_) {                          \
        const unsigned bits_ = L;                                                                \
        uint128_t r_ = 0;                                                                        \
        for (unsigned i_ = 0; i_ < N; i_++) {                                                    \
            uint128_t a = FD_LANE(a_, i_, L), b = FD_LANE(b_, i_, L);                            \
            r_ |= ((uint128_t)(BODY) & fdp_mask(L)) << (L * i_);                                  \
        }                                                                                        \
        (void)bits_;                                                                             \
        return r_;                                                                               \
    }
/* Every lane shifted by the one count `b_`. */
#define FD_VS(NAME, L, N, BODY)                                                                    \
    FD_INLINE uint128_t v_##NAME##L##x##N(uint128_t a_, uint128_t b) {                           \
        const unsigned bits_ = L;                                                                \
        uint128_t r_ = 0;                                                                        \
        for (unsigned i_ = 0; i_ < N; i_++) {                                                    \
            uint128_t a = FD_LANE(a_, i_, L);                                                    \
            r_ |= ((uint128_t)(BODY) & fdp_mask(L)) << (L * i_);                                  \
        }                                                                                        \
        return r_;                                                                               \
    }
#define FD_V_ALL(KIND, NAME, BODY) KIND(NAME, 8, 16, BODY) KIND(NAME, 16, 8, BODY) KIND(NAME, 32, 4, BODY) KIND(NAME, 64, 2, BODY)

#if !defined(FD_VNATIVE)
FD_V_ALL(FD_V2, add, a + b)
FD_V_ALL(FD_V2, sub, a - b)
FD_V_ALL(FD_V2, mul, a * b)
FD_V_ALL(FD_V2, mulhiu, mulhi_u_w(a, b, bits_))
FD_V_ALL(FD_V2, mulhis, mulhi_s_w(a, b, bits_))
FD_V_ALL(FD_V2, and, a & b)
FD_V_ALL(FD_V2, or, a | b)
FD_V_ALL(FD_V2, xor, a ^ b)
FD_V_ALL(FD_V2, umin, umin_w(a, b, bits_))
FD_V_ALL(FD_V2, umax, umax_w(a, b, bits_))
FD_V_ALL(FD_V2, smin, smin_w(a, b, bits_))
FD_V_ALL(FD_V2, smax, smax_w(a, b, bits_))
FD_V_ALL(FD_V2, addsatu, addsat_u_w(a, b, bits_))
FD_V_ALL(FD_V2, subsatu, subsat_u_w(a, b, bits_))
FD_V_ALL(FD_V2, addsats, addsat_s_w(a, b, bits_))
FD_V_ALL(FD_V2, subsats, subsat_s_w(a, b, bits_))
FD_V_ALL(FD_V2, eq, a == b ? fdp_mask(bits_) : 0)
FD_V_ALL(FD_V2, ne, a != b ? fdp_mask(bits_) : 0)
FD_V_ALL(FD_V2, ult, a < b ? fdp_mask(bits_) : 0)
FD_V_ALL(FD_V2, ule, a <= b ? fdp_mask(bits_) : 0)
FD_V_ALL(FD_V2, ugt, a > b ? fdp_mask(bits_) : 0)
FD_V_ALL(FD_V2, uge, a >= b ? fdp_mask(bits_) : 0)
FD_V_ALL(FD_V2, slt, sext(a, bits_) < sext(b, bits_) ? fdp_mask(bits_) : 0)
FD_V_ALL(FD_V2, sle, sext(a, bits_) <= sext(b, bits_) ? fdp_mask(bits_) : 0)
FD_V_ALL(FD_V2, sgt, sext(a, bits_) > sext(b, bits_) ? fdp_mask(bits_) : 0)
FD_V_ALL(FD_V2, sge, sext(a, bits_) >= sext(b, bits_) ? fdp_mask(bits_) : 0)
FD_V_ALL(FD_V2, shlv, shl_w(a, b, bits_))
FD_V_ALL(FD_V2, lshrv, lshr_w(a, b, bits_))
FD_V_ALL(FD_V2, ashrv, ashr_w(a, b, bits_))
#endif
FD_V_ALL(FD_V2, rolv, rol_w(a, b, bits_))
FD_V_ALL(FD_V2, rorv, ror_w(a, b, bits_))
#if !defined(FD_VNATIVE)
FD_V_ALL(FD_VS, shl, shl_w(a, b, bits_))
FD_V_ALL(FD_VS, lshr, lshr_w(a, b, bits_))
FD_V_ALL(FD_VS, ashr, ashr_w(a, b, bits_))
#endif
FD_V_ALL(FD_VS, rol, rol_w(a, b, bits_))
FD_V_ALL(FD_VS, ror, ror_w(a, b, bits_))
#if !defined(FD_VNATIVE)
FD_V_ALL(FD_V1, not, ~a)
FD_V_ALL(FD_V1, neg, -a)
#endif
FD_V_ALL(FD_V1, clz, clz_w(a, bits_))
FD_V_ALL(FD_V1, ctz, ctz_w(a, bits_))
FD_V_ALL(FD_V1, popcnt, popcnt_w(a, bits_))
FD_V_ALL(FD_V1, bswap, bswap_w(a, bits_))

/* A lane of `a` where the most significant bit of the mask lane is set, else of `b`. */
#define FD_VSEL(NAME, L, N, BODY)                                                                  \
    FD_INLINE uint128_t v_select##L##x##N(uint128_t m_, uint128_t a_, uint128_t b_) {            \
        uint128_t r_ = 0;                                                                        \
        for (unsigned i_ = 0; i_ < N; i_++) {                                                    \
            uint128_t lane_ = FD_LANE(m_, i_, L) >> (L - 1) ? FD_LANE(a_, i_, L) : FD_LANE(b_, i_, L); \
            r_ |= lane_ << (L * i_);                                                             \
        }                                                                                        \
        return r_;                                                                               \
    }
#if !defined(FD_VNATIVE)
FD_V_ALL(FD_VSEL, select, 0)
#endif

/* Lane `i` of the result is lane `t_i` of `a` (0 .. N-1) then `b` (N .. 2N-1); -1 is a zero lane. */
#define FD_VSHUF(NAME, L, N, BODY)                                                                 \
    FD_INLINE uint128_t v_shuffle##L##x##N(uint128_t a_, uint128_t b_, ...) {                    \
        __builtin_va_list table_;                                                                \
        __builtin_va_start(table_, b_);                                                          \
        uint128_t r_ = 0;                                                                        \
        for (unsigned i_ = 0; i_ < N; i_++) {                                                    \
            int t_ = __builtin_va_arg(table_, int);                                              \
            uint128_t lane_ = t_ < 0 ? 0 : t_ < N ? FD_LANE(a_, t_, L) : FD_LANE(b_, t_ - N, L); \
            r_ |= lane_ << (L * i_);                                                             \
        }                                                                                        \
        __builtin_va_end(table_);                                                                \
        return r_;                                                                               \
    }
#if !defined(FD_VNATIVE)
FD_V_ALL(FD_VSHUF, shuffle, 0)
#endif

/* Float lanes: `a`, `b` are the lanes as float (32x4) or double (64x2). */
#define FD_VF2(NAME, BODY)                                                                         \
    FD_INLINE uint128_t v_##NAME##32x4(uint128_t a_, uint128_t b_) {                             \
        uint128_t r_ = 0;                                                                        \
        for (unsigned i_ = 0; i_ < 4; i_++) {                                                    \
            float a = as_f32((uint32_t)FD_LANE(a_, i_, 32)), b = as_f32((uint32_t)FD_LANE(b_, i_, 32)); \
            r_ |= (uint128_t)(uint32_t)(BODY(float, f32)) << (32 * i_);                          \
        }                                                                                        \
        return r_;                                                                               \
    }                                                                                            \
    FD_INLINE uint128_t v_##NAME##64x2(uint128_t a_, uint128_t b_) {                             \
        uint128_t r_ = 0;                                                                        \
        for (unsigned i_ = 0; i_ < 2; i_++) {                                                    \
            double a = as_f64((uint64_t)FD_LANE(a_, i_, 64)), b = as_f64((uint64_t)FD_LANE(b_, i_, 64)); \
            r_ |= (uint128_t)(uint64_t)(BODY(double, f64)) << (64 * i_);                         \
        }                                                                                        \
        return r_;                                                                               \
    }
#define FD_VF1(NAME, BODY)                                                                         \
    FD_INLINE uint128_t v_##NAME##32x4(uint128_t a_) {                                           \
        uint128_t r_ = 0;                                                                        \
        for (unsigned i_ = 0; i_ < 4; i_++) {                                                    \
            float a = as_f32((uint32_t)FD_LANE(a_, i_, 32));                                     \
            r_ |= (uint128_t)(uint32_t)(BODY(float, f32)) << (32 * i_);                          \
        }                                                                                        \
        return r_;                                                                               \
    }                                                                                            \
    FD_INLINE uint128_t v_##NAME##64x2(uint128_t a_) {                                           \
        uint128_t r_ = 0;                                                                        \
        for (unsigned i_ = 0; i_ < 2; i_++) {                                                    \
            double a = as_f64((uint64_t)FD_LANE(a_, i_, 64));                                    \
            r_ |= (uint128_t)(uint64_t)(BODY(double, f64)) << (64 * i_);                         \
        }                                                                                        \
        return r_;                                                                               \
    }
#define FD_BITS_OF(T, F, x) (sizeof(T) == 4 ? (uint64_t)as_u32((float)(x)) : as_u64((double)(x)))
#define FD_MASK_OF(T, cond) ((cond) ? (sizeof(T) == 4 ? (uint64_t)UINT32_MAX : UINT64_MAX) : 0)
#define FD_FADD(T, F) FD_BITS_OF(T, F, (T)(a + b))
#define FD_FSUB(T, F) FD_BITS_OF(T, F, (T)(a - b))
#define FD_FMUL(T, F) FD_BITS_OF(T, F, (T)(a * b))
#define FD_FDIV(T, F) FD_BITS_OF(T, F, (T)(a / b))
#define FD_FMIN_X86(T, F) FD_BITS_OF(T, F, F##_min_x86(a, b))
#define FD_FMAX_X86(T, F) FD_BITS_OF(T, F, F##_max_x86(a, b))
#define FD_FMIN_IEEE(T, F) FD_BITS_OF(T, F, F##_min_ieee(a, b))
#define FD_FMAX_IEEE(T, F) FD_BITS_OF(T, F, F##_max_ieee(a, b))
#define FD_FMIN_NUM(T, F) FD_BITS_OF(T, F, F##_min_num(a, b))
#define FD_FMAX_NUM(T, F) FD_BITS_OF(T, F, F##_max_num(a, b))
#define FD_FSQRT(T, F) FD_BITS_OF(T, F, F##_sqrt(a))
#define FD_FNEG(T, F) FD_BITS_OF(T, F, -a)
#define FD_FABS(T, F) FD_BITS_OF(T, F, F##_abs(a))
#define FD_OEQ(T, F) FD_MASK_OF(T, a == b)
#define FD_OGT(T, F) FD_MASK_OF(T, a > b)
#define FD_OGE(T, F) FD_MASK_OF(T, a >= b)
#define FD_OLT(T, F) FD_MASK_OF(T, a < b)
#define FD_OLE(T, F) FD_MASK_OF(T, a <= b)
#define FD_ONE(T, F) FD_MASK_OF(T, __builtin_islessgreater(a, b))
#define FD_ORD(T, F) FD_MASK_OF(T, !__builtin_isunordered(a, b))
#define FD_UNO(T, F) FD_MASK_OF(T, __builtin_isunordered(a, b))
#define FD_UEQ(T, F) FD_MASK_OF(T, !__builtin_islessgreater(a, b))
#define FD_UGT(T, F) FD_MASK_OF(T, !(a <= b))
#define FD_UGE(T, F) FD_MASK_OF(T, !(a < b))
#define FD_ULT(T, F) FD_MASK_OF(T, !(a >= b))
#define FD_ULE(T, F) FD_MASK_OF(T, !(a > b))
#define FD_UNE(T, F) FD_MASK_OF(T, !(a == b))
#if !defined(FD_VNATIVE)
FD_VF2(fadd, FD_FADD)
FD_VF2(fsub, FD_FSUB)
FD_VF2(fmul, FD_FMUL)
FD_VF2(fdiv, FD_FDIV)
FD_VF2(fmin_x86_, FD_FMIN_X86)
FD_VF2(fmax_x86_, FD_FMAX_X86)
#endif
FD_VF2(fmin_ieee, FD_FMIN_IEEE)
FD_VF2(fmax_ieee, FD_FMAX_IEEE)
#if !defined(FD_VNATIVE)
FD_VF2(fmin_num, FD_FMIN_NUM)
FD_VF2(fmax_num, FD_FMAX_NUM)
FD_VF1(fsqrt, FD_FSQRT)
FD_VF1(fneg, FD_FNEG)
FD_VF1(fabs, FD_FABS)
FD_VF2(fcmp_oeq, FD_OEQ)
FD_VF2(fcmp_ogt, FD_OGT)
FD_VF2(fcmp_oge, FD_OGE)
FD_VF2(fcmp_olt, FD_OLT)
FD_VF2(fcmp_ole, FD_OLE)
FD_VF2(fcmp_one, FD_ONE)
FD_VF2(fcmp_ord, FD_ORD)
FD_VF2(fcmp_uno, FD_UNO)
FD_VF2(fcmp_ueq, FD_UEQ)
FD_VF2(fcmp_ugt, FD_UGT)
FD_VF2(fcmp_uge, FD_UGE)
FD_VF2(fcmp_ult, FD_ULT)
FD_VF2(fcmp_ule, FD_ULE)
FD_VF2(fcmp_une, FD_UNE)
#define FD_RTZ(T, F) FD_BITS_OF(T, F, sizeof(T) == 4 ? (T)__builtin_truncf(a) : (T)__builtin_trunc(a))
#define FD_RDN(T, F) FD_BITS_OF(T, F, sizeof(T) == 4 ? (T)__builtin_floorf(a) : (T)__builtin_floor(a))
#define FD_RUP(T, F) FD_BITS_OF(T, F, sizeof(T) == 4 ? (T)__builtin_ceilf(a) : (T)__builtin_ceil(a))
#define FD_RNE(T, F) FD_BITS_OF(T, F, sizeof(T) == 4 ? (T)__builtin_nearbyintf(a) : (T)__builtin_nearbyint(a))
#define FD_RNA(T, F) FD_BITS_OF(T, F, sizeof(T) == 4 ? (T)__builtin_roundf(a) : (T)__builtin_round(a))
FD_VF1(fround_rtz, FD_RTZ)
FD_VF1(fround_rdn, FD_RDN)
FD_VF1(fround_rup, FD_RUP)
FD_VF1(fround_rne, FD_RNE)
FD_VF1(fround_rna, FD_RNA)
FD_INLINE uint128_t v_fmuladd32x4(uint128_t a_, uint128_t b_, uint128_t c_) {
    uint128_t r_ = 0;
    for (unsigned i_ = 0; i_ < 4; i_++)
        r_ |= (uint128_t)as_u32(__builtin_fmaf(as_f32((uint32_t)FD_LANE(a_, i_, 32)), as_f32((uint32_t)FD_LANE(b_, i_, 32)),
                                               as_f32((uint32_t)FD_LANE(c_, i_, 32)))) << (32 * i_);
    return r_;
}
FD_INLINE uint128_t v_fmuladd64x2(uint128_t a_, uint128_t b_, uint128_t c_) {
    uint128_t r_ = 0;
    for (unsigned i_ = 0; i_ < 2; i_++)
        r_ |= (uint128_t)as_u64(__builtin_fma(as_f64((uint64_t)FD_LANE(a_, i_, 64)), as_f64((uint64_t)FD_LANE(b_, i_, 64)),
                                              as_f64((uint64_t)FD_LANE(c_, i_, 64)))) << (64 * i_);
    return r_;
}
#endif


/* Lane conversions: `v_<op><from>to<to>x<lanes>` (operand lanes of `from` bits, result lanes of
 * `to` bits), returning the result's exact type; float lane conversions on 32/64-bit lanes. */
#define FD_VCONV(NAME, FROM, TO, N, RT, BODY)                                                      \
    FD_INLINE RT v_##NAME##FROM##to##TO##x##N(uint128_t a_) {                                    \
        const unsigned from_ = FROM, to_ = TO;                                                   \
        uint128_t r_ = 0;                                                                        \
        for (unsigned i_ = 0; i_ < N; i_++) {                                                    \
            uint128_t a = FD_LANE(a_, i_, FROM);                                                 \
            r_ |= ((uint128_t)(BODY) & fdp_mask(TO)) << (TO * i_);                               \
        }                                                                                        \
        (void)from_;                                                                             \
        (void)to_;                                                                               \
        return (RT)r_;                                                                           \
    }
#define FD_VWIDEN(NAME, BODY)                                                                      \
    FD_VCONV(NAME, 8, 16, 8, uint128_t, BODY) FD_VCONV(NAME, 8, 32, 4, uint128_t, BODY)          \
    FD_VCONV(NAME, 8, 64, 2, uint128_t, BODY) FD_VCONV(NAME, 16, 32, 4, uint128_t, BODY)         \
    FD_VCONV(NAME, 16, 64, 2, uint128_t, BODY) FD_VCONV(NAME, 32, 64, 2, uint128_t, BODY)
#define FD_VNARROW(NAME, BODY)                                                                     \
    FD_VCONV(NAME, 16, 8, 8, uint64_t, BODY) FD_VCONV(NAME, 32, 8, 4, uint32_t, BODY)            \
    FD_VCONV(NAME, 64, 8, 2, uint16_t, BODY) FD_VCONV(NAME, 32, 16, 4, uint64_t, BODY)           \
    FD_VCONV(NAME, 64, 16, 2, uint32_t, BODY) FD_VCONV(NAME, 64, 32, 2, uint64_t, BODY)
#if !defined(FD_VNATIVE)
FD_VWIDEN(zext, a)
FD_VWIDEN(sext, (uint128_t)sext(a, from_))
FD_VNARROW(trunc, a)
FD_VNARROW(truncsatu, truncsat_u_w(a, to_))
FD_VNARROW(truncsats, truncsat_s_w(sext(a, from_), to_))
FD_VNARROW(truncsatsu, truncsat_su_w(sext(a, from_), to_))
#endif

#define FD_VF_CONV(NAME, BODY32, BODY64)                                                          \
    FD_INLINE uint128_t v_##NAME##32x4(uint128_t a_) {                                           \
        uint128_t r_ = 0;                                                                        \
        for (unsigned i_ = 0; i_ < 4; i_++) {                                                    \
            uint32_t a = (uint32_t)FD_LANE(a_, i_, 32);                                          \
            r_ |= (uint128_t)(uint32_t)(BODY32) << (32 * i_);                                    \
        }                                                                                        \
        return r_;                                                                               \
    }                                                                                            \
    FD_INLINE uint128_t v_##NAME##64x2(uint128_t a_) {                                           \
        uint128_t r_ = 0;                                                                        \
        for (unsigned i_ = 0; i_ < 2; i_++) {                                                    \
            uint64_t a = (uint64_t)FD_LANE(a_, i_, 64);                                          \
            r_ |= (uint128_t)(uint64_t)(BODY64) << (64 * i_);                                    \
        }                                                                                        \
        return r_;                                                                               \
    }
#if !defined(FD_VNATIVE)
FD_VF_CONV(sitof, as_u32((float)(int32_t)a), as_u64((double)(int64_t)a))
FD_VF_CONV(uitof, as_u32((float)a), as_u64((double)a))
FD_VF_CONV(ftosi_rtz, f32_to_i32_trunc(as_f32(a)), f64_to_i64_trunc(as_f64(a)))
FD_VF_CONV(ftosi_rne, f32_to_i32_nearest(as_f32(a)), f64_to_i64_nearest(as_f64(a)))
#endif
FD_VF_CONV(ftoui_rtz, f32_to_u32_trunc(as_f32(a)), f64_to_u64_trunc(as_f64(a)))
FD_VF_CONV(ftoui_rne, f32_to_u32_nearest(as_f32(a)), f64_to_u64_nearest(as_f64(a)))
/* binary32 lanes to binary64 lanes, and back (the result is the low 64 bits). */
#if !defined(FD_VNATIVE)
FD_INLINE uint128_t v_fconvert32to64x2(uint64_t a_) {
    return (uint128_t)as_u64((double)as_f32((uint32_t)a_)) | (uint128_t)as_u64((double)as_f32((uint32_t)(a_ >> 32))) << 64;
}
FD_INLINE uint64_t v_fconvert64to32x2(uint128_t a_) {
    return (uint64_t)as_u32((float)as_f64((uint64_t)a_)) | (uint64_t)as_u32((float)as_f64((uint64_t)(a_ >> 64))) << 32;
}
#endif

#if defined(FD_VNATIVE)
#define FDN_INLINE static inline __attribute__((unused, always_inline))
#define FDN_V(T, B) T __attribute__((vector_size(B)))
#define FDN_S(L, B) FDN_V(int##L##_t, B)
#define FDN_U(L, B) FDN_V(uint##L##_t, B)
#define FDN_FT32 float
#define FDN_FT64 double
#define FDN_F(L, B) FDN_V(FDN_FT##L, B)
#define FDN_C128 uint128_t
#define FDN_C256 v256_t
#define FDN_CV128(x) ((uint128_t)(x))
#define FDN_CV256(x) ((v256_t){0} + (x))
#define FDN_BC(T, x) __builtin_bit_cast(T, x)
#define FDN_SPLAT(a, x) ((__typeof__(a)){0} + (__typeof__((a)[0]))(x))
#define FDN_ID(...) __VA_ARGS__

#define FDN_K1(NAME, L, N, W, T, EXPR)                                                             \
    FDN_INLINE FDN_C##W v_##NAME##L##x##N(FDN_C##W a_) {                                         \
        const int lane_ = L;                                                                     \
        T(L, W / 8) a = FDN_BC(T(L, W / 8), a_);                                                 \
        (void)lane_;                                                                             \
        return FDN_BC(FDN_C##W, EXPR);                                                           \
    }
#define FDN_K2(NAME, L, N, W, T, EXPR)                                                             \
    FDN_INLINE FDN_C##W v_##NAME##L##x##N(FDN_C##W a_, FDN_C##W b_) {                            \
        const int lane_ = L;                                                                     \
        T(L, W / 8) a = FDN_BC(T(L, W / 8), a_), b = FDN_BC(T(L, W / 8), b_);                    \
        (void)lane_;                                                                             \
        return FDN_BC(FDN_C##W, EXPR);                                                           \
    }
#define FDN_K3(NAME, L, N, W, T, EXPR)                                                             \
    FDN_INLINE FDN_C##W v_##NAME##L##x##N(FDN_C##W a_, FDN_C##W b_, FDN_C##W c_) {               \
        T(L, W / 8) a = FDN_BC(T(L, W / 8), a_), b = FDN_BC(T(L, W / 8), b_), c = FDN_BC(T(L, W / 8), c_); \
        return FDN_BC(FDN_C##W, EXPR);                                                           \
    }
#define FDN_KSH(NAME, L, N, W, T, EXPR)                                                            \
    FDN_INLINE FDN_C##W v_##NAME##L##x##N(FDN_C##W a_, uint128_t b_) {                           \
        const int lane_ = L;                                                                     \
        T(L, W / 8) a = FDN_BC(T(L, W / 8), a_);                                                 \
        int b = b_ >= L ? L : (int)b_;                                                           \
        return FDN_BC(FDN_C##W, EXPR);                                                           \
    }
#define FDN_KSEL(NAME, L, N, W, T, EXPR)                                                           \
    FDN_INLINE FDN_C##W v_select##L##x##N(FDN_C##W m_, FDN_C##W a_, FDN_C##W b_) {               \
        FDN_S(L, W / 8) m = FDN_BC(FDN_S(L, W / 8), m_) < 0;                                     \
        FDN_S(L, W / 8) a = FDN_BC(FDN_S(L, W / 8), a_), b = FDN_BC(FDN_S(L, W / 8), b_);        \
        return FDN_BC(FDN_C##W, (a & m) | (b & ~m));                                             \
    }
#define FDN_ALL(KIND, NAME, T, EXPR)                                                               \
    KIND(NAME, 8, 16, 128, T, EXPR) KIND(NAME, 16, 8, 128, T, EXPR)                              \
    KIND(NAME, 32, 4, 128, T, EXPR) KIND(NAME, 64, 2, 128, T, EXPR)                              \
    KIND(NAME, 8, 32, 256, T, EXPR) KIND(NAME, 16, 16, 256, T, EXPR)                             \
    KIND(NAME, 32, 8, 256, T, EXPR) KIND(NAME, 64, 4, 256, T, EXPR)
#define FDN_FALL(KIND, NAME, EXPR)                                                                 \
    KIND(NAME, 32, 4, 128, FDN_F, EXPR) KIND(NAME, 64, 2, 128, FDN_F, EXPR)                      \
    KIND(NAME, 32, 8, 256, FDN_F, EXPR) KIND(NAME, 64, 4, 256, FDN_F, EXPR)

FDN_ALL(FDN_K2, add, FDN_U, a + b)
FDN_ALL(FDN_K2, sub, FDN_U, a - b)
FDN_ALL(FDN_K2, mul, FDN_U, a * b)
FDN_ALL(FDN_K2, and, FDN_U, a & b)
FDN_ALL(FDN_K2, or, FDN_U, a | b)
FDN_ALL(FDN_K2, xor, FDN_U, a ^ b)
FDN_ALL(FDN_K2, umin, FDN_U, __builtin_elementwise_min(a, b))
FDN_ALL(FDN_K2, umax, FDN_U, __builtin_elementwise_max(a, b))
FDN_ALL(FDN_K2, smin, FDN_S, __builtin_elementwise_min(a, b))
FDN_ALL(FDN_K2, smax, FDN_S, __builtin_elementwise_max(a, b))
FDN_ALL(FDN_K2, addsatu, FDN_U, __builtin_elementwise_add_sat(a, b))
FDN_ALL(FDN_K2, subsatu, FDN_U, __builtin_elementwise_sub_sat(a, b))
FDN_ALL(FDN_K2, addsats, FDN_S, __builtin_elementwise_add_sat(a, b))
FDN_ALL(FDN_K2, subsats, FDN_S, __builtin_elementwise_sub_sat(a, b))
FDN_ALL(FDN_K2, eq, FDN_U, a == b)
FDN_ALL(FDN_K2, ne, FDN_U, a != b)
FDN_ALL(FDN_K2, ult, FDN_U, a < b)
FDN_ALL(FDN_K2, ule, FDN_U, a <= b)
FDN_ALL(FDN_K2, ugt, FDN_U, a > b)
FDN_ALL(FDN_K2, uge, FDN_U, a >= b)
FDN_ALL(FDN_K2, slt, FDN_S, a < b)
FDN_ALL(FDN_K2, sle, FDN_S, a <= b)
FDN_ALL(FDN_K2, sgt, FDN_S, a > b)
FDN_ALL(FDN_K2, sge, FDN_S, a >= b)
FDN_ALL(FDN_K1, not, FDN_U, ~a)
FDN_ALL(FDN_K1, neg, FDN_U, -a)
FDN_ALL(FDN_KSH, shl, FDN_U, b >= lane_ ? a ^ a : a << FDN_SPLAT(a, b))
FDN_ALL(FDN_KSH, lshr, FDN_U, b >= lane_ ? a ^ a : a >> FDN_SPLAT(a, b))
FDN_ALL(FDN_KSH, ashr, FDN_S, a >> FDN_SPLAT(a, b >= lane_ ? lane_ - 1 : b))
FDN_ALL(FDN_KSEL, select, FDN_S, 0)

#define FDN_SHLV(a, b) ((__typeof__(a))(b < lane_) & (a << (b & (lane_ - 1))))
#define FDN_LSHRV(a, b) ((__typeof__(a))(b < lane_) & (a >> (b & (lane_ - 1))))
#define FDN_ASHRV(a, b) (a >> ((b & ~((b < 0) | (b >= lane_))) | (FDN_SPLAT(b, lane_ - 1) & ((b < 0) | (b >= lane_)))))
FDN_K2(shlv, 8, 16, 128, FDN_U, FDN_SHLV(a, b))
FDN_K2(shlv, 16, 8, 128, FDN_U, FDN_SHLV(a, b))
FDN_K2(shlv, 32, 4, 128, FDN_S, __builtin_ia32_psllv4si(a, b))
FDN_K2(shlv, 64, 2, 128, FDN_S, __builtin_ia32_psllv2di(a, b))
FDN_K2(shlv, 8, 32, 256, FDN_U, FDN_SHLV(a, b))
FDN_K2(shlv, 16, 16, 256, FDN_U, FDN_SHLV(a, b))
FDN_K2(shlv, 32, 8, 256, FDN_S, __builtin_ia32_psllv8si(a, b))
FDN_K2(shlv, 64, 4, 256, FDN_S, __builtin_ia32_psllv4di(a, b))
FDN_K2(lshrv, 8, 16, 128, FDN_U, FDN_LSHRV(a, b))
FDN_K2(lshrv, 16, 8, 128, FDN_U, FDN_LSHRV(a, b))
FDN_K2(lshrv, 32, 4, 128, FDN_S, __builtin_ia32_psrlv4si(a, b))
FDN_K2(lshrv, 64, 2, 128, FDN_S, __builtin_ia32_psrlv2di(a, b))
FDN_K2(lshrv, 8, 32, 256, FDN_U, FDN_LSHRV(a, b))
FDN_K2(lshrv, 16, 16, 256, FDN_U, FDN_LSHRV(a, b))
FDN_K2(lshrv, 32, 8, 256, FDN_S, __builtin_ia32_psrlv8si(a, b))
FDN_K2(lshrv, 64, 4, 256, FDN_S, __builtin_ia32_psrlv4di(a, b))
FDN_K2(ashrv, 8, 16, 128, FDN_S, FDN_ASHRV(a, b))
FDN_K2(ashrv, 16, 8, 128, FDN_S, FDN_ASHRV(a, b))
FDN_K2(ashrv, 32, 4, 128, FDN_S, __builtin_ia32_psrav4si(a, b))
FDN_K2(ashrv, 64, 2, 128, FDN_S, FDN_ASHRV(a, b))
FDN_K2(ashrv, 8, 32, 256, FDN_S, FDN_ASHRV(a, b))
FDN_K2(ashrv, 16, 16, 256, FDN_S, FDN_ASHRV(a, b))
FDN_K2(ashrv, 32, 8, 256, FDN_S, __builtin_ia32_psrav8si(a, b))
FDN_K2(ashrv, 64, 4, 256, FDN_S, FDN_ASHRV(a, b))

#define FDN_MULHI(a, b, WT) __builtin_convertvector((__builtin_convertvector(a, WT) * __builtin_convertvector(b, WT)) >> lane_, __typeof__(a))
FDN_K2(mulhiu, 8, 16, 128, FDN_U, FDN_MULHI(a, b, FDN_U(16, 32)))
FDN_K2(mulhiu, 16, 8, 128, FDN_U, FDN_MULHI(a, b, FDN_U(32, 32)))
FDN_K2(mulhiu, 32, 4, 128, FDN_U, FDN_MULHI(a, b, FDN_U(64, 32)))
FDN_K2(mulhiu, 16, 16, 256, FDN_U, FDN_MULHI(a, b, FDN_U(32, 64)))
FDN_K2(mulhiu, 32, 8, 256, FDN_U, FDN_MULHI(a, b, FDN_U(64, 64)))
FDN_K2(mulhis, 8, 16, 128, FDN_S, FDN_MULHI(a, b, FDN_S(16, 32)))
FDN_K2(mulhis, 16, 8, 128, FDN_S, FDN_MULHI(a, b, FDN_S(32, 32)))
FDN_K2(mulhis, 32, 4, 128, FDN_S, FDN_MULHI(a, b, FDN_S(64, 32)))
FDN_K2(mulhis, 16, 16, 256, FDN_S, FDN_MULHI(a, b, FDN_S(32, 64)))
FDN_K2(mulhis, 32, 8, 256, FDN_S, FDN_MULHI(a, b, FDN_S(64, 64)))
FD_V2(mulhiu, 64, 2, mulhi_u_w(a, b, bits_))
FD_V2(mulhis, 64, 2, mulhi_s_w(a, b, bits_))
#define FDN_M2(X, p0, p1) X(p0), X(p1)
#define FDN_M4(X, p0, p1, p2, p3) FDN_M2(X, p0, p1), FDN_M2(X, p2, p3)
#define FDN_M8(X, p0, p1, p2, p3, p4, p5, p6, p7) FDN_M4(X, p0, p1, p2, p3), FDN_M4(X, p4, p5, p6, p7)
#define FDN_M16(X, p0, p1, p2, p3, p4, p5, p6, p7, p8, p9, p10, p11, p12, p13, p14, p15) FDN_M8(X, p0, p1, p2, p3, p4, p5, p6, p7), FDN_M8(X, p8, p9, p10, p11, p12, p13, p14, p15)
#define FDN_M32(X, p0, p1, p2, p3, p4, p5, p6, p7, p8, p9, p10, p11, p12, p13, p14, p15, p16, p17, p18, p19, p20, p21, p22, p23, p24, p25, p26, p27, p28, p29, p30, p31) FDN_M16(X, p0, p1, p2, p3, p4, p5, p6, p7, p8, p9, p10, p11, p12, p13, p14, p15), FDN_M16(X, p16, p17, p18, p19, p20, p21, p22, p23, p24, p25, p26, p27, p28, p29, p30, p31)
#define FDN_SI(i) ((i) < 0 ? 0 : (i))
#define FDN_SK(i) ((i) < 0 ? 0 : -1)
#define FDN_SHUF(T, W, a, b, IDX, KEEP)                                                            \
    FDN_BC(FDN_C##W, (T)__builtin_shufflevector(FDN_BC(T, FDN_CV##W(a)), FDN_BC(T, FDN_CV##W(b)), FDN_ID IDX) & (T){ FDN_ID KEEP })
#define FDN_SHUFN(L, N, W, M, a, b, ...) FDN_SHUF(FDN_S(L, W / 8), W, a, b, (M(FDN_SI, __VA_ARGS__)), (M(FDN_SK, __VA_ARGS__)))
#define v_shuffle8x16(a, b, ...) FDN_SHUFN(8, 16, 128, FDN_M16, a, b, __VA_ARGS__)
#define v_shuffle16x8(a, b, ...) FDN_SHUFN(16, 8, 128, FDN_M8, a, b, __VA_ARGS__)
#define v_shuffle32x4(a, b, ...) FDN_SHUFN(32, 4, 128, FDN_M4, a, b, __VA_ARGS__)
#define v_shuffle64x2(a, b, ...) FDN_SHUFN(64, 2, 128, FDN_M2, a, b, __VA_ARGS__)
#define v_shuffle8x32(a, b, ...) FDN_SHUFN(8, 32, 256, FDN_M32, a, b, __VA_ARGS__)
#define v_shuffle16x16(a, b, ...) FDN_SHUFN(16, 16, 256, FDN_M16, a, b, __VA_ARGS__)
#define v_shuffle32x8(a, b, ...) FDN_SHUFN(32, 8, 256, FDN_M8, a, b, __VA_ARGS__)
#define v_shuffle64x4(a, b, ...) FDN_SHUFN(64, 4, 256, FDN_M4, a, b, __VA_ARGS__)
#define v_shuffle128x2(a, b, i0, i1)                                                               \
    FDN_SHUF(FDN_S(64, 32), 256, a, b, (FDN_SI(i0) * 2, FDN_SI(i0) * 2 + 1, FDN_SI(i1) * 2, FDN_SI(i1) * 2 + 1), \
             (FDN_SK(i0), FDN_SK(i0), FDN_SK(i1), FDN_SK(i1)))

FDN_FALL(FDN_K2, fadd, a + b)
FDN_FALL(FDN_K2, fsub, a - b)
FDN_FALL(FDN_K2, fmul, a * b)
FDN_FALL(FDN_K2, fdiv, a / b)
FDN_FALL(FDN_K2, fmin_num, __builtin_elementwise_min(a, b))
FDN_FALL(FDN_K2, fmax_num, __builtin_elementwise_max(a, b))
FDN_FALL(FDN_K1, fsqrt, __builtin_elementwise_sqrt(a))
FDN_FALL(FDN_K1, fneg, -a)
FDN_FALL(FDN_K1, fabs, __builtin_elementwise_abs(a))
FDN_FALL(FDN_K3, fmuladd, __builtin_elementwise_fma(a, b, c))
FDN_FALL(FDN_K1, fround_rtz, __builtin_elementwise_trunc(a))
FDN_FALL(FDN_K1, fround_rdn, __builtin_elementwise_floor(a))
FDN_FALL(FDN_K1, fround_rup, __builtin_elementwise_ceil(a))
FDN_FALL(FDN_K1, fround_rne, __builtin_elementwise_roundeven(a))
FDN_FALL(FDN_K1, fround_rna, __builtin_elementwise_round(a))
FDN_FALL(FDN_K2, fcmp_oeq, a == b)
FDN_FALL(FDN_K2, fcmp_ogt, a > b)
FDN_FALL(FDN_K2, fcmp_oge, a >= b)
FDN_FALL(FDN_K2, fcmp_olt, a < b)
FDN_FALL(FDN_K2, fcmp_ole, a <= b)
FDN_FALL(FDN_K2, fcmp_one, (a < b) | (a > b))
FDN_FALL(FDN_K2, fcmp_ord, (a == a) & (b == b))
FDN_FALL(FDN_K2, fcmp_uno, (a != a) | (b != b))
FDN_FALL(FDN_K2, fcmp_ueq, ~((a < b) | (a > b)))
FDN_FALL(FDN_K2, fcmp_ugt, ~(a <= b))
FDN_FALL(FDN_K2, fcmp_uge, ~(a < b))
FDN_FALL(FDN_K2, fcmp_ult, ~(a >= b))
FDN_FALL(FDN_K2, fcmp_ule, ~(a > b))
FDN_FALL(FDN_K2, fcmp_une, a != b)
FDN_K2(fmin_x86_, 32, 4, 128, FDN_F, __builtin_ia32_minps(a, b))
FDN_K2(fmin_x86_, 64, 2, 128, FDN_F, __builtin_ia32_minpd(a, b))
FDN_K2(fmin_x86_, 32, 8, 256, FDN_F, __builtin_ia32_minps256(a, b))
FDN_K2(fmin_x86_, 64, 4, 256, FDN_F, __builtin_ia32_minpd256(a, b))
FDN_K2(fmax_x86_, 32, 4, 128, FDN_F, __builtin_ia32_maxps(a, b))
FDN_K2(fmax_x86_, 64, 2, 128, FDN_F, __builtin_ia32_maxpd(a, b))
FDN_K2(fmax_x86_, 32, 8, 256, FDN_F, __builtin_ia32_maxps256(a, b))
FDN_K2(fmax_x86_, 64, 4, 256, FDN_F, __builtin_ia32_maxpd256(a, b))
FDN_K1(sitof, 32, 4, 128, FDN_S, __builtin_convertvector(a, FDN_F(32, 16)))
FDN_K1(sitof, 64, 2, 128, FDN_S, __builtin_convertvector(a, FDN_F(64, 16)))
FDN_K1(sitof, 32, 8, 256, FDN_S, __builtin_convertvector(a, FDN_F(32, 32)))
FDN_K1(sitof, 64, 4, 256, FDN_S, __builtin_convertvector(a, FDN_F(64, 32)))
FDN_K1(uitof, 32, 4, 128, FDN_U, __builtin_convertvector(a, FDN_F(32, 16)))
FDN_K1(uitof, 64, 2, 128, FDN_U, __builtin_convertvector(a, FDN_F(64, 16)))
FDN_K1(uitof, 32, 8, 256, FDN_U, __builtin_convertvector(a, FDN_F(32, 32)))
FDN_K1(uitof, 64, 4, 256, FDN_U, __builtin_convertvector(a, FDN_F(64, 32)))
FDN_K1(ftosi_rtz, 32, 4, 128, FDN_F, __builtin_ia32_cvttps2dq(a))
FDN_K1(ftosi_rtz, 32, 8, 256, FDN_F, __builtin_ia32_cvttps2dq256(a))
FDN_K1(ftosi_rne, 32, 4, 128, FDN_F, __builtin_ia32_cvtps2dq(a))
FDN_K1(ftosi_rne, 32, 8, 256, FDN_F, __builtin_ia32_cvtps2dq256(a))
FDN_INLINE uint128_t v_ftosi_rtz64x2(uint128_t a_) {
    FDN_F(64, 16) a = FDN_BC(FDN_F(64, 16), a_);
    return (uint128_t)f64_to_i64_trunc(a[0]) | (uint128_t)f64_to_i64_trunc(a[1]) << 64;
}
FDN_INLINE uint128_t v_ftosi_rne64x2(uint128_t a_) {
    FDN_F(64, 16) a = FDN_BC(FDN_F(64, 16), a_);
    return (uint128_t)f64_to_i64_nearest(a[0]) | (uint128_t)f64_to_i64_nearest(a[1]) << 64;
}

#define FDN_CVT(NAME, FROM, TO, N, IT, OT, ET, RT, EXPR)                                         \
    FDN_INLINE OT v_##NAME##FROM##to##TO##x##N(IT a_) {                                          \
        const int to_ = TO;                                                                      \
        ET(FROM, N * FROM / 8) a = FDN_BC(ET(FROM, N * FROM / 8), a_);                           \
        (void)to_;                                                                               \
        return FDN_BC(OT, __builtin_convertvector(EXPR, RT(TO, N * TO / 8)));                    \
    }
#define FDN_WIDEN(NAME, ET, RT)                                                                    \
    FDN_CVT(NAME, 8, 16, 8, uint64_t, uint128_t, ET, RT, a)                                     \
    FDN_CVT(NAME, 8, 32, 4, uint32_t, uint128_t, ET, RT, a)                                     \
    FDN_CVT(NAME, 8, 64, 2, uint16_t, uint128_t, ET, RT, a)                                     \
    FDN_CVT(NAME, 16, 32, 4, uint64_t, uint128_t, ET, RT, a)                                    \
    FDN_CVT(NAME, 16, 64, 2, uint32_t, uint128_t, ET, RT, a)                                    \
    FDN_CVT(NAME, 32, 64, 2, uint64_t, uint128_t, ET, RT, a)                                    \
    FDN_CVT(NAME, 8, 16, 16, uint128_t, v256_t, ET, RT, a)                                      \
    FDN_CVT(NAME, 8, 32, 8, uint64_t, v256_t, ET, RT, a)                                        \
    FDN_CVT(NAME, 8, 64, 4, uint32_t, v256_t, ET, RT, a)                                        \
    FDN_CVT(NAME, 16, 32, 8, uint128_t, v256_t, ET, RT, a)                                      \
    FDN_CVT(NAME, 16, 64, 4, uint64_t, v256_t, ET, RT, a)                                       \
    FDN_CVT(NAME, 32, 64, 4, uint128_t, v256_t, ET, RT, a)
FDN_WIDEN(zext, FDN_U, FDN_U)
FDN_WIDEN(sext, FDN_S, FDN_S)
#define FDN_NARROW(NAME, ET, RT, EXPR)                                                             \
    FDN_CVT(NAME, 16, 8, 8, uint128_t, uint64_t, ET, RT, EXPR)                                  \
    FDN_CVT(NAME, 32, 8, 4, uint128_t, uint32_t, ET, RT, EXPR)                                  \
    FDN_CVT(NAME, 64, 8, 2, uint128_t, uint16_t, ET, RT, EXPR)                                  \
    FDN_CVT(NAME, 32, 16, 4, uint128_t, uint64_t, ET, RT, EXPR)                                 \
    FDN_CVT(NAME, 64, 16, 2, uint128_t, uint32_t, ET, RT, EXPR)                                 \
    FDN_CVT(NAME, 64, 32, 2, uint128_t, uint64_t, ET, RT, EXPR)                                 \
    FDN_CVT(NAME, 16, 8, 16, v256_t, uint128_t, ET, RT, EXPR)                                   \
    FDN_CVT(NAME, 32, 8, 8, v256_t, uint64_t, ET, RT, EXPR)                                     \
    FDN_CVT(NAME, 64, 8, 4, v256_t, uint32_t, ET, RT, EXPR)                                     \
    FDN_CVT(NAME, 32, 16, 8, v256_t, uint128_t, ET, RT, EXPR)                                   \
    FDN_CVT(NAME, 64, 16, 4, v256_t, uint64_t, ET, RT, EXPR)                                    \
    FDN_CVT(NAME, 64, 32, 4, v256_t, uint128_t, ET, RT, EXPR)
#define FDN_CLAMP(a, lo, hi) __builtin_elementwise_min(__builtin_elementwise_max(a, FDN_SPLAT(a, lo)), FDN_SPLAT(a, hi))
FDN_NARROW(trunc, FDN_U, FDN_U, a)
FDN_NARROW(truncsatu, FDN_U, FDN_U, __builtin_elementwise_min(a, FDN_SPLAT(a, (1ULL << to_) - 1)))
FDN_NARROW(truncsats, FDN_S, FDN_S, FDN_CLAMP(a, -(1LL << (to_ - 1)), (1LL << (to_ - 1)) - 1))
FDN_NARROW(truncsatsu, FDN_S, FDN_U, FDN_CLAMP(a, 0, (1LL << to_) - 1))
FDN_CVT(sitof, 32, 64, 2, uint64_t, uint128_t, FDN_S, FDN_F, a)
FDN_CVT(sitof, 32, 64, 4, uint128_t, v256_t, FDN_S, FDN_F, a)
FDN_CVT(uitof, 32, 64, 2, uint64_t, uint128_t, FDN_U, FDN_F, a)
FDN_CVT(uitof, 32, 64, 4, uint128_t, v256_t, FDN_U, FDN_F, a)
FDN_CVT(fconvert, 32, 64, 2, uint64_t, uint128_t, FDN_F, FDN_F, a)
FDN_CVT(fconvert, 32, 64, 4, uint128_t, v256_t, FDN_F, FDN_F, a)
FDN_CVT(fconvert, 64, 32, 2, uint128_t, uint64_t, FDN_F, FDN_F, a)
FDN_CVT(fconvert, 64, 32, 4, v256_t, uint128_t, FDN_F, FDN_F, a)
FDN_INLINE uint64_t v_ftosi_rtz64to32x2(uint128_t a_) {
    return (uint64_t)FDN_BC(uint128_t, __builtin_ia32_cvttpd2dq(FDN_BC(FDN_F(64, 16), a_)));
}
FDN_INLINE uint128_t v_ftosi_rtz64to32x4(v256_t a_) {
    return FDN_BC(uint128_t, __builtin_ia32_cvttpd2dq256(FDN_BC(FDN_F(64, 32), a_)));
}
FDN_INLINE uint64_t v_ftosi_rne64to32x2(uint128_t a_) {
    return (uint64_t)FDN_BC(uint128_t, __builtin_ia32_cvtpd2dq(FDN_BC(FDN_F(64, 16), a_)));
}
FDN_INLINE uint128_t v_ftosi_rne64to32x4(v256_t a_) {
    return FDN_BC(uint128_t, __builtin_ia32_cvtpd2dq256(FDN_BC(FDN_F(64, 32), a_)));
}

FDN_INLINE uint128_t trunc128_256(v256_t a) { return FDN_BC(uint128_t, __builtin_shufflevector(a, a, 0, 1)); }
FDN_INLINE uint64_t trunc64_256(v256_t a) { return a[0]; }
FDN_INLINE uint32_t trunc32_256(v256_t a) { return (uint32_t)a[0]; }
FDN_INLINE uint16_t trunc16_256(v256_t a) { return (uint16_t)a[0]; }
FDN_INLINE uint8_t trunc8_256(v256_t a) { return (uint8_t)a[0]; }
FDN_INLINE uint64_t fdn_bits256(v256_t a, unsigned lo) {
    unsigned i = lo / 64, s = lo % 64;
    uint64_t r = a[i & 3] >> s;
    if (s && i < 3)
        r |= a[(i + 1) & 3] << (64 - s);
    return r;
}
FDN_INLINE uint128_t extract128_256(v256_t a, unsigned lo) {
    if (lo == 0)
        return trunc128_256(a);
    if (lo == 128)
        return FDN_BC(uint128_t, __builtin_shufflevector(a, a, 2, 3));
    return (uint128_t)fdn_bits256(a, lo) | (uint128_t)(lo + 64 < 256 ? fdn_bits256(a, lo + 64) : 0) << 64;
}
FDN_INLINE uint64_t extract64_256(v256_t a, unsigned lo) { return lo % 64 == 0 ? a[(lo / 64) & 3] : fdn_bits256(a, lo); }
FDN_INLINE uint32_t extract32_256(v256_t a, unsigned lo) { return (uint32_t)fdn_bits256(a, lo); }
FDN_INLINE uint16_t extract16_256(v256_t a, unsigned lo) { return (uint16_t)fdn_bits256(a, lo); }
FDN_INLINE uint8_t extract8_256(v256_t a, unsigned lo) { return (uint8_t)fdn_bits256(a, lo); }
FDN_INLINE bool extract1_256(v256_t a, unsigned lo) { return fdn_bits256(a, lo) & 1; }
FDN_INLINE v256_t zext256_128(uint128_t a) {
    return __builtin_shufflevector(FDN_BC(FDN_U(64, 16), a), (FDN_U(64, 16)){0}, 0, 1, 2, 3);
}
FDN_INLINE v256_t zext256_96(uint128_t a) { return zext256_128(a & fdp_mask(96)); }
FDN_INLINE v256_t zext256_64(uint64_t a) { return (v256_t){ a, 0, 0, 0 }; }
FDN_INLINE v256_t zext256_32(uint32_t a) { return (v256_t){ a, 0, 0, 0 }; }
FDN_INLINE v256_t zext256_16(uint16_t a) { return (v256_t){ a, 0, 0, 0 }; }
FDN_INLINE v256_t zext256_8(uint8_t a) { return (v256_t){ a, 0, 0, 0 }; }
FDN_INLINE v256_t concat256_128(uint128_t high, uint128_t low) {
    return __builtin_shufflevector(FDN_BC(FDN_U(64, 16), low), FDN_BC(FDN_U(64, 16), high), 0, 1, 2, 3);
}
FDN_INLINE v256_t concat192_64(uint64_t high, uint128_t low) { return (v256_t){ (uint64_t)low, (uint64_t)(low >> 64), high, 0 }; }
FDN_INLINE v256_t concat192_128(uint128_t high, uint64_t low) { return (v256_t){ low, (uint64_t)high, (uint64_t)(high >> 64), 0 }; }
FDN_INLINE v256_t concat256_64(uint64_t high, v256_t low) { return (v256_t){ low[0], low[1], low[2], high }; }
FDN_INLINE v256_t concat256_192(v256_t high, uint64_t low) { return (v256_t){ low, high[0], high[1], high[2] }; }
FDN_INLINE v256_t and256(v256_t a, v256_t b) { return a & b; }
FDN_INLINE v256_t or256(v256_t a, v256_t b) { return a | b; }
FDN_INLINE v256_t xor256(v256_t a, v256_t b) { return a ^ b; }
FDN_INLINE v256_t not256(v256_t a) { return ~a; }
FDN_INLINE bool eq1_256(v256_t a, v256_t b) { return __builtin_reduce_or(a ^ b) == 0; }
FDN_INLINE bool ne1_256(v256_t a, v256_t b) { return __builtin_reduce_or(a ^ b) != 0; }
FDN_INLINE bool slt1_256(v256_t a, v256_t b) {
    if (a[3] != b[3])
        return (int64_t)a[3] < (int64_t)b[3];
    if (a[2] != b[2])
        return a[2] < b[2];
    if (a[1] != b[1])
        return a[1] < b[1];
    return a[0] < b[0];
}
#endif


#if defined(__x86_64__)
typedef float fdp_v4sf __attribute__((vector_size(16)));
typedef char fdp_v16qi __attribute__((vector_size(16)));
typedef long long fdp_v2di __attribute__((vector_size(16)));
FD_INLINE fdp_v4sf fdp_ps(uint128_t x) { fdp_v4sf v; __builtin_memcpy(&v, &x, 16); return v; }
FD_INLINE fdp_v16qi fdp_qi(uint128_t x) { fdp_v16qi v; __builtin_memcpy(&v, &x, 16); return v; }
FD_INLINE fdp_v2di fdp_di(uint128_t x) { fdp_v2di v; __builtin_memcpy(&v, &x, 16); return v; }
#define fdp_bits128(v) __extension__({ __typeof__(v) v_ = (v); uint128_t x_; __builtin_memcpy(&x_, &v_, 16); x_; })
FD_INLINE void pause(void) { __builtin_ia32_pause(); }
FD_INLINE void lfence(void) { __builtin_ia32_lfence(); }
FD_INLINE void mfence(void) { __builtin_ia32_mfence(); }
FD_INLINE void sfence(void) { __builtin_ia32_sfence(); }
#define prefetch_nta(p) __builtin_prefetch((const void *)(uintptr_t)(p), 0, 0)
#define prefetch_t0(p) __builtin_prefetch((const void *)(uintptr_t)(p), 0, 3)
#define prefetch_t1(p) __builtin_prefetch((const void *)(uintptr_t)(p), 0, 2)
#define prefetch_t2(p) __builtin_prefetch((const void *)(uintptr_t)(p), 0, 1)
#define prefetch_w(p) __builtin_prefetch((const void *)(uintptr_t)(p), 1, 3)
FD_INLINE uint128_t rsqrtps(uint128_t x) { return fdp_bits128(__builtin_ia32_rsqrtps(fdp_ps(x))); }
FD_INLINE uint128_t rcpps(uint128_t x) { return fdp_bits128(__builtin_ia32_rcpps(fdp_ps(x))); }
FD_INLINE uint32_t rsqrtss(uint32_t x) { return as_u32(__builtin_ia32_rsqrtss((fdp_v4sf){ as_f32(x), 0, 0, 0 })[0]); }
FD_INLINE uint32_t rcpss(uint32_t x) { return as_u32(__builtin_ia32_rcpss((fdp_v4sf){ as_f32(x), 0, 0, 0 })[0]); }
typedef double fdp_v2df __attribute__((vector_size(16)));
typedef char fdp_v32qi __attribute__((vector_size(32)));
typedef float fdp_v8sf __attribute__((vector_size(32)));
typedef double fdp_v4df __attribute__((vector_size(32)));
#define fdp_vec(T, x) __extension__({ __typeof__(x) x_ = (x); T v_; __builtin_memcpy(&v_, &x_, sizeof(v_)); v_; })
#define movemask8x16(x) ((uint32_t)__builtin_ia32_pmovmskb128(fdp_vec(fdp_v16qi, (x))))
#define movemask32x4(x) ((uint32_t)__builtin_ia32_movmskps(fdp_vec(fdp_v4sf, (x))))
#define movemask64x2(x) ((uint32_t)__builtin_ia32_movmskpd(fdp_vec(fdp_v2df, (x))))
#if defined(__AVX__)
#define movemask32x8(x) ((uint32_t)__builtin_ia32_movmskps256(fdp_vec(fdp_v8sf, (x))))
#define movemask64x4(x) ((uint32_t)__builtin_ia32_movmskpd256(fdp_vec(fdp_v4df, (x))))
#define atomic_add8(p, v) __atomic_fetch_add((uint8_t *)(uintptr_t)(p), (uint8_t)(v), __ATOMIC_SEQ_CST)
#define atomic_sub8(p, v) __atomic_fetch_sub((uint8_t *)(uintptr_t)(p), (uint8_t)(v), __ATOMIC_SEQ_CST)
#define atomic_and8(p, v) __atomic_fetch_and((uint8_t *)(uintptr_t)(p), (uint8_t)(v), __ATOMIC_SEQ_CST)
#define atomic_or8(p, v) __atomic_fetch_or((uint8_t *)(uintptr_t)(p), (uint8_t)(v), __ATOMIC_SEQ_CST)
#define atomic_xor8(p, v) __atomic_fetch_xor((uint8_t *)(uintptr_t)(p), (uint8_t)(v), __ATOMIC_SEQ_CST)
#define atomic_xchg8(p, v) __atomic_exchange_n((uint8_t *)(uintptr_t)(p), (uint8_t)(v), __ATOMIC_SEQ_CST)
#define atomic_cas8(p, e, n) __sync_val_compare_and_swap((uint8_t *)(uintptr_t)(p), (uint8_t)(e), (uint8_t)(n))
#define atomic_add16(p, v) __atomic_fetch_add((uint16_t *)(uintptr_t)(p), (uint16_t)(v), __ATOMIC_SEQ_CST)
#define atomic_sub16(p, v) __atomic_fetch_sub((uint16_t *)(uintptr_t)(p), (uint16_t)(v), __ATOMIC_SEQ_CST)
#define atomic_and16(p, v) __atomic_fetch_and((uint16_t *)(uintptr_t)(p), (uint16_t)(v), __ATOMIC_SEQ_CST)
#define atomic_or16(p, v) __atomic_fetch_or((uint16_t *)(uintptr_t)(p), (uint16_t)(v), __ATOMIC_SEQ_CST)
#define atomic_xor16(p, v) __atomic_fetch_xor((uint16_t *)(uintptr_t)(p), (uint16_t)(v), __ATOMIC_SEQ_CST)
#define atomic_xchg16(p, v) __atomic_exchange_n((uint16_t *)(uintptr_t)(p), (uint16_t)(v), __ATOMIC_SEQ_CST)
#define atomic_cas16(p, e, n) __sync_val_compare_and_swap((uint16_t *)(uintptr_t)(p), (uint16_t)(e), (uint16_t)(n))
#define atomic_add32(p, v) __atomic_fetch_add((uint32_t *)(uintptr_t)(p), (uint32_t)(v), __ATOMIC_SEQ_CST)
#define atomic_sub32(p, v) __atomic_fetch_sub((uint32_t *)(uintptr_t)(p), (uint32_t)(v), __ATOMIC_SEQ_CST)
#define atomic_and32(p, v) __atomic_fetch_and((uint32_t *)(uintptr_t)(p), (uint32_t)(v), __ATOMIC_SEQ_CST)
#define atomic_or32(p, v) __atomic_fetch_or((uint32_t *)(uintptr_t)(p), (uint32_t)(v), __ATOMIC_SEQ_CST)
#define atomic_xor32(p, v) __atomic_fetch_xor((uint32_t *)(uintptr_t)(p), (uint32_t)(v), __ATOMIC_SEQ_CST)
#define atomic_xchg32(p, v) __atomic_exchange_n((uint32_t *)(uintptr_t)(p), (uint32_t)(v), __ATOMIC_SEQ_CST)
#define atomic_cas32(p, e, n) __sync_val_compare_and_swap((uint32_t *)(uintptr_t)(p), (uint32_t)(e), (uint32_t)(n))
#define atomic_add64(p, v) __atomic_fetch_add((uint64_t *)(uintptr_t)(p), (uint64_t)(v), __ATOMIC_SEQ_CST)
#define atomic_sub64(p, v) __atomic_fetch_sub((uint64_t *)(uintptr_t)(p), (uint64_t)(v), __ATOMIC_SEQ_CST)
#define atomic_and64(p, v) __atomic_fetch_and((uint64_t *)(uintptr_t)(p), (uint64_t)(v), __ATOMIC_SEQ_CST)
#define atomic_or64(p, v) __atomic_fetch_or((uint64_t *)(uintptr_t)(p), (uint64_t)(v), __ATOMIC_SEQ_CST)
#define atomic_xor64(p, v) __atomic_fetch_xor((uint64_t *)(uintptr_t)(p), (uint64_t)(v), __ATOMIC_SEQ_CST)
#define atomic_xchg64(p, v) __atomic_exchange_n((uint64_t *)(uintptr_t)(p), (uint64_t)(v), __ATOMIC_SEQ_CST)
#define atomic_cas64(p, e, n) __sync_val_compare_and_swap((uint64_t *)(uintptr_t)(p), (uint64_t)(e), (uint64_t)(n))
#endif
#if defined(__AVX2__)
#define movemask8x32(x) ((uint32_t)__builtin_ia32_pmovmskb256(fdp_vec(fdp_v32qi, (x))))
#endif
#if defined(__SSSE3__)
FD_INLINE uint128_t pshufb(uint128_t a, uint128_t b) { return fdp_bits128(__builtin_ia32_pshufb128(fdp_qi(a), fdp_qi(b))); }
#endif
#if defined(__AES__)
FD_INLINE uint128_t aesenc(uint128_t a, uint128_t k) { return fdp_bits128(__builtin_ia32_aesenc128(fdp_di(a), fdp_di(k))); }
FD_INLINE uint128_t aesenclast(uint128_t a, uint128_t k) { return fdp_bits128(__builtin_ia32_aesenclast128(fdp_di(a), fdp_di(k))); }
FD_INLINE uint128_t aesdec(uint128_t a, uint128_t k) { return fdp_bits128(__builtin_ia32_aesdec128(fdp_di(a), fdp_di(k))); }
FD_INLINE uint128_t aesdeclast(uint128_t a, uint128_t k) { return fdp_bits128(__builtin_ia32_aesdeclast128(fdp_di(a), fdp_di(k))); }
FD_INLINE uint128_t aesimc(uint128_t a) { return fdp_bits128(__builtin_ia32_aesimc128(fdp_di(a))); }
#define aeskeygenassist(a, i) fdp_bits128(__builtin_ia32_aeskeygenassist128(fdp_di(a), (i)))
#endif
#if defined(__PCLMUL__)
#define pclmulqdq(a, b, i) fdp_bits128(__builtin_ia32_pclmulqdq128(fdp_di(a), fdp_di(b), (i)))
#endif
#if defined(__BMI2__)
FD_INLINE uint64_t pdep(uint64_t a, uint64_t m) { return __builtin_ia32_pdep_di(a, m); }
FD_INLINE uint64_t pext(uint64_t a, uint64_t m) { return __builtin_ia32_pext_di(a, m); }
#endif
#if defined(__SSE4_2__)
FD_INLINE uint32_t crc32_8(uint32_t c, uint8_t d) { return __builtin_ia32_crc32qi(c, d); }
FD_INLINE uint32_t crc32_16(uint32_t c, uint16_t d) { return __builtin_ia32_crc32hi(c, d); }
FD_INLINE uint32_t crc32_32(uint32_t c, uint32_t d) { return __builtin_ia32_crc32si(c, d); }
FD_INLINE uint32_t crc32_64(uint32_t c, uint64_t d) { return (uint32_t)__builtin_ia32_crc32di(c, d); }
#endif
FD_INLINE void cpuid(uint32_t a, uint32_t c, void *oa, void *ob, void *oc, void *od) {
    uint32_t ra, rb, rc, rd;
    __asm__ volatile("cpuid" : "=a"(ra), "=b"(rb), "=c"(rc), "=d"(rd) : "a"(a), "c"(c));
    if (oa) *(uint32_t *)oa = ra;
    if (ob) *(uint32_t *)ob = rb;
    if (oc) *(uint32_t *)oc = rc;
    if (od) *(uint32_t *)od = rd;
}
FD_INLINE void xgetbv(uint32_t c, void *olo, void *ohi) {
    uint32_t lo, hi;
    __asm__ volatile("xgetbv" : "=a"(lo), "=d"(hi) : "c"(c));
    if (olo) *(uint32_t *)olo = lo;
    if (ohi) *(uint32_t *)ohi = hi;
}
FD_INLINE void rdtsc(void *olo, void *ohi) {
    uint32_t lo, hi;
    __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi));
    if (olo) *(uint32_t *)olo = lo;
    if (ohi) *(uint32_t *)ohi = hi;
}
#endif

#endif
