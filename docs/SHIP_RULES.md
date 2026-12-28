# Ship frame-window rules (0.5.7-alpha.4)

**Status:** tested against a toy Ship (`tests/ToyGame.hpp`), not against Geometry Dash. It has not been built with the real Geode SDK.

## 1. What was wrong
The Ship has momentum: the button changes acceleration. Moving a press and its release together roughly keeps the speed but leaves the Ship
higher or lower than recorded. The Ship used the generic rules, which fail in two opposite ways:

| Setting | A failing offset was judged by | Error |
|---|---|---|
| Count desync ticks = on (default) | survive up to the input after the next one | **too wide**: ends before the momentum error shows |
| Count desync ticks = off | recording unchanged, to the level end | **too narrow**: a far-off tight spot shrinks the click |

Toy results for one Ship press (ticks in the primary window):

| Level | Old, desync off | Old, desync on | Ship rule (60 / 3) |
|---|---|---|---|
| Tight spot about 200 ticks later | 1 | 20 | 23 |
| Tight spot just after the next press | 1 | 20 | 12 |
| Tight gap everywhere | 1 | 2 | 2 |

## 2. The rule
It applies when the click, its partner and the following input are all in the Ship, and "Which clicks move" is `linked`.

1. **Unit.** 1 tick = 1/240 s. An input is applied before the physics step of its tick.
2. **Move.** Offset τ moves the click. Its partner (the next input of the same player) moves by τ, so the hold or gap keeps its length.
3. **Clean tick.** The rest of the recording, unchanged, passes the normal test.
4. **Re-flown tick.** If (3) fails, the two inputs after the partner (F1, F2) may be re-timed. The tick counts if **any** of these survives:
   - partner by τ, F1 and F2 moved by every pair of values from −R to +R;
   - partner left where recorded;
   - partner by τ ± 1..R, with F1 and F2 unchanged.
5. **Survive** means alive and on route until `tick(F2) + H`, or the level end if that comes first. Without F2, F1 is used.
6. **Defaults.** H = 60 ticks (250 ms), R = 3 ticks.
7. **Labels.** Re-flown ticks are flagged `DESYNC`. The window's note says which inputs were moved.
8. **Window.** The primary window is the unbroken run of passing ticks containing 0. Separate passing islands are reported separately.
9. **Limits.** The click and partner cannot cross a neighbouring input of the same player. A window that hits that limit is "at least" (`N+`).

H and R are part of the **definition** of the number, not facts about the game. A longer H can only shrink a window; a larger R can only widen it.
In the "just after" toy level, R = 1 / 3 / 6 gives 5 / 12 / 18 ticks. Compare numbers only between results made with the same settings.

For the strictest reading (recording unchanged), turn off both **Ship: allow re-flying** and **Count desync ticks**.

## 3. Edge cases
No Ship acceleration, speed or hitbox constant is written into the rule. Every trial is run by the game's own engine.

| Case | How it is handled | Tested on the toy |
|---|---|---|
| Tight gaps | Engine collision decides. 1 and 2 tick windows stay as they are; small pieces are confirmed to the level end. | Yes |
| Straight-fly micro-adjustments | F1/F2 re-timing models the next taps correcting height (move both) or speed (move one). Closely spaced taps often end a window at a neighbour (`N+`). | Yes |
| Speed portals 0.5x to 4x | The engine moves the player at the portal's speed. H and the window are time (ticks), so they are not rescaled. A gap crossed faster gives whatever window the engine produces. | **No** (the toy has no horizontal speed) |
| Time warp | Unchanged: ticks are converted to real time by the existing time-warp timeline. | By the existing tests, not Ship-specific |
| Upside down / gravity portal | The mode is Ship either way. Corrections are tried in both directions, so no sign convention is assumed. | Yes |
| Mini vs normal, size portal | Hitbox and acceleration come from the engine, including a size change between the click and its correction. | Yes (acceleration only) |
| Uneven acceleration, speed cap | A pair move then does not restore speed exactly; moving F1 or F2 alone can. | Yes |
| Orbs | A press that acts later than recorded (buffered) moves alone in its first run, as before. Re-flown runs follow rule 4, so its release may move too. | Not Ship-specific |
| Pads, ceiling, floor | Engine behaviour. A press that does nothing against a ceiling counts as waiting (raw window excludes it). | No |
| Ship exit portal | If the following inputs are not in the Ship, the older rules apply to that click. | Yes |
| Dual mode, one button | The mode of the input's own player decides. A click that is Cube for P1 and Ship for P2 does not get this rule. | No |

## 4. Tick alignment
- The mod measures whole 240 TPS ticks. A window of N means N input ticks passed; N × 4.167 ms is the nominal leniency.
- The true continuous leniency of an unbroken window can lie anywhere between N−1 and N+1 ticks.
- Sub-tick input (Click Between Frames) is not modelled.
- A replay that has to run in display frames (`silent-frame-shape`) keeps that behaviour for re-flown runs.

## 5. Where the number can be wrong
- **Too high:** the route check does not see orb, pad or trigger hits. A re-flown run could miss one, survive H ticks and still count.
- **Too high:** a re-flown run is only followed for H ticks, so it does not prove the level can still be finished.
- **Too low:** only two later inputs are re-timed, within ±R. A player who needs a third input, or a larger move, is not credited.
- **Slower:** a failing Ship offset can need up to about 60 runs at R = 3 (fewer when a death rules out other moves). R = 12 can need several hundred.

## 6. Check it in the game
1. Build, record a short straight-fly section, and Analyze.
2. Pick a window with `DESYNC` ticks. Its note lists the re-timed inputs.
3. Edit the macro to one listed offset and its moves, then Replay. The Ship should live past the stated tick.
4. Repeat with one tick just outside the window, and on a mini, upside-down and 4x section.
