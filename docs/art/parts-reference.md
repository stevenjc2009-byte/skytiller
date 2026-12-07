# Parts v2 - reference notes

What real hardware each Skytiller part sprite borrows from, in our own words.
All sprites are drawn procedurally by `tools/gen_art.py` (`tools/art/p_*.py`).
Nothing was traced, sampled or copied from any game art or photo.
Photos were looked at for proportions and detail only. Downloads stayed in a
temp folder outside the project.

Spaceflight Simulator (SFS) was used only for the **idea** of its build screen:
- separate tanks of several heights and widths
- stage and side separators as their own parts
- cones and fairings as their own parts

None of its artwork was used.

## Command

### pod1 (1 seat)
Based on Mercury and Gemini.
- Steep truncated cone, with a narrow nose cylinder on top for RCS and recovery.
- One small trapezoid window, set inside the outline of the hatch.
- Hatch hinge blocks and a handle recess.
- Shingle panel lines that run along the cone, with two ring frames.
- Thin dark band just above a brown ablative lip.

### pod3 (3 seats)
Based on Apollo CM and Orion: blunt cone, docking ring and tunnel on top.
- Two small windows only:
  - a rendezvous window, up and to the left
  - a hatch window
- This avoids a row of three.
- RCS clusters near the upper limbs, plus small recessed roll nozzles.
- Panel grid with per-panel tone.
- Dark band near the base, and an ablative lip.
- Small mission emblem of our own: white field, grey ring, orange dot.

### probe
Based on small satellite buses.
- Avionics ring made of boxed panels, one of them wrapped in gold foil.
- Antenna mast with a dish.
- Star tracker with a dark lens.
- Bolted base ring.

## Fuel tanks
Based on Saturn V stages, Falcon 9 and Soyuz, as real stage sections.
- Machined end rings with bolt rows.
- Dome weld lines.
- Barrel welds about every 1.6 m, with staggered seams that run lengthwise.
- Each barrel section has a slightly different tone.
- Brushed-metal streaks.
- Cable raceway with clamps; tanks 2 m and wider also get a thin pressurisation line.
- The long 2x6, 2x8 and 3x8 tanks have a ribbed intertank with an access door.
- Only some tanks get a vent, port, feed line or marking, so each size looks different.

## Engines
All engines are drawn without flames.
Common details:
- dark regeneratively cooled bells, with tube striations along their length
- raised hat-band stiffeners
- a lighter lip at the exit

| Engine | Based on | Details |
|---|---|---|
| Wren | small pressure-fed engines | Short bell, valve drums, gimbal actuators. |
| Kestrel | Merlin 1D | Sea-level booster engine: turbopump drum with its volute, gas generator, and the GG exhaust pipe running down beside the bell. |
| Heron | RS-27 / H-1 class | Cone-shaped thrust frame, pump, GG, exhaust duct. |
| Lumen | RL10 | Vacuum engine: short cooled upper bell, bolted joint ring, large lighter-grey radiatively cooled extension. |
| Goliath | F-1 | Thrust frame, large side turbopump, exhaust manifold ring around the bell, lighter extension below it. |

## Coupling and aero

### Stage separators (decoupler_1, decoupler_2, decoupler_3)
Thin rings.
- Upper and lower machined flanges.
- Dark frangible-joint band with bolts between them.
- Small yellow and black pyro marking.
- Pusher-spring housings.

### Side separator
Booster attach hardware, as on Ariane 5 and Delta boosters.
- Parent plate and booster plate.
- Forward and aft struts with ball fittings, plus a diagonal brace.
- Pyro bolt housing.
- Small separation thruster.

### Adapters (adapter_21, adapter_32)
Conical interstages.
- Skin with stringers.
- Bolted rings at the top and bottom.
- One umbilical access plate.

### Nose cones
Smooth tangent ogives.
- Metal tip.
- Joint between the cap and the frustum.
- Bolted base ring.
- The 1 m cone (used on boosters) also has separation-motor vents.

### Fairing
Payload fairing.
- Base skirt with a separation rail.
- Shell halves with fasteners along the split line.
- Access door.
- Ogive cap with a metal tip.

### Fin
Swept trapezoid.
- Root mount rail with rivets.
- Leading-edge cap.
- Rib lines.

## Utility

| Part | Details |
|---|---|
| Parachute canister | Mortar lid with a lifting lug, retaining strap, thin orange band. |
| Radial parachute | Saddle mount, lid seam. |
| Landing leg | Housing with a hinge clevis and damper. The strut is an outer tube plus a polished piston rod. Dished foot pad with a ball joint (after the Apollo LM and Falcon 9 legs). |
| Astronaut | EVA suit: backpack, chest control box, gold visor, joint bearings. |
| Flag | Pole with a top crossbar that holds the cloth out (there is no air), showing our own emblem. |

## Flame

The FLAME tab of the builder (the heat shields and the radiator).

| Part | Details |
|---|---|
| Heat shield | Mottled brown-grey ablator with block lines, lighter carrier ring with bolts (after Apollo's Avcoat shield). |
| Radiator | Side-mounted panel: copper coolant header down the hull side, white-coated fins with a dark gap between each, three feed pipes, orange hot outer edge. |

## Rover

The ROVER tab of the builder. The wheels (Dolly Wheel, Rover Wheel) have no notes here.

| Part | Details |
|---|---|
| Rover Frame | Bolted end rings with welds, two dark battery bays with a yellow charge strip and cooling slots, orange chassis stripe. |
| Rover Cab | Open cab: rounded hull, wide window with a seat back and a helmet in it, roll-bar posts, one hatch line, orange accent. |
| Light Bar | Dark housing on a saddle mount, four lenses in a row down the outer face, cooling ribs behind them. |

## Sources (looked at, not copied)

### SFS part catalogue (layout idea only)
- https://spaceflight-simulator.fandom.com/wiki/Parts
- https://spaceflight-simulator.fandom.com/wiki/Separator
- https://spaceflight-simulator.fandom.com/wiki/Capsule
- https://spaceflight-simulator.fandom.com/wiki/Fuel_Tanks

### NASA documents
- Apollo windows, NASA TN D-7439: https://www.nasa.gov/wp-content/uploads/static/history/alsj/tnD7439Windows.pdf
- Gemini Familiarization Manual: https://en.wikisource.org/wiki/NASA_Project_Gemini_Familiarization_Manual

### Wikimedia Commons photos
- Apollo_CSM_lunar_orbit.jpg
- Soyuz_MS.jpg
- the Orion "selfie" image
- Iss071e052057.jpg (Dragon)
- SpaceX_Testing_Merlin_1D_Engine_In_Texas.jpg
- F-1_rocket_engine_at_KSC.jpg
- RL-10_rocket_engine_(30432256313).jpg
- the Apollo 14 LM image
- the Apollo 11 launch image
