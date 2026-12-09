#include "fd_prelude.h"
#include "imports.h"
#include "americas/src/sub_story/game/vehicles/vehicles_14079ccc0.h"
#include "americas/src/sub_story/game/peds/peds_140001000.h"
#include "americas/src/sub_story/game/peds/peds_140003c30.h"
#include "americas/src/sub_story/game/scene/scene_140003fc0.h"
#include "americas/src/sub_story/game/audio/audio_140008bd0.h"
#include "americas/src/sub_story/game/audio/audio_14003c8e0.h"
#include "americas/src/sub_story/game/camera/camera_1400bf270.h"
#include "americas/src/sub_story/game/task/ai_144dc06e0.h"
#include "americas/src/sub_story/game/audio/audio_144dd09f0.h"
#include "americas/src/sub_story/game/audio/audio_144f855e0.h"
#include "americas/src/sub_story/game/audio/audio_1450c1010.h"
#include "americas/src/sub_story/game/renderer/renderer_14517b210.h"
#include "americas/src/sub_story/game/task/ai_1452efd70.h"
#include "americas/src/sub_story/game/audio/audio_1453c8130.h"
#include "americas/src/sub_story/game/streaming/streaming_14550d270.h"
#include "americas/src/sub_story/game/vehicles/vehicles_1456d87f0.h"

void sub_14079ccc0(void)
{
    sub_14079ce40();
    sub_1453c8130(); return;
}

int8_t sub_14079cce0(struct s_14079cce0_0 *a1)
{
    struct s_14079cce0_32 *v1;
    uint64_t v2;

    if ((uint8_t)sub_1450c1010(a1) == 0) {
        return 0;
    }
    if (*(uint64_u *)&g_14ab56e38 != 0) {
        if ((uint8_t)sub_14517b680(a1) != 0) {
            return 0;
        }
    }
    v1 = (struct s_14079cce0_32 *)sub_144f855e0(a1->f0x9c_32);
    if (v1 != NULL && (v1->f0x10_8 & 0x20) != 0) {
        if ((uint8_t)sub_14550d270(a1) != 0) {
            v2 = sub_1452efd70(a1->f0x9c_32);
            return (uint8_t)v2 ^ 1;
        }
    }
    return 0;
}

typedef float vec4f __attribute__((vector_size(16), aligned(16)));

typedef struct s_140003fc0_36 tracked_vehicle_iter_t;

/* Square of the xyz distance between two decompressed positions (w is ignored). */
FD_INLINE float fd_dist_sq(vec4f a, vec4f b)
{
    vec4f d = a - b;
    vec4f sq = d * d;
    vec4f zero = { 0.0f, 0.0f, 0.0f, 0.0f };
    vec4f xyz = __builtin_shufflevector(sq, zero, 0, 1, 2, 7);
    vec4f h = __builtin_ia32_haddps(xyz, xyz);
    return __builtin_ia32_haddps(h, h)[0];
}

/* vsqrtss without the errno fallback that sqrtf() gets under -fmath-errno. */
FD_INLINE float fd_sqrtss(float x)
{
    vec4f v = { x, 0.0f, 0.0f, 0.0f };
    return __builtin_ia32_sqrtss(v)[0];
}

/* Scale applied to the despawn distances: 1.0 while the player is slow
   (normalised speed up to about 0.57), shrinking with the cube of the speed
   beyond that. The pressure kept in g_146ab4ce8 only counts above that. */
float sub_14079cd40(void)
{
    float speed = *(float_u *)&g_14a15e018;
    uint32_t avail = (uint32_t)sub_14079ce10();
    uint32_t threshold = *(uint32_u *)&g_146ab4cac; /* wanted number of vehicles */
    uint32_t deficit = threshold - avail;
    float pressure;

    /* Fewer vehicles than wanted: remember the shortfall as a pressure of at least one half. */
    if (__builtin_expect(!!(threshold > avail), 0)) {
        float ratio = (float)(int64_t)(uint64_t)deficit / (float)(int64_t)(uint64_t)threshold;
        float scaled = f32_max_x86(0.5f, ratio) * *(float_u *)&g_146ab4ccc;
        pressure = *(float_u *)&g_146ab4ce8;
        if (scaled > pressure) {
            pressure = scaled;
            *(float_u *)&g_146ab4ce8 = scaled;
        }
    } else {
        pressure = 1.0f;
        *(float_u *)&g_146ab4ce8 = 1.0f;
    }

    float t = speed * 0.0125f;
    float clamped = (t < 0.0f) ? 0.0f : f32_min_x86(1.0f, t);
    float speed_factor = clamped * (clamped * clamped * 22.0f);
    float combined = f32_max_x86(f32_max_x86(1.0f, speed_factor), pressure);
    return 1.0f / f32_max_x86(1.0f, combined * 0.25f);
}

int32_t sub_14079ce10(void)
{
    uint32_t v1, v2;

    v1 = *(uint32_u *)&g_146ab4ca4;
    v2 = v1 - (uint32_t)sub_14079ce30();
    return v2;
}

int32_t sub_14079ce30(void)
{
    return *(uint32_u *)&g_14a210da8;
}

/* Ages out the vehicles kept alive by the despawn budget: one that has stayed
   too far from the player for longer than its timeout is released.
   Ring buffer header at g_149251b20, 12-byte entries at g_149251b30; the
   branch likelihoods reproduce the original's block order. */
typedef struct {
    uint32_t capacity; /* +0: modulus of the entry index */
    uint32_t count; /* +4 */
    uint32_t head; /* +8: index of the first entry */
    uint32_t tail; /* +12 */
    struct {
        uint32_t handle;
        uint32_t last_seen_ms;
        uint32_t pad_8;
    } entries[1];
} tracked_vehicle_ring_t;

void sub_14079ce40(void)
{
    uint8_t *player = *(ptr_u *)&g_14ab56e38;
    if (player == NULL) {
        return;
    }

    /* Reference point: the player's position in world space. */
    vec4f player_raw_pos = *(const vec4f *)(player + 0x70);
    tracked_vehicle_iter_t next __attribute__((aligned(16))); /* erase result, unused */
    vec4f ref_pos;
    sub_144dc3790(&player_raw_pos, &ref_pos);

    tracked_vehicle_ring_t *ring = (tracked_vehicle_ring_t *)g_149251b20;
    uint32_t i = ring->count - 1;
    if (__builtin_expect(!!((int32_t)i < 0), 1)) {
        return;
    }

    uint32_t now_ms = *(uint32_u *)&g_14abbef40;

    for (; (int32_t)i >= 0; i--) {
        uint32_t raw = ring->head + i;
        uint32_t cap = ring->capacity;
        uint32_t wrap = raw < cap ? 0u : cap;
        uint32_t idx = raw - wrap;
        uint32_t handle = ring->entries[idx].handle;

        if (__builtin_expect(!!(handle == 0x1ffff), 0)) {
            continue;
        }

        /* Forgets handles whose slot is no longer live or belongs to another generation. */
        struct s_14079ce40_32 *pool = *(ptr_u *)&g_14abbe8c8;
        uint32_t slot = handle & 0x1ffff;
        uint32_t slot_flags = *(uint32_u *)(pool->f0x28_64 + ((uint64_t)slot << 2));

        if (__builtin_expect(!!((~slot_flags & pool->f0x30_32) == 0 &&
                                (handle & 0xfffe0000) == (slot_flags & 0x7fe0000) &&
                                pool->f0x0_64 != 0), 1)) {
            uint8_t *veh = (uint8_t *)pool->f0x0_64 + slot * pool->f0x8_32;
            vec4f veh_pos;
            vec4f veh_raw_pos = *(const vec4f *)(veh + 0x70);
            sub_144dc3790(&veh_raw_pos, &veh_pos);

            float dist_sq = fd_dist_sq(veh_pos, ref_pos);
            if (__builtin_expect(!!(10000.0f > dist_sq), 1)) {
                ring->entries[idx].last_seen_ms = now_ms;
                continue;
            }

            /* Vehicle types 9 to 11 and those flagged by sub_144dd09f0 get twice the grace period. */
            float mult;
            if ((uint8_t)(veh[0xfa] - 9) < 3 || __builtin_expect(!!(sub_144dd09f0(*(uint32_u *)(veh + 0x9c)) != 0), 1)) {
                mult = 2.0f;
            } else {
                mult = 1.0f;
            }

            /* 180000 ms up to 100 units away, shrinking to 60000 ms at 600 units. */
            float t = f32_fma(fd_sqrtss(dist_sq), 0.002f, -0.2f);
            float timeout = (t < 0.0f) ? 180000.0f : f32_fma(f32_min_x86(1.0f, t), -120000.0f, 180000.0f);
            if ((uint32_t)(int64_t)(mult * timeout) >= now_ms - ring->entries[idx].last_seen_ms) {
                continue;
            }
        }

        tracked_vehicle_iter_t iter;
        iter.f0x0_64 = (uint64_t)ring->entries;
        iter.f0x8_32 = cap;
        iter.f0xc_32 = raw;
        sub_1456d87f0(&next, &iter);
    }
}
