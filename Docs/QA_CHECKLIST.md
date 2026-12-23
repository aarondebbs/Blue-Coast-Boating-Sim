# Blue Coast QA checklist

Work through this after each build. Note anything that fails (what you did, what you saw, where on the map) and a
screenshot, and send it back.

## 0. Before you start

- [ ] Build the C++ project (Development Editor) with no errors. Copy any errors exactly.
- [ ] Open the editor and run `Tools/Unreal/setup_world.py` (not while playing). In the Output Log it should list
      `created M_Lamp (glowing quay lamps)` the first time, then `kept existing ...` for the rest.

## 1. Loading and spawn

- [ ] Joining the map shows the loading screen with a progress bar, and it closes only when the land is built.
- [ ] You start on the water in a sensible place: not on land, not inside a pier or a moored boat.
- [ ] No old, duplicate land shows (the Output Log says `Terrain: hid N old Landscape actor(s)` if there was one).

## 2. Land and sea (pending: report what you see)

- [ ] No sea visible on top of land anywhere you drive past.
- [ ] No land poking through the sea away from the coast.
- [ ] Buildings have facades (not plain white). Nothing floats above the ground or sinks into it.
- [ ] F6: free-fly camera. Fly across the whole map; note any clipping, holes or black ground with its place name.

## 3. Harbour life (new)

- [ ] Marinas: boats moored bow-in between the finger pontoons; ports: boats stern-to along the piers.
- [ ] Moored boats rock and rise with the waves; none clip through a pier, pontoon or another boat.
- [ ] Moored boats have their outboards (outboard-powered models) and normal paint and decals (no black graphics).
- [ ] Drive into a moored boat slowly: you bump it, you don't pass through.
- [ ] Gulls circle over each harbour, flapping then gliding, high above the rooftops.
- [ ] Quay lamps stand along the piers. At night (after 19:30) the globes glow and the nearest light up the quay.
- [ ] Output Log line: `Harbour life: N moored boats (M berths), L quay lamps, G gulls`. Copy it to me.
- [ ] Frame rate in a busy marina, compared with open sea (F3 telemetry if it shows FPS).

## 4. Driving and helm

- [ ] Hand throttle: lever moves with the triggers, clicks into the neutral detent, pauses briefly at the
      forward and reverse detents (R / N / F on the HUD).
- [ ] Gauges: needles move with rpm, speed etc. Needle colour matches the gauge set (red, white, black, orange or
      gold depending on the boat), not orange on every boat.
- [ ] Steering wheel turns with steering; trim and jack plate change rpm and bow angle.
- [ ] H: dash on/off. F1: help. M: chart (place names readable, not overlapping). G near a dockyard: dockyard menu.

## 5. Engine sound (physical model)

- [ ] Each engine: idle, mid-range and full throttle sound right; pitch rises smoothly with no jumps.
- [ ] Carb two-strokes have a lumpy idle; the OptiMax-style DI idles smoothly with its compressor tick.
- [ ] Starter sounds play for each engine type and blend into the idle.
- [ ] Twin and triple engine boats sound fuller, not phasey.
- [ ] Console `bc.Audio.ClassicEngine 1` then swap engine: the old voice returns (`0` back to the new one).

## 6. Boats and dockyard

- [ ] Every boat in the dockyard loads with its model, outboards, lettering and logos (no blobs, no black decals).
- [ ] Changing engine, prop, colours and options shows on the boat and in the sound.

## 7. Multiplayer (if you play with friends)

- [ ] A friend joins and sees your boat, colours and engine; you see theirs moving smoothly.
- [ ] Both see the same time of day.
- [ ] On a dedicated server: boats (yours and your friend's) bump into piers, harbour walls and moored boats
      instead of passing through. The server log shows `Harbour life (server): N moored boats for collision`,
      and N matches the `Harbour life:` count on a player's machine.
