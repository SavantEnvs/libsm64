// Force-included (-include) into every libsm64 source of the *fuzz* build only (mayhem/build.sh).
// It places all of the library's writable globals (initialised and zero-initialised, including
// function-local statics) into two dedicated output sections, so a harness can snapshot the
// library's pristine fresh-process state once and restore it before each input
// (mayhem/harnesses/sm64_state.h). The section names contain a '.', so ASan still instruments
// these globals with redzones (it skips only sections named like C identifiers). Code and
// read-only data are untouched; the selftest build does not use this header.
#pragma clang section bss = "sm64.state.bss" data = "sm64.state.data"
