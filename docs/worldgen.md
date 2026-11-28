# World generation model

Rail Dash builds its track from short hand-written **chunks** grouped into **sections**. A
weighted, distance-gated **scheduler** picks the next section, and **randomizers** vary each
chunk when it is placed. The chunk layouts are in `src/chunks.c`, and the generator is in
`src/world.c`.

## Architecture

```
scheduler ── entries[] ── section ── chunks ── randomizers
(intro,       (weight, min/max     (RandomOne / Sequential /   (Mirror, Pick,
 fallback)     distance, priority,  Alternating / Composite)    Chance, Lanes)
               unique)
```

Distances below are in Rail Dash units (1 lane = 60 units).

### Placement loop

* Chunks are placed while the next anchor is less than 2600 units ahead of the player.
* Distance is measured from the start of the run.
* When the current section has no chunk left, the scheduler picks the next section for the
  current distance.
* Placing a chunk resolves its randomizers, queues its objects, and advances the anchor by the
  chunk's length.

### Scheduler

1. If the queue has an entry whose requested distance has been reached, pop it. The intro
   section is queued at distance 0.
2. Otherwise filter the table. An entry is skipped when:
   * it has a minimum distance and the run hasn't reached it
   * it has a maximum distance and the run has passed it
   * it is unique and was already used
   * the same section ended less than 5700 units ago (the minimum repeat distance)
3. Keep only the entries with the highest priority, then pick one with a weighted random draw,
   and mark it if it is unique.
4. If nothing is left, use the fallback section.

Easy layouts come first. Tunnels, long mixed chunks and dense short ones unlock as the distance
grows.

### Section kinds

| Kind | Behaviour |
| --- | --- |
| RandomOne | one random chunk of its list |
| Sequential | all chunks, in order |
| Alternating | one chunk per use. The first index is random, then round-robin |
| Composite | its sub-sections in order (e.g. start / mid / end) |

### Randomizers (resolved once when a chunk is placed)

| Node | Rule |
| --- | --- |
| `MIRROR(p)` | mirrors its subtree across the centre lane with probability p |
| `PICK(p)` | `v = random(); k = random child`: child *k* is active iff `v ≤ p`, all others off |
| `CHANCE(p)` | its subtree is active with probability p |
| `LANES(mask)` | moves its subtree to one of the allowed lanes |

Group nodes can also carry position offsets.

### Moving trains

A moving train is drawn at `ad + k · (ad − pd)`, where *ad* is its authored distance, *pd* the
player's distance and *k* is 0.5, 1, 1.5 or 2. It therefore always meets the player **exactly at
its authored position**, whatever the run speed. The coins on its roof use the same formula, and
its headlights blink once the player is within 600 units. The collision box moves with the drawn
train, so a side swipe always matches what is on screen.

### Elements

* static trains (1, 2, 3 or 5 cars), with ramps at the front of some
* moving trains, with or without a coin line on the roof
* three barrier kinds: a low crate barrier (jump), a high boom gate (roll), and a single yellow
  bar that can be jumped or rolled under. Barriers can come with coins: a line for rolling, an
  arc for jumping
* tunnel gates: a wall across the track with one or two openings. The closed lanes are solid,
  and a moving train usually comes out of an open lane
* pillars on the track-less middle lane of two-track stretches, with oncoming trains on the side
  lanes
* signal posts standing *between* lanes, so a lane change through one is a side bump
* side clutter on the track-less lanes of single-track stretches: bushes (stumble, the drone
  closes in) and dumpsters (solid, jump over)
* station platforms: a raised walkway to step up onto and run along
* pickup spawn points in groups: easy, medium and special
* coins: single coins, lines, and jump arcs that stretch with run speed so they follow the
  actual jump

### Object queue

A chunk's resolved objects go into a z-sorted pending queue. They become live objects 1900 units
ahead of the player, so the object pool stays small.
