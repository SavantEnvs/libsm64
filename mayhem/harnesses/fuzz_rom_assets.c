// fuzz_rom_assets: the ROM asset loaders behind sm64_global_init().
//
// The input supplies the two ROM regions sm64_global_init() parses: Mario's MIO0-compressed
// texture blob (load_tex_data.c -> mio0_decode -> raw2rgba) and the animation table
// (load_anim_data.c). Input layout: BE16 length L, then L bytes copied over the texture region,
// the rest copied over the animation-table region; the remainder of the 8 MB ROM is the synthetic
// one. Then a floor is loaded and Mario is created and ticked so the loaded animations are used.
//
// State: the working ROM copy is restored from the read-only synthetic ROM after every input
// (only the overwritten ranges); sm64_global_init() resets all library state.
#include "sm64_fuzz_common.h"

#define TEX_REGION_MAX (SM64_ROM_ANIM_OFFSET - SM64_ROM_TEX_OFFSET)
#define ANIM_REGION_MAX (SM64_ROM_SIZE - SM64_ROM_ANIM_OFFSET)

static void noop_debug(const char *msg) { (void)msg; }

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  static uint8_t *rom;
  const uint8_t *base = sm64f_base_rom();
  if (!rom) {
    rom = (uint8_t *)malloc(SM64_ROM_SIZE);
    memcpy(rom, base, SM64_ROM_SIZE);
  }
  if (size < 2) return -1;
  size_t tex_len = ((size_t)data[0] << 8) | data[1];
  data += 2; size -= 2;
  if (tex_len > size) tex_len = size;
  size_t anim_len = size - tex_len;
  if (anim_len > ANIM_REGION_MAX) anim_len = ANIM_REGION_MAX;
  memcpy(rom + SM64_ROM_TEX_OFFSET, data, tex_len);
  memcpy(rom + SM64_ROM_ANIM_OFFSET, data + tex_len, anim_len);

  sm64_register_debug_print_function(noop_debug);
  sm64_global_init(rom, sm64f_texture_buf());
  static const struct SM64Surface floor[2] = {
      {0, 0, 0, {{-4000, 0, -4000}, {-4000, 0, 4000}, {4000, 0, 4000}}},
      {0, 0, 0, {{-4000, 0, -4000}, {4000, 0, 4000}, {4000, 0, -4000}}},
  };
  sm64_static_surfaces_load(floor, 2);
  int32_t id = sm64_mario_create(0, 500, 0);
  if (id >= 0) {
    struct SM64MarioInputs in = {0, 1.0f, 0.3f, 1.0f, 0, 0, 0};
    struct SM64MarioState st;
    for (int i = 0; i < 40; i++) {
      in.buttonA = (i / 8) & 1;
      in.buttonB = (i / 13) & 1;
      sm64_mario_tick(id, &in, &st, sm64f_geo_buffers());
    }
    /* walk through every animation id once */
    for (int a = 0; a < SM64_NUM_MARIO_ANIMS; a += 7) {
      sm64_set_mario_animation(id, a);
      sm64_mario_tick(id, &in, &st, sm64f_geo_buffers());
    }
    sm64_mario_delete(id);
  }
  sm64_global_terminate();

  memcpy(rom + SM64_ROM_TEX_OFFSET, base + SM64_ROM_TEX_OFFSET, tex_len);
  memcpy(rom + SM64_ROM_ANIM_OFFSET, base + SM64_ROM_ANIM_OFFSET, anim_len);
  return 0;
}
