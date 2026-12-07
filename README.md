# Airport Saver — Rio de Janeiro (GIG & SDU)

Native ASCII art live air traffic radar for Rio de Janeiro (`SDL2` + `Cairo` + `OpenGL ES 3.0`), built with **Gemini Neon** in the visual architecture of [ascii-reef](https://github.com/crisdias/ascii-reef) and ready to run as a desktop window or multi-monitor screensaver on Linux / Omarchy.

![Rio de Janeiro ASCII Air Traffic Radar](docs/preview-rio.png)

## Features

- **Vector-exact Rio de Janeiro topography:** Runtime scanline rasterization over OpenStreetMap vector coastlines (`~13 m` detail), 136 islands (including Ilha Fiscal, Ilha das Cobras, Villegagnon, and Ilhas Cagarras), 6 lagoons, the Rio-Niterói Bridge, and `800×500` SRTM 3D hillshading (`zoom=11` AWS Terrain Tiles) with zoom-adaptive contours (`200 m` down to `25 m`).
- **Progressive OSM Level of Detail (LOD) on a fixed character grid:** Zooming in keeps the terminal resolution and character size fixed while progressively revealing expressways (`motorway`/`trunk` below `0.30°`), major avenues (`primary` below `0.14°`), 359 taxiways, 44 aprons, 7 airport terminals, runway threshold labels, and dual-edge runways with dashed centerlines for `GIG/SBGL`, `SDU/SBRJ`, and `SBJR`.
- **Live multi-feed ADS-B traffic at 30 FPS:** Merges aircraft by `icao24` across the public **FlightRadar24** web feed (including origin/destination routes, low-altitude helicopters, and ground taxi), **`opendata.adsb.fi` v3** (with automatic fallback to **`api.adsb.lol`**), and **OpenSky Network**. Requires no API keys, keeps up to 6-minute flight trails, and extrapolates aircraft positions between updates via dead-reckoning.
- **Automatic solar day/night cycle (`UTC-3`):** Ocean depth, Guanabara Bay glow, directional 3D terrain lighting (east → north → west), subtle city glow, and aircraft contrast shift continuously with Rio de Janeiro local time across dawn, day, sunset, and night.
- **Four camera presets:** `rio` (Guanabara Bay, airports, and coastline), `tma` (Rio Terminal Area and Serra dos Órgãos), `gig` (Galeão / Ilha do Governador), and `sdu` (Santos Dumont / Aterro do Flamengo).
- **Native GPU-accelerated ASCII renderer:** Smooth OpenGL ES 3.0 phosphor glow, multi-display `--screensaver` mode, and deterministic `--demo` traffic for offline testing or screenshot generation.

## Build & Run

Arch Linux dependencies: `sdl2`, `cairo`, `mesa`/`libglvnd` (`glesv2`), `curl`, `gcc`/`g++`, `make`.

```bash
make -j4
./build/airport-saver --scene rio
```

### CLI Options

```bash
./build/airport-saver --demo --scene rio        # Deterministic offline Rio traffic simulation
./build/airport-saver --screensaver             # Fullscreen on all displays (Enter/Esc/SIGTERM exits)
./build/airport-saver --fullscreen              # Fullscreen on a single window
./build/airport-saver --scene sdu --char-size 0.9
./build/airport-saver --hour 17.5               # Override Rio local hour (0.0..24.0)
./build/airport-saver --no-fr24 --no-opensky    # Disable specific live feeds (--no-adsbfi also supported)
./build/airport-saver --no-hud --no-radar --no-labels --no-trails
./build/airport-saver --size 1920x1080 --live-wait 5 --snapshot out.png
./build/airport-saver --demo --text             # Print one ASCII frame to stdout
```

Additional flags: `--dismiss-on-mouse`, `--seed N`, `--frames N`, `--time SECONDS`, `-h`/`--help`.

### Interactive Controls

- `1` / `2` / `3` / `4`: switch scene preset (`rio`, `tma`, `gig`, `sdu`)
- `+` / `-`: zoom in / out
- Arrow keys or `W` `A` `S` `D`: pan camera (`0` resets camera)
- `[` / `]`: step local solar time backward / forward by 1 hour (`C` returns to live `UTC-3` clock)
- `R`: toggle radar sweep | `T`: toggle flight trails | `L`: toggle labels | `H`: toggle HUD | `F`: toggle fullscreen
- `Q` or `Esc`: quit

### Optional Configuration (`~/.config/airport-saver/config.json`)

```json
{
  "mouse_dismiss": false,
  "show_hud": true,
  "opensky_client_id": "",
  "opensky_client_secret": ""
}
```

Free OpenSky OAuth2 credentials (or environment variables `OPENSKY_CLIENT_ID` and `OPENSKY_CLIENT_SECRET`) raise the daily OpenSky quota from 400 to 4,000 credits and shorten the OpenSky polling interval from 30 s to 12 s.

## Regenerating Map Data

Pre-baked geometry and elevation grids live in `src/rio_map_data.h`, so building requires no network access. To refresh coastlines, islands, lagoons, runways, or SRTM tiles from OpenStreetMap and AWS Terrain Tiles:

```bash
python3 scripts/fetch_rio_map.py
```

## Tests

```bash
make check
```

## Credits

- Built with **Gemini Neon**
- Visual architecture inspired by [ascii-reef](https://github.com/crisdias/ascii-reef)
- Map features © [OpenStreetMap](https://www.openstreetmap.org/copyright) contributors
- Elevation data via AWS Terrain Tiles (Mapzen / SRTM)
- Live ADS-B traffic from FlightRadar24, `adsb.fi` / `adsb.lol`, and OpenSky Network
