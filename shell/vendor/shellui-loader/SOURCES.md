# GPL loader sources

These files preserve the upstream copyright notices and are covered by GPL-3.0-or-later.
Dcord's own overlay sources under `overlay/src/` are AGPL-3.0-or-later (combined under
GPLv3 section 13).

- https://github.com/erickdavestech/ps5-dualsense-overlay (Common FPS/SimpleFPS derivatives)
- https://github.com/ps5-payload-dev/shsrv (John Tornblom)

Pinned commits: {'pad-overlay-ref': 'e1de419707860a8da01d3604b0b5632771159756', 'shsrv-ref': '6f320637d56d344a0e7797753099e33238bbf146'}

The bridge's `prologue.hpp` is the reference's restrictive instruction decoder.
It rejects relative branches and RIP-relative instructions instead of relocating them.
No artwork, controller overlay, toast, monitor or autoload code is included.

Local change to `pt.c`: attempt restoration of both saved credentials on failure,
and check their readback after a ptrace call.

Local changes for release review R8-1 (2026-11-30): `remote_call.cpp` drives the remote
call on the stopped thread's LWP id, clears TF/DF/NT/RF/AC in RFLAGS for the stager, always
attempts both the FP and the general-register restore, and reports through
`registers_restored` whether SceShellUI may be resumed; `pt.c`/`pt.h` track whether
registers are still dirty; `stable_shellui_injector.cpp` and `stable_elfldr_bridge.c` keep
the target stopped when restoration is not confirmed (since 2026-12-28 they end it instead).

Local changes for release review R8-4 / R8-5 (2026-12-01): `pt.c`/`pt.h` and
`remote_call.cpp` enforce a single 20 s wall-clock budget per remote call/syscall, poll
the watchdog abort flag, and reserve a bounded cleanup window (`pt_close_cleanup`,
`pt_munmap_cleanup`) after abort; `payload_args.inc`, `payload_resources.h`,
`stable_elfldr_bridge.c` and `stable_shellui_injector.cpp` unwind descriptors and mappings
in reverse order on failure.

Local changes for release review wave 3: `elf_bounds.h` validates ELF tables,
loaded ranges and relocations before target operations, supports grouped/unaligned
PT_DYNAMIC data with a required DT_NULL terminator, rejects reserved section
counts, and accepts defined relocation symbols at PT_LOAD ends. `loader_control.h`
shares lock-free atomic cancellation across C, C++ and signal handlers, and uses
`_Exit` for the final watchdog cutoff. `pt.c`/`pt.h` use fixed six-argument
`uint64_t` signatures for `pt_call`/`pt_syscall`, cancellable polling and shared
deadlines, bounded cleanup and stop confirmation before register restoration.
`prologue.hpp` lets REX.W override 0x66 for immediate widths on 0x68, 0x81 and
0xc7. `pt_call` clears DF in the call registers while preserving saved RFLAGS
for restoration, matching the DF handling in `remote_call.cpp` and `inject.c`.

Local changes for 14.xx and other overlays (2026-12-22): `stable_shellui_injector.cpp`/`.hpp`
map an optional RWX trampoline page and publish it before the renderer thread starts;
`pt.c`/`pt.h` retry `PT_ATTACH` for about 5 s while another tracer holds the target (`EBUSY`);
`prologue.hpp` adds `decode_detour`, which recognises an existing 5-, 12-, 13- or 14-byte jump at a
function entry. The instruction decoder can also describe relative branches and RIP-relative operands
for `hook.hpp` to move; without that argument it still rejects them. It also reads the SSE moves and
`xorps`/`xorpd` that some entries hold.

Local changes after a frozen home screen (2026-12-28): a signal for any thread of SceShellUI stops
the whole process while it is traced. `pt.c`/`pt.h` took such a stop for a failed step and waited
for another one that never came. `pt_wait_trap` now passes signals for other threads on at once and
keeps one for the borrowed thread until its registers are back (`pt_take_kept`); a crash of the
borrowed thread counts as a failure of our call. `pt_confirm_stop` recognises a target that is
stopped already. When the state cannot be proven, `stable_shellui_injector.cpp` ends SceShellUI, and
the system starts a new one. `pt_trouble` gives the loaders' logs the signals and the failed step.
`pt.c` asks once which thread it borrows and sends every register request and step to that thread: a
request to the process reaches whichever thread stopped last. It marks `rbx` for a system call and
tries again when the thread went on with its own registers. Should a firmware refuse PT_SETSTEP, it
steps with PT_STEP as before, and the log says `step=old`.
`stable_elfldr_bridge.c` keeps SceShellUI stopped while it prepares the image, about 0.3 s for the
whole load, in place of letting it run on and stopping it a second time.
