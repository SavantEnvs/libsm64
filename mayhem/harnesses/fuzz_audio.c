// fuzz_audio: the sound-bank parser and the audio engine behind sm64_audio_init().
//
// The input supplies the ROM regions sm64_audio_init() parses: the CTL (instruments/drums), TBL
// (samples) and SEQ (M64 sequence bytecode) bank files and the bank-set table
// (tools/convUtils.c parse_seqfile/parse_ctl_data, audio/load.c). Each region is a BE16 length
// followed by that many bytes, in that order. The rest of the input is an op stream of
// sm64_play_music / sm64_seq_player_play_sequence / sm64_play_sound* / sm64_audio_tick calls,
// which drives the sequence interpreter (seqplayer.c), playback.c and synthesis.c.
//
// State: every input starts from the library state of a fresh process. The audio engine is not
// built to be re-initialised: sequence players, channels, note pools, load-status tables and the
// sound-request queues in audio/*.c keep whatever the previous input left (e.g. a fuzzed
// defaultBank in gSequencePlayers that sound_reset() then indexes with). So on the first input the
// harness snapshots all of the library's writable globals, and before every sm64_audio_init() it
// restores them (sm64_state.h). Before that restore it frees what the previous init allocated:
// load_audio_banks() deliberately leaks its 8 MB ROM copy and the parsed bank tables ("FIXME:
// rom_copy purposfully leaks here"), which exhausts memory after a few hundred inputs otherwise.
// The working ROM copy is restored after every input. Nothing else is kept between inputs.
#define _GNU_SOURCE /* dl_iterate_phdr, for sm64_state.h */
#include "sm64_fuzz_common.h"
#include "sm64_state.h"

#include "decomp/audio/load_dat.h"
#include "decomp/tools/convUtils.h"

extern unsigned char *gCtlSeqs; /* tools/convUtils.c, freed by ctl_free() */

#define SEQUENCE_PLAYERS 3 /* audio/internal.h: gSequencePlayers[SEQUENCE_PLAYERS] */
#define SEQ_COUNT 0x23 /* include/seq_ids.h: the sequences SM64 (US) ships */
#define SOUND_BANK_COUNT 10 /* audio/external.h: sound bank id = soundBits >> 28 */
#define MAX_OPS 64
#define MAX_TICKS 24

static void noop_debug(const char *msg) { (void)msg; }

static void free_previous_audio_init(void) {
  if (gCtlSeqs) { ctl_free(); gCtlSeqs = NULL; }
  free(gSoundDataADSR); gSoundDataADSR = NULL;
  free(gSoundDataRaw); gSoundDataRaw = NULL;
  free(gMusicData); gMusicData = NULL;
  if (gBankSetsData) { free(gBankSetsData - SM64_ROM_BANKSETS_OFFSET); gBankSetsData = NULL; }
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  static uint8_t *rom;
  const uint8_t *base = sm64f_base_rom();
  if (!rom) {
    sm64f_state_snapshot(); /* before any library code has run */
    rom = (uint8_t *)malloc(SM64_ROM_SIZE);
    memcpy(rom, base, SM64_ROM_SIZE);
  }
  static const uint32_t region_off[4] = {SM64_ROM_CTL_OFFSET, SM64_ROM_TBL_OFFSET, SM64_ROM_SEQ_OFFSET,
                                         SM64_ROM_BANKSETS_OFFSET};
  static const uint32_t region_end[4] = {SM64_ROM_TBL_OFFSET, SM64_ROM_SEQ_OFFSET, SM64_ROM_BANKSETS_OFFSET,
                                         SM64_ROM_SIZE};
  size_t written[4] = {0, 0, 0, 0};
  struct sm64f_reader r = {data, size};
  for (int i = 0; i < 4; i++) {
    size_t len = sm64f_u16(&r);
    if (len > r.n) len = r.n;
    if (len > region_end[i] - region_off[i]) len = region_end[i] - region_off[i];
    memcpy(rom + region_off[i], r.p, len);
    r.p += len; r.n -= len;
    written[i] = len;
  }

  free_previous_audio_init();
  sm64f_state_restore();
  sm64_register_debug_print_function(noop_debug);
  sm64_audio_init(rom);

  static int16_t buf[544 * 2 * 2];
  int ticks = 0;
  for (int op = 0; op < MAX_OPS && sm64f_left(&r) && ticks < MAX_TICKS; op++) {
    switch (sm64f_u8(&r) % 6) {
    case 0: { /* seqArgs = priority << 8 | seqId (seq_ids.h) */
      uint8_t p = sm64f_u8(&r) % SEQUENCE_PLAYERS;
      uint16_t a = sm64f_u16(&r);
      a = (uint16_t)((a & 0xFF00) | ((a & 0x7F) % SEQ_COUNT) | (a & 0x80)); /* 0x80 = SEQ_VARIATION */
      sm64_play_music(p, a, sm64f_u16(&r));
      break;
    }
    case 1: { uint8_t p = sm64f_u8(&r) % SEQUENCE_PLAYERS; uint8_t s = sm64f_u8(&r) % SEQ_COUNT; sm64_seq_player_play_sequence(p, s, sm64f_u16(&r)); break; }
    case 2: {
      uint32_t bits = sm64f_u32(&r);
      bits = ((((bits >> 28) % SOUND_BANK_COUNT)) << 28) | (bits & 0x0FFFFFFFu);
      static float pos[3];
      pos[0] = sm64f_coord(&r); pos[1] = sm64f_coord(&r); pos[2] = sm64f_coord(&r);
      sm64_play_sound((int32_t)bits, pos);
      break;
    }
    case 3: {
      uint32_t bits = sm64f_u32(&r);
      bits = ((((bits >> 28) % SOUND_BANK_COUNT)) << 28) | (bits & 0x0FFFFFFFu);
      sm64_play_sound_global((int32_t)bits);
      break;
    }
    case 4: { /* both take a sequence id (seq_ids.h), like play_music in case 0 */
      uint16_t s = sm64f_u16(&r);
      uint16_t id = (uint16_t)((s >> 1) % SEQ_COUNT);
      if (s & 1) sm64_stop_background_music(id); else sm64_fadeout_background_music(id, sm64f_u16(&r));
      break;
    }
    default: {
      int n = sm64f_u8(&r) % 4 + 1;
      for (int t = 0; t < n && ticks < MAX_TICKS; t++, ticks++) sm64_audio_tick(0, 1100, buf);
      break;
    }
    }
  }
  for (int i = 0; i < 4; i++) memcpy(rom + region_off[i], base + region_off[i], written[i]);
  return 0;
}
