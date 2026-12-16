// Fresh-process reset of libsm64's global state, for harnesses that re-initialise a subsystem
// that is not designed to be re-initialised (fuzz_audio: sm64_audio_init()).
//
// The fuzz build compiles every library source with mayhem/state_section.h, which puts the
// library's writable globals in the output sections "sm64.state.data" and "sm64.state.bss".
// sm64f_state_snapshot() finds those sections in /proc/self/exe and copies them once, before any
// library code has run; sm64f_state_restore() writes that copy back, so each input starts from
// the same library state a fresh process has. Harness globals are not in those sections.
// The copies bypass ASan (the sections contain the redzones ASan places between globals).
#ifndef SM64_STATE_H
#define SM64_STATE_H

#include <elf.h>
#include <fcntl.h>
#include <link.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

struct sm64f_state_region {
  uint8_t *addr;
  size_t size;
  uint8_t *copy;
};
static struct sm64f_state_region sm64f_state_regions[2];

__attribute__((no_sanitize("address"))) static void sm64f_raw_copy(uint8_t *dst, const uint8_t *src, size_t n) {
  volatile uint8_t *d = dst;
  for (size_t i = 0; i < n; i++) d[i] = src[i];
}

static int sm64f_exe_bias_cb(struct dl_phdr_info *info, size_t size, void *data) {
  (void)size;
  *(uintptr_t *)data = (uintptr_t)info->dlpi_addr; /* the first object is the executable */
  return 1;
}

static void sm64f_state_snapshot(void) {
  int fd = open("/proc/self/exe", O_RDONLY);
  struct stat st;
  if (fd < 0 || fstat(fd, &st) != 0) { perror("sm64_state: /proc/self/exe"); abort(); }
  const uint8_t *img = (const uint8_t *)mmap(NULL, (size_t)st.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
  close(fd);
  if (img == MAP_FAILED) { perror("sm64_state: mmap"); abort(); }
  const Elf64_Ehdr *eh = (const Elf64_Ehdr *)img;
  const Elf64_Shdr *sh = (const Elf64_Shdr *)(img + eh->e_shoff);
  const char *names = (const char *)(img + sh[eh->e_shstrndx].sh_offset);
  uintptr_t bias = 0;
  dl_iterate_phdr(sm64f_exe_bias_cb, &bias);
  static const char *want[2] = {"sm64.state.data", "sm64.state.bss"};
  for (int w = 0; w < 2; w++) {
    for (int i = 0; i < eh->e_shnum; i++) {
      if (strcmp(names + sh[i].sh_name, want[w]) != 0) continue;
      struct sm64f_state_region *r = &sm64f_state_regions[w];
      r->addr = (uint8_t *)(bias + sh[i].sh_addr);
      r->size = sh[i].sh_size;
      r->copy = (uint8_t *)malloc(r->size);
      sm64f_raw_copy(r->copy, r->addr, r->size);
    }
    if (!sm64f_state_regions[w].addr) {
      fprintf(stderr, "sm64_state: section %s not found (library not built with mayhem/state_section.h)\n", want[w]);
      abort();
    }
  }
  munmap((void *)img, (size_t)st.st_size);
}

static void sm64f_state_restore(void) {
  for (int w = 0; w < 2; w++) {
    struct sm64f_state_region *r = &sm64f_state_regions[w];
    sm64f_raw_copy(r->addr, r->copy, r->size);
  }
}

#endif
