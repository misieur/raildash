# Movement model

This page describes how Pip moves: the timings, the rules behind them, and how they map onto
Rail Dash's fixed 30 Hz logic step. The tuning follows genre conventions for three-lane runners.

## Design values (design units; 1 lane = 20 units)

| Quantity | Value |
| --- | --- |
| Lane spacing | 20 |
| Gravity | -200 u/s² |
| Jump height | 20 (≈2.2× the player's collider height of 9) |
| Jump launch speed | √(2·200·20) ≈ 89.4 u/s |
| Apex time / airtime | 0.447 s / 0.894 s (apex = √(2h/g)) |
| Air-dive speed | -90 u/s (≈ -launch speed) |
| Roll | 0.6 s |
| Coyote window | 0.15 s |
| Lane change | 0.27 s, linear |
| 2nd same-direction lane change | after 1.5 u of forward travel |
| Swipe into the side wall | side bump |
| Forward speed | 110 → 220 u/s, linear over 179 s |

## Rules

**Jumping.**

* A jump is allowed when the player is grounded, or left the ground less than 0.15 s ago, and
  hasn't jumped since the last landing.
* The time since the player was last grounded resets every grounded frame and grows while
  airborne.
* A jump **sets** the vertical speed to the launch speed, so it replaces any downward speed.
* The jump count goes up on each jump and resets on landing.

This is why you can still jump just after a lane change takes you off a train roof. You are
already falling, but for 0.15 s the game still counts you as grounded for the first jump, and the
jump cancels the fall.

**Lane changes.**

* The target lane is `round(x/20) + dir`, and x is interpolated linearly from the start position.
* Duration = `0.27 / max(1, speed / startSpeed)`. Lane changes get faster as the run speeds up:
  0.135 s at 220 u/s. Lateral speed is therefore constant for a given forward speed.
* Reversing mid-change retargets at once, with the duration scaled by the remaining distance.
  This keeps the same lateral speed.
* Pressing toward the wall from an edge lane is a side bump (a stumble), once per lane change.
* Lateral and vertical motion are independent: lane changes work in the air.

**Air dive.** On the ground it starts a roll. In the air it sets the vertical speed to -90 u/s,
and the player rolls on landing.

**Gravity.** `vy += g·dt` every frame. Jumping and falling hand back to running on landing.

## Rail Dash mapping (30 Hz fixed step, 1 lane = 60 units)

* **Timings:**
  * jump apex ≈0.45 s and airtime ≈0.9 s (`GRAV 8`, `JUMP_V 108`)
  * dive speed = launch speed (`SLAM_V`)
  * roll 0.6 s (`ROLL_FRAMES 18`)
  * coyote window < 0.15 s (`COYOTE_FRAMES 5`)
  * lane change 0.27 s at start speed, scaled by speed (`LANE_K`)
  * the 1.5 u travel rule (`LANE_TRAVEL_MIN`)
  * wall bumps
  * one jump per landing
  * linear 179 s speed ramp from 11 to 22 u/frame, which is 110 → 220 u/s at 3 Rail Dash units
    per design unit
* **Geometry:** jump height is 42 units, just under the 44 units needed to land on a 56-unit
  train roof, so a plain jump can't reach a roof. Boots double the jump height (84).
