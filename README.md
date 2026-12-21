# Blue Coast Boating Sim

> **To get the game running on your PC, follow [SETUP.md](SETUP.md).** The setup section further down is from an older version.

A realistic free-roam boating game for **Windows PC**, built on **Unreal Engine 5.4+**. It uses:

- **Water plugin ocean** with Gerstner waves, and boats that float on those exact waves.
- **Lumen** global illumination and reflections, **virtual shadow maps**, **Nanite** and **TSR**, all on by default.
- **Physics-based handling**: buoyancy from a grid of pontoons, keel lateral resistance, the planing hump and bow rise, propeller thrust that drops when the prop comes out of the water, and sterndrive/jet thrust vectoring.
- **14 original boats** inspired by speedboat styles from around the world.
- **Keyboard, gamepad and steering wheel with pedals**.

## The boats

| Boat | Type | Style origin | Length | Power | Top speed |
|---|---|---|---|---|---|
| Coastline 23 Bowrider | Bowrider | USA | 7.0 m | 300 hp | 47 kn |
| Ipanema 25 Lancha | Bowrider | Brazil | 7.6 m | 350 hp | 48 kn |
| Setouchi 24 Speedboat | Bowrider | Japan | 7.3 m | 250 hp | 44 kn |
| Lago Classico 27 Runabout | Runabout | Italy | 8.3 m | 2 x 370 hp | 44 kn |
| Stormline 39 Offshore | Offshore | USA | 11.9 m | 2 x 1050 hp | 98 kn |
| Reefrunner 30 Center Console | Center console | Australia | 9.2 m | 2 x 350 hp | 52 kn |
| Gulf 42 Quad Console | Center console | UAE | 12.8 m | 4 x 450 hp | 62 kn |
| Nordfjord 28 Day Cruiser | Day cruiser | Norway | 8.6 m | 2 x 300 hp | 42 kn |
| Cote 33 Sport Coupe | Sport cruiser | France | 10.1 m | 2 x 430 hp | 40 kn |
| Marmara 31 Sport Cruiser | Sport cruiser | Turkey | 9.6 m | 2 x 320 hp | 38 kn |
| Solent 36 Cabin Cruiser | Cabin cruiser | UK | 11.0 m | 2 x 450 hp | 32 kn |
| Baltic 46 Flybridge | Cabin cruiser | Finland | 14.2 m | 2 x 700 hp | 30 kn |
| Waitemata 6.5 RIB | RIB | New Zealand | 6.5 m | 200 hp | 45 kn |
| Canterbury Jet 21 | Jet boat | New Zealand | 6.4 m | 450 hp | 48 kn |

All specs live in `Source/BlueCoast/Private/BoatCatalog.cpp`. Edit the table to add or tune boats.

## Controls

| Action | Keyboard / mouse | Gamepad | Wheel (default buttons) |
|---|---|---|---|
| Throttle forward / astern | W / S (a lever that stays put; stops at neutral) | RT / LT | Gas / brake pedal |
| Steer | A / D | Left stick | Wheel |
| Look around | Mouse | Right stick | – |
| Camera (chase, helm, bow, water level) | C | Y / Triangle | Button 1 |
| Reset boat upright | R | View / Share | Button 2 |
| Previous / next boat | Q / E | LB / RB | Button 5 / 6 |

---

## 1. Install the tools (one time)

1. Install the **Epic Games Launcher**, then go to **Unreal Engine > Library > +** and install **5.4** (or newer).
2. Install **Visual Studio 2022 Community** with these workloads:
   - **Game development with C++**, which includes the *Unreal Engine installer* component.
   - **.NET desktop development**.
   - Also a **Windows 10/11 SDK** and **MSVC v143** (usually selected already).

## 2. Build the project

1. Clone this repository.
2. Right-click `BlueCoast.uproject` and choose **Generate Visual Studio project files**.
   (If you installed a version newer than 5.4, first choose **Switch Unreal Engine version...**.)
3. Open `BlueCoast.sln`, set the configuration to **Development Editor | Win64**, and press **Build**.
4. Double-click `BlueCoast.uproject` to open the editor.

If the build fails, send me the **first** error from the Output window and I'll fix it.

## 3. Make the ocean level (about 10 minutes)

1. **File > New Level > Empty Level**, then save it as `Content/Maps/Coast`.
2. **Sky and light**: open **Window > Env. Light Mixer** and click **Create Sky Light, Atmospheric Light, Sky Atmosphere, Volumetric Cloud, Height Fog**.
3. **Ocean**: in **Place Actors**, search *Water Body Ocean* and drag it in. A *Water Zone* is created automatically.
   - Optional coastline: create a **Landscape** first and sculpt islands. The ocean shore follows it.
   - To change the waves, select the ocean, find **Water Waves**, and pick or create a *Gerstner Water Waves* asset.
     Bigger wavelength or amplitude gives rougher seas.
4. **Player start**: place a **Player Start** over open water. The boat snaps onto the surface when it spawns.
5. **Project Settings > Maps & Modes**: set **Editor Startup Map** and **Game Default Map** to `Coast`.
   The game mode is already **BlueCoastGameMode** (set in `Config/DefaultEngine.ini`).
6. Press **Play**.

## 4. Realistic boat models (important for the look)

The code ships with **placeholder box hulls**. A box floats, handles and planes correctly, but it doesn't look like a boat.
**Photoreal graphics come from the 3D models**, so give each boat a real model:

1. Get boat models from **Fab** (fab.com, built into UE 5.4+ under **Window > Fab**).
   Search "speedboat", "yacht", "center console" and so on. Many are free, others are paid.
   Only use models whose license allows use in your game.
2. Import each model with **+X facing forward**, at **real-world scale** (1 unit = 1 cm), as a Static Mesh.
   Nanite is fine to turn on.
3. Right-click the mesh asset and choose **Copy Reference**. You'll get a path like
   `/Game/Boats/Bowrider/SM_Bowrider.SM_Bowrider`.
4. Paste that path into the boat's `MeshPath` in `BoatCatalog.cpp` and rebuild. The physics box keeps using the
   catalog's dimensions, so make them match the model (length, beam, keel-to-deck height).

The mesh is centred on the hull automatically, and its keel sits at the bottom of the physics box.

### Engine sound

Assign a looping engine sound. You can set `EngineSoundPath` per boat in the catalog, or set one for all boats:
create a Blueprint child of **BoatPawn**, set **Default Engine Sound**, then create a Blueprint child of
**BlueCoastGameMode** with **Default Pawn Class** and **Boat Class** set to your Blueprint, and select that game mode.
Pitch and volume follow the engine RPM and load.

## 5. Steering wheel setup (Logitech, Thrustmaster, Fanatec and others)

Unreal reads DirectInput wheels through the **Raw Input** plugin. This project enables it already.

1. **Project Settings > Plugins > Raw Input > Device Configurations > +**.
2. Enter your wheel's **Vendor ID** and **Product ID**. Find them in Windows Device Manager:
   wheel > Properties > Details > *Hardware Ids*, shown as `VID_xxxx&PID_xxxx`. Enter them as hex, e.g. `0x046D`.
3. Under **Axis Properties**, enable the axes. By default the code expects:
   steering = **Axis 1**, gas pedal = **Axis 2**, brake pedal (astern) = **Axis 3**.
   If your wheel is different, either remap them there or change `WheelSteerAxis`, `WheelThrottleAxis` and the
   other wheel settings on a BoatPawn Blueprint (see step 4's Blueprint tip).
4. If the pedals act backwards, tick **Invert Wheel Pedals**. If a resting pedal gives half throttle,
   untick **Wheel Pedal Full Range**. If steering is reversed, tick **Invert Wheel Steering**.

Note: Unreal has no built-in **force feedback** for DirectInput wheels. Adding it would need the wheel
maker's SDK (for example the Logitech G SDK).

## 6. Tuning the feel

These settings are on the BoatPawn (or a Blueprint child) under **Boat | Physics**:

- `DesignDraftFraction`: how deep the hull sits at rest.
- `BuoyancyDampingRatio`: higher values settle faster, lower values bob longer.
- `LateralDragMultiplier`: higher grips like a keel, lower slides like a jet boat.
- `PontoonsX` / `PontoonsY`: how finely the hull samples the waves.

## Project layout

```
BlueCoast.uproject             Engine 5.4, Water + EnhancedInput + RawInput plugins
Config/                        Lumen, VSM, TSR, DX12, Enhanced Input, default game mode
Source/BlueCoast/
  BoatCatalog.*                All boat specs
  BoatPawn.*                   Physics, controls, cameras, engine audio
  BlueCoastGameMode.*          Spawning and switching boats
  BlueCoastHUD.*               Speed, RPM, throttle, steering, boat info
```

## Ideas for next steps

Bow spray and wake (Niagara), shoreline foam, a marina with docking, a day/night cycle and weather,
an in-game boat-select menu with a 3D preview, and force feedback.
