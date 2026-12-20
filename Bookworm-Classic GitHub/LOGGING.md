# Logging: what is in release and what is debug only (r31)

Release build (`sh vita/build.sh`, the default; defines ZUMA_RELEASE): `ZLOG(...)` compiles to nothing, no allocation tracking, no watchdog, no 300-frame report.
Debug build (`BOOKWORM_DEBUG=ON sh vita/build.sh`): everything below.

## Always written to log.txt (release and debug) - rare events that explain a failure
| Log | Why it stays in release |
|---|---|
| Version line (`Bookworm Vita vX`) | Tells you which build produced a log. |
| `[terminate]`, `uncaught exception`, `[run] exception in frame / during startup / in Exiting`, `[run] 50 failed frames`, `[pump] exception`, `[loader] exception...` | Crash and error causes. Frame exceptions are capped at 40. |
| `[bounds]` (capped 40), `[mem] OUT OF MEMORY` | Memory and array errors; a crash dump alone does not say which. |
| `game assets not found` | Same condition as the missing-assets dialog. |
| `[gfx-fail]`, `[gfx] GL error` (cap 20), `texture/upload ... GL error` (cap 20), `compressed upload ... using RGBA instead`, `render target ... is DEAD` (cap 20) | GPU memory failures, the cause of every crash so far. Capped so they cannot flood. |
| `[gfx] present #1/60/600/3600`, back-buffer probe is debug | Four lines per run that show whether anything is being drawn. |
| `[audio] no audio output / cannot start mixer or music thread / music not played / NO mp3 decoder` | Silent game with no other explanation. |
| `[ime] sceImeDialogInit failed`, `[image] decode failed` (cap 20), `[pack] no memory to compress`, `[xna_shim] unimplemented` (once per name) | Rare failures. |

## Debug only (moved or already behind ZLOG)
| Log | Why it is debug only |
|---|---|
| `[gfx] render target ... created / disposed` (moved in r31) | Two lines for every render target; about 40 per language switch or game start. Only needed to chase leaks. |
| `[gfx] N parked GPU objects released early` (moved) | Informational; the purge itself still runs in release. |
| `[tex] packed upload`, `[time] compressed upload`, `[time] upload`, `[time] decode`, `[time] <pixel step>` (moved) | One line per texture or sheet; timing for tuning. |
| `[load] image #n`, `[load] big image`, `[cache] released N MB` (moved) | Loading progress and cache statistics. |
| `[pack] loaded / compressed / saved copy not usable` (moved) | One line per cached texture at every launch; the cache simply rebuilds on a miss. |
| `[gfx] back buffer probe` (moved) | Developer check that the screen is not black. |
| `[stats]`, `[frame]` 300-frame reports, `[hitch]`, `[watch]` watchdog, `[mem]`, `[alloc]`, `[live]`, `[io]`, `[sysmem]` | Performance and heap profiling; cost file writes and the heap profiler. |
| `[audio]` status, `[sfx] play`, `[music]`, `[motion]`, `[input]`, `[slide]`, `[run]`, `[drawlog]`, `loader.cfg` | Per-event or per-second traces. |
| `[pix-live]` | Leak report that only the debug build prints. |
| `[lang]` lines from the game's Console.WriteLine | Language-switch trace (C# side, unchanged in r31). |
