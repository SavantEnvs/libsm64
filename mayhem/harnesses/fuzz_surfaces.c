// fuzz_surfaces: collision geometry bookkeeping and queries through the public libsm64 API.
//
// Input: static surfaces, then an op stream that creates / moves / deletes surface objects
// (sm64_surface_object_*), runs the sm64_surface_find_* collision queries at fuzzed points, and
// optionally ticks a Mario so platform displacement runs against moving objects.
//
// State: sm64_global_init() resets all surfaces and Marios on every input. Object ids passed to
// move/delete are fuzzed freely: the library range-checks them itself.
#include "sm64_fuzz_common.h"

#define MAX_STATIC 32
#define MAX_OBJ_SURFACES 16
#define MAX_OPS 256

static void noop_debug(const char *msg) { (void)msg; }

static void read_transform(struct sm64f_reader *r, struct SM64ObjectTransform *t) {
  for (int i = 0; i < 3; i++) t->position[i] = sm64f_coord(r);
  for (int i = 0; i < 3; i++) t->eulerRotation[i] = sm64f_degrees(r);
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  struct sm64f_reader r = {data, size};
  sm64_register_debug_print_function(noop_debug);
  sm64_global_init(sm64f_base_rom(), sm64f_texture_buf());

  static struct SM64Surface surfaces[MAX_STATIC > MAX_OBJ_SURFACES ? MAX_STATIC : MAX_OBJ_SURFACES];
  uint32_t n = sm64f_u8(&r) % (MAX_STATIC + 1);
  for (uint32_t i = 0; i < n; i++) sm64f_surface(&r, &surfaces[i]);
  sm64_static_surfaces_load(surfaces, n);

  int32_t mario = -1;
  struct SM64MarioInputs in = {0};
  struct SM64MarioState st;
  for (int op = 0; op < MAX_OPS && sm64f_left(&r); op++) {
    switch (sm64f_u8(&r) % 14) {
    case 0: case 1: {
      struct SM64SurfaceObject obj;
      read_transform(&r, &obj.transform);
      obj.surfaceCount = sm64f_u8(&r) % MAX_OBJ_SURFACES + 1;
      for (uint32_t i = 0; i < obj.surfaceCount; i++) sm64f_surface(&r, &surfaces[i]);
      obj.surfaces = surfaces;
      sm64_surface_object_create(&obj);
      break;
    }
    case 2: case 3: {
      uint32_t oid = sm64f_u8(&r);
      struct SM64ObjectTransform t;
      read_transform(&r, &t);
      sm64_surface_object_move(oid, &t);
      break;
    }
    case 4: sm64_surface_object_delete(sm64f_u8(&r)); break;
    case 5: {
      float x = sm64f_coord(&r), y = sm64f_coord(&r), z = sm64f_coord(&r);
      float off = sm64f_coord(&r), rad = (float)sm64f_u8(&r);
      sm64_surface_find_wall_collision(&x, &y, &z, off, rad);
      break;
    }
    case 6: {
      struct SM64WallCollisionData cd;
      memset(&cd, 0, sizeof cd);
      cd.x = sm64f_coord(&r); cd.y = sm64f_coord(&r); cd.z = sm64f_coord(&r);
      cd.offsetY = sm64f_coord(&r); cd.radius = (float)sm64f_u8(&r);
      sm64_surface_find_wall_collisions(&cd);
      break;
    }
    case 7: {
      struct SM64SurfaceCollisionData *ceil = NULL;
      float x = sm64f_coord(&r), y = sm64f_coord(&r);
      sm64_surface_find_ceil(x, y, sm64f_coord(&r), &ceil);
      break;
    }
    case 8: {
      struct SM64FloorCollisionData *fd = NULL;
      float x = sm64f_coord(&r), y = sm64f_coord(&r);
      sm64_surface_find_floor_height_and_data(x, y, sm64f_coord(&r), &fd);
      break;
    }
    case 9: {
      struct SM64SurfaceCollisionData *floor = NULL;
      float x = sm64f_coord(&r), y = sm64f_coord(&r);
      sm64_surface_find_floor(x, y, sm64f_coord(&r), &floor);
      float x2 = sm64f_coord(&r), y2 = sm64f_coord(&r);
      sm64_surface_find_floor_height(x2, y2, sm64f_coord(&r));
      break;
    }
    case 10: { float x = sm64f_coord(&r); sm64_surface_find_water_level(x, sm64f_coord(&r)); break; }
    case 11: { float x = sm64f_coord(&r); sm64_surface_find_poison_gas_level(x, sm64f_coord(&r)); break; }
    case 12:
      if (mario < 0) {
        float x = sm64f_coord(&r), y = sm64f_coord(&r);
        mario = sm64_mario_create(x, y, sm64f_coord(&r));
      }
      break;
    case 13:
      if (mario >= 0) {
        int frames = sm64f_u8(&r) % 8 + 1;
        in.stickX = sm64f_axis(&r); in.stickY = sm64f_axis(&r); in.camLookZ = 1.0f;
        in.buttonA = sm64f_u8(&r) & 1;
        for (int f = 0; f < frames; f++) sm64_mario_tick(mario, &in, &st, sm64f_geo_buffers());
      }
      break;
    }
  }
  sm64_global_terminate();
  return 0;
}
