# Contributing

## Before you start

Read [AGENTS.md](AGENTS.md): its rules apply to people as well. The two that matter most are that nothing made from
the game enters git, and that a picture fault is found in a capture before code changes.

## Workflow

1. Branch from `main`. Keep one topic per branch.
2. Make the change. Record the finding in `docs/burnout-notes.md` and the runs in `docs/burnout-progress.md`.
3. Validate at the level the change needs (table below) and say in the pull request exactly what you ran and on
   which revision. "Built" and "ran" are different claims; so are "PC", "emulator" and "console".
4. Check what you are about to commit: `git status`, `git diff --cached --stat`. No binaries, no captures, no
   generated code, no paths or addresses of your machine or network.
5. Open a pull request against `main`.

## What a change needs

| Change | Minimum validation |
| --- | --- |
| Documentation, scripts that do not affect a build | Run the script once; say so |
| Renderer hooks, the hook map, state tables | Full `tools/post_codegen.py`, PC build, the scripted PC route on Vulkan with captures compared before and after, then a guard NRO in the emulator. A console check before the fault is called fixed, when the owner grants a run. |
| SDK or kernel behaviour | PC route on both renderers, guard NRO in the emulator |
| Code generator switches, post-codegen passes | The static audits of [BUILDING.md](BUILDING.md) section 3, the self-check lines at 0 differences over the whole route, a guard run |
| Copy lists | Full `tools/post_codegen.py`, then the PC guard run and the poison run: 0 differences **with the reached count shown**. An unreached copy has not passed. |
| A fix that is not this game's own | Also write it up as a patch against the base, with what, why, how it was tested, its key and default |

The route and the pass criteria are in [docs/testing.md](docs/testing.md).

## Optimisation work

Correctness comes first: no optimisation is accepted while it changes the picture, a save or a guard result.

- **Machine copies.** Add functions to `app/src/cpu/hot/localized_bulk.txt` from a profile (one line per function:
  address, then free text). `tools/localize_native.py` refuses what it cannot copy exactly. Run the full
  post-codegen pass, then the guard and poison runs. Watch the NRO's size and the free heap.
- **Hand-written natives** are accepted only with console profile evidence past the gate described in
  [docs/optimising-functions.md](docs/optimising-functions.md), recorded in `app/src/cpu/hot/hand.txt`. A PC or
  emulator profile never qualifies, however clear it looks.
- **Measuring.** The console decides. Use the everyday build, never the guard build. Compare with an in-run A/B or
  an ABBA order on the same NRO, with a control from the same session, and read frame rate from Renut's wall-clock
  10 s lines. Do not compare frame rates or load times between emulator runs, between sessions or after a reboot.
- **Remove work; do not move it to another thread or core.**
- **Picture-changing settings** (MSAA, enhancement keys, approximations) stay off by default and go in a separate
  settings file for the owner to decide.
- **PGO** follows [docs/building.md](docs/building.md): the tree is frozen between the training run and the final
  build. A fix after training means a new training run.

## Style

Follow the surrounding code. Keep the names inherited from other ports (`BANJO_`, `SASRT_`, `BLUR_`, `nfsmw_`):
they are shared infrastructure. Comment a game-specific decision where it is made, with the evidence.

## Licence

Contributions are under the licence of the folder they touch: GPL-3.0 for `app/`, `tools/` and `docs/`,
BSD-3-Clause for `sdk/`, MIT for the XenosRecomp trees. See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
