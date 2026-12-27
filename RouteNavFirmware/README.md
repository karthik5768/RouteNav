# RouteNav display (ESP32-C3 + 1.28" round GC9A01)

PlatformIO project. Open this folder in VS Code / PlatformIO and press Build. Everything you are likely to change is in `src/config.h`.

## Wiring
| Display | ESP32-C3 |
|---|---|
| SCL | GPIO7 |
| SDA | GPIO6 |
| DC | GPIO5 |
| CS | GPIO10 |
| RST | GPIO4 |
| **RPM pickup output** | **GPIO3** (`PIN_RPM`) |


The pickup is wired to GPIO3. Share the ground with the pickup circuit. Refer to circuit.jpeg for the pickup circuit

## RPM setup (config.h)
- `RPM_SPARKS_PER_REV` 1.0 = one spark per revolution (Discover). Use 0.5 for a wasted-spark-less 4-stroke single that sparks once per 2 revs. 
- `RPM_MAX` end of dial, `RPM_WARN` amber from, `RPM_REDLINE` red from. 
- `RPM_DEMO 1` sweeps a fake RPM while no phone is connected, so you can see the gauge on the bench.
- RPM is measured on the ESP itself (median of the last 3 spark gaps), not by the phone.

## App toggles
Dark / Light / GTA / Radar, background tiles, tilt slider, **RPM ring on the map**, **Full RPM dial**.
Full dial replaces the map with an analogue cluster; the next turn and its distance sit in the bottom panel.

## File map
```
src/
  main.cpp            setup + loop only
  config.h            pins, RPM scale, defaults, memory sizes
  app_state.h/.cpp    shared data + applying staged updates
  protocol.h/.cpp     BLE packet decoding
  ble_link.h/.cpp     BLE server
  rpm_input.h/.cpp    spark interrupt, RPM maths, smoothing
  demo.h/.cpp         fake route / roads / RPM
  gfx/  display, draw_util (lines, text, arcs), theme (colours per style)
  ui/   screens (picks map or cluster), map_view, map_layers (roads + tiles),
        rpm_ring, rpm_cluster, hud (plates, status), icons (turn arrows), avatar, rims
```
Change colours: `gfx/theme.cpp`. Change the dial layout: `ui/rpm_cluster.cpp`. Change the ring: `ui/rpm_ring.cpp`.

## BLE packets (little-endian)
```
0x01 total:u16                      begin route
0x02 start:u16 {lat:i32 lon:i32}*   route points (micro-degrees)
0x03                                route complete
0x10 lat lon hdg:u16(deg*10) spd:u16(cm/s)   position
0x11 type:u8 dist:u16 name...       next maneuver (0 straight,1 L,2 R,3 slight L,4 slight R,5 sharp L,6 sharp R,7 U-turn,8 arrive)
0x20                                clear route
0x40 style tilt tiles rpm           style 0..3, tilt 0..100, tiles 0/1, rpm bit0 = ring, bit1 = full dial
0x30 lat lon / 0x31 roads / 0x34 triangles / 0x32 swap     background map set
```
Service `7a0c0001-3d1e-4c36-9a6a-5c1d2b9e0001`, RX `7a0c0002-...`, name "RouteNav".

## Credits
Background roads and tiles come from Mapbox vector tiles (OpenStreetMap data).
