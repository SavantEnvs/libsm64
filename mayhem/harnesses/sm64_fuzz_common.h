// Shared helpers for the libsm64 fuzz harnesses and the mayhem/sm64_selftest known-answer test.
//
// libsm64 needs an SM64 (US) ROM image: sm64_global_init() decodes Mario's texture (an MIO0 blob)
// and animation table out of it and sm64_audio_init() parses the CTL/TBL/SEQ sound banks. The real
// ROM is copyrighted, so we build a minimal synthetic one in memory: a valid MIO0 blob of the right
// decompressed size and a stub animation table with one tiny animation per Mario animation id. The
// API takes the ROM as a bare pointer and reads fixed offsets up to 8 MB (audio memcpy's exactly
// 0x800000), so the buffer is always a full 8 MB.
#ifndef SM64_FUZZ_COMMON_H
#define SM64_FUZZ_COMMON_H

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "libsm64.h"

#define SM64_ROM_SIZE 0x800000u
#define SM64_ROM_TEX_OFFSET 1132368u /* load_tex_data.c: MIO0 texture blob */
#define SM64_ROM_ANIM_OFFSET 0x4EC000u /* load_anim_data.c: Mario animation table */
#define SM64_ROM_CTL_OFFSET 0x57B720u /* load_audio_data.c */
#define SM64_ROM_TBL_OFFSET 0x593560u
#define SM64_ROM_SEQ_OFFSET 0x7B0860u
#define SM64_ROM_BANKSETS_OFFSET 0x7CC621u
#define SM64_NUM_MARIO_ANIMS 0xD1 /* number of MARIO_ANIM_* ids */

static inline void sm64f_w32(uint8_t *p, uint32_t v) {
  p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v;
}
static inline void sm64f_w16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }

// Fills an 8 MB (zeroed) buffer with the synthetic ROM.
static inline void sm64f_build_rom(uint8_t *rom) {
  memset(rom, 0, SM64_ROM_SIZE);
  uint8_t *t = rom + SM64_ROM_TEX_OFFSET;
  memcpy(t, "MIO0", 4);
  sm64f_w32(t + 4, 41104);          /* decompressed size of the texture blob */
  sm64f_w32(t + 8, 16 + 5138);      /* compressed-data offset */
  sm64f_w32(t + 12, 16 + 5138);     /* uncompressed-data offset */
  memset(t + 16, 0xFF, 5138);       /* layout bits: all literals */
  uint8_t *a = rom + SM64_ROM_ANIM_OFFSET;
  sm64f_w32(a, SM64_NUM_MARIO_ANIMS);
  uint32_t base = 8 + SM64_NUM_MARIO_ANIMS * 8;
  for (int i = 0; i < SM64_NUM_MARIO_ANIMS; i++) {
    uint32_t off = base + (uint32_t)i * 544;
    sm64f_w32(a + 8 + i * 8, off);
    sm64f_w32(a + 8 + i * 8 + 4, 544);
    uint8_t *h = a + off;
    sm64f_w16(h + 8, 10);   /* loopEnd */
    sm64f_w16(h + 10, 20);  /* bone count */
    sm64f_w32(h + 12, 536); /* values offset */
    sm64f_w32(h + 16, 24);  /* index offset */
    sm64f_w32(h + 20, 540); /* end offset */
    for (int k = 0; k < 256; k += 2) { sm64f_w16(h + 24 + k * 2, 1); sm64f_w16(h + 24 + k * 2 + 2, 0); }
  }
}

// The synthetic ROM, built once and never written afterwards.
static inline const uint8_t *sm64f_base_rom(void) {
  static uint8_t *rom;
  if (!rom) {
    rom = (uint8_t *)malloc(SM64_ROM_SIZE);
    sm64f_build_rom(rom);
  }
  return rom;
}

static inline uint8_t *sm64f_texture_buf(void) {
  static uint8_t *tex;
  if (!tex) tex = (uint8_t *)malloc(4 * SM64_TEXTURE_WIDTH * SM64_TEXTURE_HEIGHT);
  return tex;
}

// Geometry output buffers, sized as libsm64.h documents (SM64_GEO_MAX_TRIANGLES).
static inline struct SM64MarioGeometryBuffers *sm64f_geo_buffers(void) {
  static struct SM64MarioGeometryBuffers b;
  if (!b.position) {
    b.position = (float *)malloc(sizeof(float) * 9 * SM64_GEO_MAX_TRIANGLES);
    b.normal = (float *)malloc(sizeof(float) * 9 * SM64_GEO_MAX_TRIANGLES);
    b.color = (float *)malloc(sizeof(float) * 9 * SM64_GEO_MAX_TRIANGLES);
    b.uv = (float *)malloc(sizeof(float) * 6 * SM64_GEO_MAX_TRIANGLES);
  }
  b.numTrianglesUsed = 0;
  return &b;
}

// A tiny cursor over the fuzz input; reads past the end yield zeros.
struct sm64f_reader {
  const uint8_t *p;
  size_t n;
};
static inline int sm64f_left(const struct sm64f_reader *r) { return r->n > 0; }
static inline uint8_t sm64f_u8(struct sm64f_reader *r) {
  if (!r->n) return 0;
  r->n--;
  return *r->p++;
}
static inline uint16_t sm64f_u16(struct sm64f_reader *r) {
  uint16_t hi = sm64f_u8(r);
  return (uint16_t)((hi << 8) | sm64f_u8(r));
}
static inline int16_t sm64f_s16(struct sm64f_reader *r) { return (int16_t)sm64f_u16(r); }
static inline uint32_t sm64f_u32(struct sm64f_reader *r) {
  uint32_t hi = sm64f_u16(r);
  return (hi << 16) | sm64f_u16(r);
}
// Coordinates: SM64 geometry is 16-bit, so world positions are drawn from the s16 range.
static inline float sm64f_coord(struct sm64f_reader *r) { return (float)sm64f_s16(r); }
// Angles the API takes in radians (sm64_set_mario_angle/faceangle convert them to s16 binary
// angles, so the documented range is [-pi, pi]).
static inline float sm64f_radians(struct sm64f_reader *r) { return (float)sm64f_s16(r) / 10430.38f; }
// Euler angles the API takes in degrees (surface object transforms; [-180, 180]).
static inline float sm64f_degrees(struct sm64f_reader *r) { return (float)sm64f_s16(r) / 182.05f; }
// Stick / camera axes in [-1, 1].
static inline float sm64f_axis(struct sm64f_reader *r) { return (float)(int8_t)sm64f_u8(r) / 127.0f; }

static inline void sm64f_surface(struct sm64f_reader *r, struct SM64Surface *s) {
  s->type = sm64f_s16(r);
  /* SM64Surface.force on the moving-quicksand types (SURFACE_*_MOVING_QUICKSAND,
     src/decomp/include/surface_terrains.h) is packed as (speedIndex << 8) | (angle >> 8) with
     speedIndex 0..3: game/mario_step.c indexes the 4-entry sMovingSandSpeeds[] with force >> 8.
     The other force types (flowing water, horizontal wind) only use the low byte as an angle. */
  {
    uint8_t speed = sm64f_u8(r) % 4;
    s->force = (int16_t)((speed << 8) | sm64f_u8(r));
  }
  /* SM64Surface.terrain is a TERRAIN_* id (src/decomp/include/surface_terrains.h: TERRAIN_GRASS 0 ..
     TERRAIN_SLIDE 6); the library indexes sTerrainSounds[7][6] with it (game/mario.c). */
  s->terrain = sm64f_u16(r) % 7;
  for (int v = 0; v < 3; v++)
    for (int c = 0; c < 3; c++) s->vertices[v][c] = sm64f_s16(r);
}

#endif
