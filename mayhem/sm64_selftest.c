// sm64_selftest: known-answer checks of libsm64 behaviour on the synthetic ROM (upstream ships no
// test suite; its only test program is an interactive SDL/OpenGL demo that needs a real ROM).
// Prints one "PASS <name>" / "FAIL <name>" line per check; mayhem/test.sh counts them.
#include <math.h>
#include <stdio.h>

#include "harnesses/sm64_fuzz_common.h"

static int failures;
static void check(int ok, const char *name, double got) {
  printf("%s %s (got %g)\n", ok ? "PASS" : "FAIL", name, got);
  if (!ok) failures++;
}

static void flat(struct SM64Surface *s, int y, int half) {
  struct SM64Surface a = {0, 0, 0, {{-half, y, -half}, {-half, y, half}, {half, y, half}}};
  struct SM64Surface b = {0, 0, 0, {{-half, y, -half}, {half, y, half}, {half, y, -half}}};
  s[0] = a; s[1] = b;
}

int main(void) {
  sm64_global_init(sm64f_base_rom(), sm64f_texture_buf());
  struct SM64Surface s[4];
  flat(s, 0, 2000);
  flat(s + 2, 300, 200); /* a raised block's top, centred on (0, 0) */
  for (int i = 2; i < 4; i++)
    for (int v = 0; v < 3; v++) s[i].vertices[v][0] += 1000; /* move it to x = 1000 */
  sm64_static_surfaces_load(s, 4);

  check(sm64_surface_find_floor_height(0, 100, 0) == 0.0f, "floor_height_ground", sm64_surface_find_floor_height(0, 100, 0));
  check(sm64_surface_find_floor_height(1000, 400, 0) == 300.0f, "floor_height_block", sm64_surface_find_floor_height(1000, 400, 0));
  check(sm64_surface_find_floor_height(5000, 100, 5000) < -10000.0f, "floor_height_void", sm64_surface_find_floor_height(5000, 100, 5000));

  int32_t none = sm64_mario_create(5000, 100, 5000);
  check(none == -1, "create_without_floor_fails", none);

  int32_t id = sm64_mario_create(0, 1000, 0);
  check(id >= 0, "create_on_floor", id);
  if (id < 0) goto out;

  struct SM64MarioInputs in = {0, 1.0f, 0, 0, 0, 0, 0};
  struct SM64MarioState st;
  struct SM64MarioGeometryBuffers *geo = sm64f_geo_buffers();
  for (int i = 0; i < 90; i++) sm64_mario_tick(id, &in, &st, geo);
  check(st.position[1] == 0.0f, "falls_and_lands_on_ground", st.position[1]);
  double drift = sqrt(st.position[0] * st.position[0] + st.position[2] * st.position[2]);
  check(drift < 100.0, "lands_near_spawn", drift);
  check(st.health == 0x880, "full_health", st.health);
  check(geo->numTrianglesUsed > 100 && geo->numTrianglesUsed <= SM64_GEO_MAX_TRIANGLES, "renders_mario_mesh", geo->numTrianglesUsed);

  in.stickY = -1.0f; /* push the stick forward (away from the camera looking down +z) */
  for (int i = 0; i < 45; i++) sm64_mario_tick(id, &in, &st, geo);
  double dist = sqrt(st.position[0] * st.position[0] + st.position[2] * st.position[2]);
  check(dist > 200.0, "walks_when_stick_held", dist);
  check(st.forwardVelocity > 10.0f, "has_forward_speed", st.forwardVelocity);

  in.stickY = 0;
  in.buttonA = 1;
  float maxy = 0;
  for (int i = 0; i < 20; i++) {
    sm64_mario_tick(id, &in, &st, geo);
    if (st.position[1] > maxy) maxy = st.position[1];
  }
  check(maxy > 100.0f, "jumps_on_a", maxy);

  sm64_set_mario_position(id, 1000, 600, 0);
  in.buttonA = 0;
  for (int i = 0; i < 60; i++) sm64_mario_tick(id, &in, &st, geo);
  check(st.position[1] == 300.0f, "lands_on_block", st.position[1]);

  sm64_mario_take_damage(id, 2, 0, 0, 0, 0);
  for (int i = 0; i < 60; i++) sm64_mario_tick(id, &in, &st, geo);
  check(st.health < 0x880, "damage_lowers_health", st.health);
  sm64_mario_delete(id);
out:
  sm64_global_terminate();
  printf("DONE failures=%d\n", failures);
  return failures ? 1 : 0;
}
