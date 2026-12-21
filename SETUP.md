# Blue Coast: get the game running on your PC

Follow these steps in order. You only do steps 1–7 once. Allow about 1–2 hours, mostly downloads.

**You need:** Windows 10/11 and about 150 GB of free disk space. For ray tracing you also need an
NVIDIA RTX 2060 or newer, or an AMD RX 6000 or newer. Other GPUs still run the game, just without ray tracing.

---

## 1. Install the tools

1. **Epic Games Launcher**: download it from epicgames.com and sign in.
   Then go to **Unreal Engine > Library > + (Engine Versions)**, pick **5.4**, and click **Install**.
2. **Visual Studio 2022 Community** (free): during install, tick these two workloads:
   - **Game development with C++**. On the right, also tick **Unreal Engine installer** and the latest **Windows 11 SDK**.
   - **.NET desktop development**
3. **Git for Windows**, from git-scm.com, with the default options.

## 2. Download the project

Open **Git Bash** and run:

```
git clone -b claude/awesome-wozniak-517ej1 https://github.com/aarondebbs/Blue-Coast-Boating-Sim.git
```

The download is about 350 MB.

## 3. Build the game code

1. Open the `Blue-Coast-Boating-Sim` folder, right-click **BlueCoast.uproject**, and choose **Generate Visual Studio project files**.
   If that option is missing, double-click the .uproject and answer **Yes** when it asks to rebuild.
2. Double-click **BlueCoast.sln** to open Visual Studio. At the top, set the configuration to **Development Editor** and **Win64**.
3. Press **Ctrl+Shift+B** to build. The first build takes 5–15 minutes.
   - **If it fails:** copy the **Error List** (View > Error List) and send it to Claude. This code has
     never been compiled, so a few small errors are expected. They are quick to fix.
4. When the build succeeds, press **F5**. The Unreal Editor opens with the project.

## 4. Create the world level

1. Go to **File > New Level > Empty Open World** and click **Create**.
2. Go to **File > Save Current Level As**, open the **Maps** folder (create it under Content if needed),
   name the level exactly **BlueCoastWorld**, and click **Save**.

## 5. Import the 120 km terrain

1. Switch to **Landscape** mode with **Shift+2** (or the Modes drop-down).
2. Under **Manage > New**, choose **Import from File**.
3. For **Heightmap File**, browse to `Blue-Coast-Boating-Sim/Data/World/tiles/` and pick **height_x0_y0.png**.
   Unreal detects all 16 tiles on its own.
4. Set these values:

   | Setting | Value |
   |---|---|
   | Section Size | **63x63 Quads** |
   | Sections Per Component | **4x4** |
   | Scale X / Y / Z | **744.048 / 744.048 / 205.078** |
   | Location X / Y / Z | **-6000000 / -6000000 / 37500** |

5. Click **Import**. This can take several minutes; the map is huge.
6. Click the new **Landscape** actor in the Outliner. In **Details**, check that the Location is
   **-6000000, -6000000, 37500**, and fix it if not. This lines the ports and beaches up with the coast.
7. **Optional, for a ground look:** drag any landscape material from Fab or Starter Content onto the landscape.

## 6. Add the ocean

1. Open **Place Actors** with the **+** button on the toolbar. Search for **Water Body Ocean** and drag it into the level.
2. In Details, set its **Location** to **0, 0, 0**.
3. In the Outliner, click the **WaterZone** that appeared and set its **Zone Extent** to **12000000 x 12000000**.
4. On the ocean, set **Ocean Extents** to **12000000 x 12000000** if your engine version shows that setting.

## 7. Run the one-click setup script

1. Go to **Tools > Execute Python Script...** and pick `Blue-Coast-Boating-Sim/Tools/Unreal/setup_world.py`.
2. The script adds the following (plus all 14 boat models, 10 prop models and the paint material), then saves the level and shows a checklist of what it did:
   - the sun, which the game moves with the time of day
   - sky atmosphere and volumetric clouds
   - real-time sky light and height fog
   - global post-processing
   - the world locations (port, beach and slipway markers)
   - the engine sound
3. If the checklist says **Ocean MISSING** or **Terrain MISSING**, redo step 6 or step 5.

## 8. Play

- **In the editor:** press the green **Play** button. The main menu appears over the live sea.
- **To test multiplayer locally:** next to Play, open **⋮**, set **Number of Players** to 2 and
  **Net Mode** to **Play As Listen Server**, then press Play.
- **To build the real game (.exe):** go to **Platforms > Windows > Package Project**, pick a folder, and wait.
  You get `BlueCoast.exe` with the Blue Coast icon.

## 9. Play online with friends

1. Click **Host Multiplayer Server** and choose the weather, wind, waves, time of day, spawn port and boat collisions.
2. On your router, forward **UDP port 7777** to your PC. Windows Firewall will also ask to allow BlueCoast; click **Allow**.
3. Friends click **Join Server** and type your public IP address. You can find it by searching "what is my ip".

Everyone keeps their own garage, and other players see your boat exactly as you built it.

---

## Controls

| Action | Keyboard / mouse | Gamepad | Steering wheel and pedals |
|---|---|---|---|
| Throttle ahead / astern | W / S (stays put, stops at neutral) | RT / LT | Gas / brake pedal |
| Steer | A / D | Left stick | Wheel |
| Look around | Mouse | Right stick | - |
| Camera (chase, first person, bow, water) | C | Y / Triangle | Button 1 |
| First person on / off | V | Right stick click | Button 3 |
| Reset boat | R | View / Share | Button 2 |
| Previous / next boat | Q / E | LB / RB | Button 5 / 6 |
| Menu | Esc | Start / Options | Button 8 |

**Steering wheels:** if the wheel or pedals work backwards, open **Settings** and tick
**Wheel: invert steering** or **Wheel: invert pedals**. If the pedals only respond from halfway down, untick
**Wheel: pedals full range**.

## What's in this version

- **14 real 3D boat models**, built by the boat factory, with spinning props and a driver's-eye first-person view.
  Imported automatically by the setup script.
- **Extreme garage** (main menu or Esc in game):
  - any hull length from 2 to 45 m, with the 3D model, weight and handling scaling to match
  - 1 to 6 engines from 2.5 to 5,000 hp each, plus gear ratio and jack plate
  - 15 prop designs: utility, cruising, high-rake, holeshot, bass/bay, cleaver, offshore, lab-finished racing,
    chopper, surface drive, duoprop, Bravo-style twin prop, kicker, high-thrust and weedless
  - 13 materials and finishes: aluminium (black, grey, white, bare), stainless (polished, black, satin, gold),
    nibral bronze, titanium (raw, blue) and composite (black, grey)
  - prop diameter, pitch and blades, plus 7 antifouling paints and 14 hull and accent colours

  Live stats show the estimated top speed and rpm, whether the prop is over- or under-propped, and a capacity-plate warning.
  Pitch, diameter, blades and design really change the hole shot, rpm, top speed and grip when the prop surfaces.

- The main menu, loading screen, garage, settings, and host/join screens.
- Live weather, wind, waves and time of day, controlled by the host.
- Multiplayer boats: every player's boat, controls and garage build are synced to everyone.
- A 120 × 120 km world with 150 locations: 14 ports, 10 marinas, 22 beaches, 24 slipways, 12 fuel docks,
  sandbar and speed hotspots, wrecks, lighthouses, islands, rivers, fishing grounds and oil platforms.
  Crossing it diagonally at 35 knots takes about 2.6 hours.
- Boat physics: buoyancy on the real waves, the planing hump, bow rise, prop ventilation and wind push.
- Keyboard, gamepad and wheel input all active at once.

## Not finished yet (next steps)

- More hull builders. Every model currently uses the centre-console layout, at each boat's own size and power.
- If boats look backwards after import, add `MeshYawDeg=180` under `[/Script/BlueCoast.BoatPawn]` in `Config/DefaultGame.ini`.
- Hull shape families (catamaran, stepped, pad-V, flat jon boat) with their own physics.
- Per-engine sounds in the game. One engine loop is used for now; the full synthesised set is in `Previews/audio`.
- In-game wake and spray: GPU wave simulation plus Niagara.
- The driver character (Manny) and first-person helm animations.
