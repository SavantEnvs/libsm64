// fuzz_mario: the Mario simulation driven through the public libsm64 API.
//
// Input: collision geometry (sm64_static_surfaces_load), a spawn point (sm64_mario_create, which
// must return -1 when there is no floor below), then an op stream of per-frame controller inputs
// (sm64_mario_tick) and the sm64_set_mario_* / sm64_mario_* state setters a game integration calls.
// Reaches the mario action state machines, mario_step, surface collision, the geo/graph renderer
// and gfx_adapter.
//
// State: sm64_global_init() tears down and re-creates all library state (surfaces, Marios, anims)
// on every input; the synthetic ROM it reads is built once and never written.
#include "sm64_fuzz_common.h"
#include "sm64_actions.h"

#define MAX_SURFACES 64
#define MAX_OPS 512
#define MAX_TICKS 300

static void noop_debug(const char *msg) { (void)msg; }

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  struct sm64f_reader r = {data, size};
  sm64_register_debug_print_function(noop_debug);
  sm64_global_init(sm64f_base_rom(), sm64f_texture_buf());

  static struct SM64Surface surfaces[MAX_SURFACES];
  uint32_t n = sm64f_u8(&r) % MAX_SURFACES + 1;
  for (uint32_t i = 0; i < n; i++) sm64f_surface(&r, &surfaces[i]);
  sm64_static_surfaces_load(surfaces, n);

  float x = sm64f_coord(&r), y = sm64f_coord(&r), z = sm64f_coord(&r);
  int32_t id = sm64_mario_create(x, y, z);
  if (id >= 0) {
    struct SM64MarioInputs in;
    struct SM64MarioState st;
    struct SM64MarioGeometryBuffers *geo = sm64f_geo_buffers();
    int ticks = 0;
    int16_t last_frame = 0; /* st.animFrame of the last tick (0 before the first) */
    for (int op = 0; op < MAX_OPS && sm64f_left(&r) && ticks < MAX_TICKS; op++) {
      switch (sm64f_u8(&r) % 20) {
      case 0: case 1: case 2: case 3: case 4: case 5: { /* ticks dominate */
        int frames = sm64f_u8(&r) % 16 + 1;
        in.camLookX = sm64f_axis(&r); in.camLookZ = sm64f_axis(&r);
        in.stickX = sm64f_axis(&r); in.stickY = sm64f_axis(&r);
        uint8_t b = sm64f_u8(&r);
        in.buttonA = b & 1; in.buttonB = (b >> 1) & 1; in.buttonZ = (b >> 2) & 1;
        for (int f = 0; f < frames && ticks < MAX_TICKS; f++, ticks++) { sm64_mario_tick(id, &in, &st, geo); last_frame = st.animFrame; }
        break;
      }
      /* the action is one of the ACT_* ids of src/decomp/include/sm64.h that the action state
         machines handle (sm64_actions.h); the action argument is free-form per action */
      case 6: sm64_set_mario_action(id, sm64f_action(sm64f_u32(&r))); break;
      case 7: { uint32_t a = sm64f_action(sm64f_u32(&r)); sm64_set_mario_action_arg(id, a, sm64f_u32(&r)); break; }
      case 8: { float px = sm64f_coord(&r), py = sm64f_coord(&r); sm64_set_mario_position(id, px, py, sm64f_coord(&r)); break; }
      case 9: { float vx = sm64f_coord(&r) / 64.0f, vy = sm64f_coord(&r) / 64.0f; sm64_set_mario_velocity(id, vx, vy, sm64f_coord(&r) / 64.0f); break; }
      case 10: sm64_set_mario_forward_velocity(id, sm64f_coord(&r) / 64.0f); break;
      case 11: sm64_set_mario_health(id, sm64f_u16(&r)); break;
      case 12: sm64_set_mario_water_level(id, sm64f_s16(&r)); break;
      case 13: sm64_set_mario_gas_level(id, sm64f_s16(&r)); break;
      case 14: {
        uint32_t dmg = sm64f_u8(&r), sub = sm64f_u32(&r);
        float px = sm64f_coord(&r), py = sm64f_coord(&r);
        sm64_mario_take_damage(id, dmg, sub, px, py, sm64f_coord(&r));
        break;
      }
      case 15: {
        /* capFlag is one of the cap kinds a cap object grants (MARIO_NORMAL/VANISH/METAL/WING_CAP) */
        uint32_t cap = 1u << (sm64f_u8(&r) % 4);
        uint16_t t = sm64f_u16(&r);
        sm64_mario_interact_cap(id, cap, t, 0);
        break;
      }
      case 16: {
        float px = sm64f_coord(&r), py = sm64f_coord(&r), pz = sm64f_coord(&r);
        sm64_mario_attack(id, px, py, pz, (float)sm64f_u16(&r));
        break;
      }
      case 17: {
        uint8_t which = sm64f_u8(&r) % 8;
        if (which == 0) sm64_mario_kill(id);
        else if (which == 1) sm64_mario_heal(id, sm64f_u8(&r));
        else if (which == 2) sm64_set_mario_faceangle(id, sm64f_radians(&r));
        else if (which == 3) { float ax = sm64f_radians(&r), ay = sm64f_radians(&r); sm64_set_mario_angle(id, ax, ay, sm64f_radians(&r)); }
        else if (which == 4) sm64_set_mario_invincibility(id, sm64f_s16(&r));
        else if (which == 5) sm64_mario_extend_cap(id, sm64f_u16(&r));
        /* flags are MARIO_* bits (src/decomp/include/sm64.h, gMarioState->flags) */
        else if (which == 6) sm64_set_mario_state(id, sm64f_u32(&r) & SM64F_MARIO_FLAGS_MASK);
        else {
          /* A caller syncs a frame it read from SM64MarioState.animFrame of an earlier tick (the
             frame counter geo_update_animation_frame keeps, never negative; retrieve_animation_index
             clamps frames past the end but not below 0). So pass the last tick's frame plus a small
             offset, kept non-negative. */
          int f = last_frame + (int)(sm64f_u8(&r) % 33) - 16;
          sm64_set_mario_anim_frame(id, (int16_t)(f < 0 ? 0 : f));
        }
        break;
      }
      case 18:
        /* animID indexes the animation table loaded from the ROM, which holds one entry per
           MARIO_ANIM_* id; the API documents ids from that enum. */
        sm64_set_mario_animation(id, sm64f_u8(&r) % SM64_NUM_MARIO_ANIMS);
        break;
      case 19: { /* drop Mario somewhere else entirely: re-create on the same geometry */
        sm64_mario_delete(id);
        float px = sm64f_coord(&r), py = sm64f_coord(&r);
        id = sm64_mario_create(px, py, sm64f_coord(&r));
        if (id < 0) goto done;
        break;
      }
      }
    }
    sm64_mario_delete(id);
  }
done:
  sm64_global_terminate();
  return 0;
}
