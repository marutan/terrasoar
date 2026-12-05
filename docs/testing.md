# Testing

Every phase ends with a regression suite that all later phases must keep
green. A phase is done only when its tests pass on every CI configuration
(Windows and Linux × Qt 5/Qt 6), and no earlier test has been disabled.

## Running the tests

From a build directory:

```sh
QT_QPA_PLATFORM=offscreen make check
```

`make check` builds and runs every test project in `tests/`. Run one
project's tests with `make -C tests/<name> check`, or run its binary
directly. Qt Test options work as usual:

```sh
./tests/deps/tst_deps                       # all cases
./tests/deps/tst_deps projGeodeticToEcef    # one case
./tests/perf/tst_perf -functions            # list cases
./tests/perf/tst_perf -o result.xml,xml     # JUnit-style output
```

### Environment variables

| Variable | Effect |
| --- | --- |
| `QT_QPA_PLATFORM=offscreen` | Run without a display. Tests that need one skip |
| `TS_REQUIRE_GL=1` | A missing OpenGL 3.3 context is a failure, not a skip (CI) |
| `TS_WMS_CATALOGUE_URL=<url>` | Where the Add Web Map Service (WMS) Layer dialog fetches the catalogue; empty to fetch nothing (`tests/ui` sets it) |
| `TS_WMTS_CATALOGUE_URL=<url>` | The same for the Add Web Map Tile Service (WMTS) Layer dialog |
| `TS_XYZ_CATALOGUE_URL=<url>` | The same for the Add XYZ Tile Layer dialog |
| `TS_WFS_CATALOGUE_URL=<url>` | The same for the Add Web Feature Service (WFS) Layer dialog |
| `TS_BASEPACK_DIR=<dir>` | The application and `tests/ui` use the base pack in `<dir>` (`tests/ui` sets it to a fixture pack itself); `tests/packager` also checks the real pack there, and `tests/globe` compares its golden images |
| `TS_PROJECTS_DIR=<dir>` | The application makes and looks for projects (the default project included) in `<dir>` instead of `TerraSoar` in the documents folder; `tests/project`, `tests/ui` and `tests/smoke` set it to a temporary folder |
| `TS_CONFIG_DIR=<dir>` | The application keeps its settings (`terrasoar.ini`, the project used last among them) in `<dir>`; `tests/smoke` sets it |
| `TS_EXPECT_SOFTWARE_GL=1` | The GL context must be a software rasteriser such as llvmpipe (CI) |
| `LIBGL_ALWAYS_SOFTWARE=1` | Make Mesa use llvmpipe |
| `QT_OPENGL=software` | Windows: Qt loads `opengl32sw.dll` instead of the system OpenGL |
| `GALLIUM_DRIVER=llvmpipe` | Windows Mesa: use llvmpipe rather than another Gallium driver |
| `TSAN_OPTIONS=ignore_noninstrumented_modules=1 suppressions=tests/tsan.supp` | ThreadSanitizer: ignore what uninstrumented libraries (Qt, glib) do in memory, and suppressions for third-party code |
| `TS_UPDATE_GOLDEN=1` | Golden-image tests write the rendered images as the new golden images instead of comparing |
| `TS_VMAP0_PACKS_DIR=<dir>` | `tests/globe`'s VMAP0 frame budget draws the real VMAP0 packs in `<dir>` (one built pack per subdirectory, as `make packs` leaves them in `<build>/packs`) over Europe, instead of the clipped tile (a manual check, not in CI) |
| `TS_GOLDEN_OUTPUT=<dir>` | Golden-image tests that fail save `<name>-actual.png` and `<name>-diff.png` there (CI uploads them as an artefact) |

The offscreen platform cannot show OpenGL views (and without a display it
can't create contexts at all), so the GPU tests skip there and the
application shows a message instead of the globe. To run the GPU tests
without a display, use a virtual X server:

```sh
LIBGL_ALWAYS_SOFTWARE=1 QT_QPA_PLATFORM=xcb TS_REQUIRE_GL=1 \
    xvfb-run -a -s "-screen 0 1280x1024x24" make check
```

## Test projects

Each core subsection has its own project. App-level projects test the
application as a whole.

| Project | Tests |
| --- | --- |
| `tests/base` | Build information, version, compiler, program name |
| `tests/deps` | GDAL, PROJ, GEOS and SQLite: versions, opening the sample files, error reporting, concurrent use with own handles, a PROJ benchmark |
| `tests/perf` | Frame-time statistics and percentiles, process memory and CPU readings, benchmarks |
| `tests/i18n` | English fallback, pseudo-translation rules, placeholders and plurals survive, concurrency |
| `tests/gl` | Software-renderer detection, OpenGL 3.3 core context creation |
| `tests/maths` | Vectors, matrices, rays, the high/low float split |
| `tests/geo` | WGS 84, geodetic ↔ ECEF round trips and against PROJ, normals, ray picking, geodesics and rhumb lines against reference data; coordinates and distances as text (whole degrees and round distances for the scale bar) |
| `tests/render` | (GPU) The OpenGL 3.3 backend: draws, viewport orientation, instancing, uniform offsets, textures, depth, blending, error reporting |
| `tests/camera` | Pose limits, frames, pixel ↔ ray ↔ globe round trips, pan and zoom keep the point under the pointer, frame-rate independence at 10/20/60/144 fps, inertia, flights, stalls. The flat map: pose limits, the map frame and copies of the world, pixel ↔ point round trips on every projection, true scale at the centre, the same geodesic distance in every view; the change between globe and map (centre fixed in every frame, frame-rate independence, turning round, input ignored); map pan, zoom, keys and inertia (frame-rate independent, wrapping round the world, stopping at the edge); the scale bar; the flat map turned and tilted in every projection (pixel round trips, north where the heading says, nothing picked beyond the far limit), drags and keys on it (the place under the pointer, Forward the way the view faces, turning and tilting, back to north-up), the change from a turned, tilted map and back, the eye above the relief |
| `tests/tiling` | Tile keys, bounds and parent/child at the antimeridian and poles, meshes (positions, skirts, winding), selection (coverage without overlap, culling, expected tile sets, refinement order), LRU cache, loader (cancellation, cache, a many-tile stress test while the camera moves); selection on the flat map (coverage, culling across the wrap and beyond the map's edge, error following the projection, minimum level, geometry error, both views during the change), strip indices; failed loads not delivered and not asked for again until the delay is over; on a turned or tilted map in every projection (every pixel covered once, errors at their distance within the limit, levels never finer up the view, nothing beyond the far limit, requests by error then nearest, a fixed limit on tiles), straight down unchanged, tilted selections within their time and tile budgets |
| `tests/kml` | Every KML element read from a fixture (structure, geometries, times, views, regions, overlays, network links), unknown elements kept and listed, style resolution (StyleMap, inline, ListStyle, another file), colours, KMZ archives and their resources, GDAL's KML test files (Google's KML Samples and odd cases), broken files; placemarks as vector features (styles, the antimeridian) and billboards (icons, labels, KMZ icons), raised shapes (altitude modes, walls, long edges divided), ground overlays (placement, rotation, quads, warped tiles) and screen overlay placement, times, tracks, Regions and NetworkLink addresses, 100,000 placemarks within time budgets, files written by GDAL (and so QGIS), editing (paths, moves, handles and vertices, undo and redo), writing (unchanged round trips of every fixture, edits, new documents checked against the OGC schema, KMZ, GDAL reading the result), the KML provider (tiles, picking), view poses and balloon HTML |
| `tests/layers` | Layer tree model under `QAbstractItemModelTester`; insert, remove, move between collections, drag and drop; effective opacity and visibility; the draw stack (composite groups, nested groups, vectors above imagery); JSON; project round trip, format version 3 and versions 1 and 2 refused (fixtures in `tests/data/projects`); provider sharing; layer status (icon, tooltip, not saved, not a change of the stack); the clock's state in projects (`view.clock`) |
| `tests/project` | Project folders: safe names on every system, free names, making and opening projects (refused inside another project, in a folder that isn't empty, versions 1 and 2), the lock refusing a second store, copying data in with its sidecars (renamed together, progress, cancellation leaving nothing, many threads into one folder), GDAL's sidecars of a dataset, folders and moves (renames, case-only renames, refusals), the journal after a crash (moves recorded, moves that didn't happen forgotten, unfinished copies deleted), trash and backups (interval, forced, restore of KML and removed data, the newest kept, trash emptied when nothing needs it), a backup benchmark |
| `tests/providers` | Solid-colour and checkerboard test imagery: sizes, determinism, labels, cancellation, a shared instance on many threads. SQLite tile stores and tiled GeoPackages: write and read back, missing and undecodable tiles, bad metadata, ancestors and attributes, every truncation and byte change of a geometry blob (under ASan), a shared provider on many threads |
| `tests/packs` | Pack manifests: round trip, refused input (unsafe paths, newer formats, bad checksums), variants (`variantOf`, `variant`) and the registry drawing each month's variant, its attribution, the base pack's for other months, and Blue Marble's default time while variants are installed, verification finding changed, truncated and missing files, concurrent verification; where the base pack is found |
| `tests/orbits` | SGP4/SDP4 against every case of the reference test set (Vallado et al. 2006: positions and velocities at every listed time within 2×10⁻⁷ km and km/s, and the error codes in order), near-Earth, deep-space, 12- and 24-hour resonant, eccentric, low-perigee and negative-inclination cases, the error codes, epochs (at, far before and after, across years), the three gravity models against Vallado's values, both modes; TLE parsing (fields, exponents, checksums, columns, three-line names, Alpha-5 numbers), OMM JSON (numbers and strings), a whole CelesTrak group as TLE and OMM, writing TLEs back; Julian dates, sidereal time (Vallado's example 3-5) and TEME to Earth-fixed (the paper's example); states, time spans, tracks covering exactly their spans and reusing their points as the clock moves, the antimeridian, footprints, look angles, passes (the ISS over London, a pass under way, never seen, geostationary always up), the orbit worker (latest request wins), CelesTrak addresses and downloads through the cache against a mock server (fresh, revalidated, forced, failing, not element sets, offline), layer sources and styles, drawing helpers. Data: `tests/orbits/data/README.md` |
| `tests/ais` | Sentences (tag blocks, checksums, fill bits, bad fields), reassembly in and out of order and interleaved, every supported message type against pyais's published values (Class A and B positions and static data, base stations, SAR aircraft, aids to navigation, long-range, rates of turn), "not available" values missing; every reader on fixture recordings of the same made-up harbour (tracks within metres of the truth), untimed logs, NOAA CSV columns guessed, malformed lines reported with their line; vessel tracks (static data over time, staleness by class and speed, gaps), symbols (heading or course, shapes, hull placement), course vectors, layer sources and styles, filters, export; live sources against mock TCP and UDP senders and a mock Digitraffic (reconnection, back-off, the user header, recording read back); a day of NOAA-like data (2.9 million reports) and the CSV reading rate within budgets; an optional live Digitraffic check. Data: `tests/ais/data/README.md` |
| `tests/adsb` | The decoder against the published examples of *The 1090 MHz Riddle* (identification, airborne and surface positions globally and locally, both velocity subtypes, DF 4 altitude and DF 5 identity, parity, every one-bit error), altitude codes (Q bit and Gillham), longitude zones, CPR round trips (equator, poles, antimeridian, surface) and zone boundaries, pairs too far apart, unknown addresses; every reader on fixture recordings of the same made-up flights (tracks within metres of the truth), malformed lines reported with their line, CSV column guessing, Beast in pieces, receiver counters and their wrap; the track store (sorting, duplicates, interpolation across the antimeridian, gaps, staleness), each trail mode at given clock times, heights (geometric, barometric through the standard atmosphere and geoid, on the ground); layer sources and styles, filters, export (KML, GPX, CSV read back); live receivers against mock TCP servers (SBS in pieces, Beast dropping and reconnecting, recording read back); a day's recording (1.7 million reports) and the SBS reading rate within budgets; an optional live receiver. Data: `tests/adsb/data/README.md` |
| `tests/packager` | The packager on generated fixtures: valid, closed land polygons inside their tiles, lakes and islands in lakes, the antimeridian and the pole, area within 0.1 %, the tile pyramid matching the mosaic pixel for pixel, a whole pack build with its manifest, notices and size budget. With `TS_BASEPACK_DIR`: the real pack (checksums, budget, every tile and polygon, spot checks) |
| `tests/vmap0` | The packager's VPF reader and VMAP0 conversion: a synthetic VPF database written by the test (every column type in both byte orders, variable-length rows and their index, a thematic index, the winged-edge topology with a hole made of a loop edge, a lake and a road cut at a tile edge, broken topology reported) and one real VMAP0 tile (`tests/data/vmap0`: feature counts per class, every feature built, value descriptions, the data quality coverage); the conversion (pieces joined across the tile edge, filters, ESRI's features only where wanted, decoded attributes, NULLs, every feature accounted for, valid geometry, simplification within each level's tolerance, tile pieces without gaps or overlaps); every `vmap0-*` configuration consistent (tables, style rules, labels, the ESRI split); a pack built from the tile, installed from the mock server, updated, read through the registry and removed; regional packs read together; with `TS_BASEPACK_DIR`, VMAP0's coastline within its stated accuracy of GSHHG's |
| `tests/globe` | (GPU) Golden images (plain and checkerboard globe; two layers at 50 %; a group composited and multiplied; vector fills and outlines at the antimeridian, the pole and around a lake; the graticule layer over imagery; with `TS_BASEPACK_DIR`, the real base pack over the UK, the Pacific antimeridian and both poles at several zoom levels), shared imagery sources, silhouette against CPU picking, horizon and marker jitter 1 m above the surface, high-DPI; the flat map and the change to it (golden images at morph 0, 0.5 and 1 with imagery, vectors, the graticule and markers; Miller and Web Mercator; across the antimeridian; the map's edges; with `TS_BASEPACK_DIR` the real pack on the maps), the centre fixed through the change, the map filling the view across the wrap, the frame rate of a scripted change; WMS overlays at 50 % on the globe, the maps and through the morph (from an EPSG:4326 server and a Web Mercator one, and over Blue Marble with `TS_BASEPACK_DIR`), and the two servers drawing the same picture; WMTS overlays from a mock server in EPSG:4326 and Web Mercator tile matrix sets on the globe, the maps and through the morph, and every tile matrix set (lined up with the quadtree, Web Mercator, and a grid that isn't) drawing the same picture as WMS; a downloaded offline region drawn with no network (no request made, the same picture as online); satellites: golden images of the ISS and a GPS satellite with their past and future tracks on the globe (near and far) and on Mercator and Miller maps, tracks hidden behind the Earth and seen past its edge, markers in space beyond the far plane, ground tracks split where the map wraps, and 6000 satellites (positions, ten tracks, frames on the globe and the map) within the software frame budget; aircraft (golden images of markers, labels, drop lines and trails, markers turned to their headings, 1000 aircraft with an hour of trail within the frame budget); ships (golden images of a harbour with type colours, course vectors, hulls to scale and each trail mode on the globe and the map, hulls placed from the reported dimensions, 10 000 stations with 1500 trails within the frame budget); a turned map, a tilted one fading into the haze and sky, a conic at the tilt limit and half way back to the globe from a turned, tilted map (golden images), a tilted map in relief without cracks, frames at the tilt limits with and without terrain within the frame and GPU budgets; VMAP0 (golden images of each theme from the real tile over Blue Marble on the globe and the map, whole Earth and regional, with `TS_BASEPACK_DIR`; every theme at once within the frame and GPU budgets, on the real packs with `TS_VMAP0_PACKS_DIR`) |
| `tests/projection` | Mercator, Web Mercator and Miller: forward and inverse against PROJ over a global grid (1 mm), round trips, published values, domains and bounds, a shifted central meridian, scale factors, many threads; (GPU) each projection's GLSL read back and compared with the C++ |
| `tests/network` | (Mock HTTP server) the HTTP client: responses, retries with back-off and Retry-After, connection failures, timeouts, oversized bodies, redirects, cancellation dropping the connection or finishing a response already arriving, the in-flight and per-server limits, a proxy, many threads; HTTP dates and freshness rules; the tile disk cache: LRU eviction, surviving restarts, recovery from damaged files, many threads |
| `tests/regions` | (Mock WMS) Region geometry: rectangles and polygons across the antimeridian, refusals; tile sets and counts against a test of every tile, large counts, samples; the region list; pinned tiles surviving cache pressure, shared pins, unpinning, the version 1 cache upgraded; the bulk-download flag and refusal; downloads pinning every tile, resuming, pause, cancel, an unreachable server pausing the download, server errors; the size estimate within ±30 % of the download |
| `tests/wmts` | CRSs through PROJ (axis order, units, area of use; Big Ben in British National Grid), a British National Grid tile window by hand, LAEA and RD New corners from real documents, the mock's British National Grid tiles reprojected at every level and offline; the shipped WMTS catalogue, and the WMS and WMTS catalogue formats refusing each other's files; offline regions from WMTS (the tiles each quadtree tile is made from pinned, a whole region downloaded and drawn with the server gone, a forbidden one refused); seven real capabilities documents, KVP and RESTful, and synthetic odd ones (`tests/data/wmts`), broken documents; CRS spellings, scale denominators to pixel sizes in degrees and metres, corner axis order; the tile chosen for a quadtree tile and its pixel window, hand-computed, in EPSG:4326 (lined up and not) and Web Mercator; limits and bounds; GetTile URLs and filled templates with style, format and dimensions; sources from real capabilities; JSON; (mock WMTS) each tile matrix set drawn right, KVP and RESTful, the disk cache per WMTS tile, dimension values in cache keys, 404, server errors, offline, cancellation, the registry |
| `tests/time` | ISO 8601 times (precisions, offsets, `current`) and durations, time extents (lists out of order, daily intervals over 26 years, gaps, monthly, six-hourly, continuous, up to `current`): the latest time not after a given one, previous and next, counts and steps, values written as the extent writes them; layer time modes (clock, month of the year, fixed), JSON; the GetMap TIME and source id for each clock time, a WMTS Time replaced, the layer stack at a time; the program clock; the program clock running at a rate, paused, stepped, faster and slower, real time, ticking only when asked |
| `tests/xyz` | XYZ/TMS templates accepted and refused, formats, addresses (`{y}`, `{-y}`, TMS, subdomains), the Web Mercator matrices made for a source (zooms, pixel sizes, deepest level, bounds), JSON; the shipped XYZ catalogue and catalogue errors; (mock XYZ server) every way of addressing drawing the same picture, the disk cache, 404 and errors, bounds and the coarsest zoom, an offline region downloaded and drawn offline and a forbidden one refused, the registry |
| `tests/wfs` | Three real WFS 2.0 capabilities documents (`tests/data/wfs`) and broken ones; GetFeature requests (BBOX axis order, paging, 1.1.0), output formats, minimum levels, JSON; real GeoJSON and GML 3.2 answers giving the same features, every GML axis order, GML 2, curves, exceptions; style rules and simplestyle; meshing in runs with points; (mock WFS) levels, paging and its limit, GeoJSON and GML agreeing, the disk cache and offline, picking, style rules on load, offline regions, the registry, concurrency |
| `tests/wms` | Seven real capabilities documents and synthetic odd ones (`tests/data/wms`), broken documents; TIME and other dimensions (1.3.0 and 1.1.1, inherited) and their GetMap parameters; GetFeatureInfo addresses, formats, requests for a point and answers in GeoJSON, GML, MapServer and ArcGIS XML, HTML and plain text (`tests/data/wms/featureinfo`); BBOX axis order for every version and CRS, GetMap and GetCapabilities URLs, CRS and format choice, sources from capabilities, the catalogue; (mock WMS) the provider's disk cache across restarts, revalidation, no-store, offline, server errors, Web Mercator, cancellation of tiles leaving the view, an idle loader while the server fails |
| `tests/vector` | Vector styles; meshing (area, triangles within a cell, vertices on the ellipsoid, lakes, no outline along tile edges at the antimeridian and the pole, line strings, small rings, cancellation), concurrent meshers, the feature loader and a stress test, a meshing benchmark |
| `tests/smoke` | Launches the built `terrasoar`: clean start and exit (headless), pseudo and other locales, `--version`, usage errors, start-up measurement, idle CPU, GL 3.3 under software rendering, the globe window on the real platform, an offline start (proxies pointing at a closed port) with the base layers drawn and credited; a project given on the command line (one saved in the map view) and a missing one; a project with a WMS layer drawn from a mock server, and settling with the server gone |
| `tests/help` | The user guide in the program: heading anchors as GitHub makes them (repeats, accents), link resolution (pages, anchors, web, files outside the guide on GitHub at the version's tag, missing pages), the contents order, every `docs/user/` page built in unchanged and rendering with every link, anchor and image resolving, the dialogs' help sections, images fitted to the view, search; the window: opens at the contents and is reused, links, Back, Forward and Contents, outside links to the browser, sidebar search, find in page, its page and size remembered, owned by the main window or a modal dialog |
| `tests/ui` | Main window: opens and closes, quit action, English texts, pseudo-locale at creation and at run time, no truncated text; the base pack found, damaged (reported, still usable) and missing (test imagery); layer dock (visibility, opacity, add and remove), project save and open; globe view or its fallback, drag and wheel, status bar readout, debug overlay and Reset View, no frames while idle; View → 2D Map there and back, the map under drags, the scale bar, the projection menu; the Add Web Map Service (WMS) Layer dialog end to end (catalogue, layers, style and format, the 1.1.1 fallback, error messages); the Add Web Map Tile Service (WMTS) Layer dialog end to end (catalogue and its credit, layers, style, format, tile matrix set and the Time dimension, a typed date, KVP and RESTful addresses, a WMS address told apart), KML opened into the layer tree (collections per folder, Places layers, a balloon on click, Fly There, icons and labels drawn and hidden behind the Earth, a KMZ, raised shapes with walls, ground and screen overlays, NetworkLinks local and on the web (and offline from the last copy), double-click to fly, a large file opened without stopping the window, saving, editing (drawing, handles, undo and redo, properties, the clipboard, files made editable, projects), Regions, radio and hidden-children folders, the clock), the Add Web Feature Service (WFS) Layer dialog and a WFS layer end to end (catalogue, feature types, colour, nothing asked when zoomed out, tiles asked near the grid, What Is Here listing the feature under the point), What Is Here (a click on the globe reported once and a drag not, GetFeatureInfo sent for the queryable layer only and its JSON, HTML and text answers listed with the point the server was asked about, the action turning it off), a WMS layer with TIME end to end (the dialog's time choice, the time slider shown, the GetMap TIME for each slider position, back, forward and play, a fixed time from the layer's Time menu, the clock saved in the project), the Add XYZ Tile Layer dialog end to end (catalogue, fields filled from it, templates explained and refused, TMS, the definition), layer status in the dock, a WMS layer drawn and credited; an offline region set up (count, estimate, terms warning and refusals), downloaded, listed and deleted; rectangles and polygons drawn on the globe; satellites: a TLE file as a layer (markers, names, tracks, the clock ticking, the list filtered and shown), a CelesTrak group from a mock server (the dialog, the cache, Refresh Elements, the last download when the server fails), pasted TLEs, a marker clicked and its details and next pass, footprints and ground tracks, old elements marked; the status bar clock (play, pause, steps, speeds) and projects keeping it; aircraft: recordings opened and played, live receivers, the list, details, following and export; ships: an AIS log opened (the clock at its start, names, trails, course vectors, filters), details, following and export, the list and the layer's menu, a mock receiver over TCP, a feed's credit, and projects keeping ship layers; the navigation controls: View → Navigation Controls beside Scale Bar and Attributions, on by default, hiding them on the globe and the map so clicks reach the view, another corner clear of the scale bar, both kept across a restart; each control by mouse (clicks and holds, the compass ring and N, the sliders following the camera, Home), touch and keyboard (Enter, Tab from the view), on the globe and the map, sizes, names and tooltips, no clicks reaching the view, idle with them shown; 3:1 contrast over light, dark and busy backgrounds in every state, high contrast, larger fonts |

Shared helpers are in `tests/support/`: `ts::test::runConcurrently()`
starts many threads and releases them together; `ts::test::OffscreenGl`
gives a GPU test an OpenGL 3.3 context and render device
(`TS_TEST_REQUIRE_GL` skips, or fails under `TS_REQUIRE_GL=1`);
`ts::test::checkGolden()` compares an image with its golden image;
`ts::test::MockHttpServer` is a local HTTP server on its own thread (it can
delay, stall, hang up, send too much or act as a proxy) and
`mockWmsHandler()` makes it a WMS whose test pattern is the same in every
CRS. No test needs the internet.
Sample files are in `tests/data/` (see its README). Test code
finds them through `TS_TEST_DATA_DIR`.

### Golden images

`tests/globe` renders fixed views offscreen and compares them with
`tests/data/golden/*.png`. Rendering differs slightly between drivers, so
the comparison runs only on Mesa llvmpipe, the renderer every CI job uses,
and allows small differences between llvmpipe versions: at most 0.5 % of
the pixels may differ by more than 12 levels in any channel. On other
renderers the test renders (and checks for errors) but skips the
comparison.

After an intended change to the picture, regenerate the images on
llvmpipe, look at every changed one, and commit them with the change:

```sh
LIBGL_ALWAYS_SOFTWARE=1 QT_QPA_PLATFORM=xcb TS_UPDATE_GOLDEN=1 \
    xvfb-run -a ./tests/globe/tst_globe goldenImages
git diff --stat tests/data/golden
```

When CI fails a comparison it uploads the actual and difference images
(`golden-output-*` artefacts).

### Application exit codes

The smoke tests check these. They are part of the command-line contract:

| Code | Meaning |
| --- | --- |
| 0 | Success |
| 1 | Failure (e.g. `--gl-check` found no OpenGL 3.3, a measurement file could not be written) |
| 2 | Usage error (bad option value) |

## Adding a test project

Every new subsection gets its own test project, written with the code:

```sh
python3 tools/new_test_project.py <subsection>
```

This creates `tests/<subsection>/` from `tests/template/` and adds it to
`tests/tests.pro`. The generated file has three sections to fill in:

1. **Behaviour:** one private slot per case. Use `_data()` slots for
   tables of inputs. Cover edge cases explicitly: poles, the antimeridian,
   empty input, invalid input, error paths.
2. **Thread safety:** for a reentrant class, a test where many threads use
   their own instances (`runConcurrently` with
   `ts::test::concurrentThreadCount`). For a thread-safe service, a stress
   test where they share one instance.
3. **Performance:** a `QBENCHMARK` for each hot path (coordinate
   conversion, tile selection, decoding, …).

Use `QTEST_GUILESS_MAIN` for core tests. Use `QTEST_MAIN` only when the
test needs widgets. Tests needing the app's sources include
`$$TS_ROOT/app/app.pri`, as `tests/ui/ui.pro` does.

Rules:

- Tests are deterministic and need no network. Network tests (Phase 5)
  use a local mock server.
- A test that can't run in an environment calls `QSKIP` with the reason
  and the variable that turns the skip into a failure. It never passes
  silently.
- Never disable or weaken an existing test to make a change pass.

## ThreadSanitizer

```sh
mkdir -p build/tsan && cd build/tsan
qmake6 -spec linux-clang ../../terrasoar.pro CONFIG+=tsan
make -j"$(nproc)"
TSAN_OPTIONS="halt_on_error=1 ignore_noninstrumented_modules=1 \
suppressions=$PWD/../../tests/tsan.supp" QT_QPA_PLATFORM=offscreen make check
```

TSan builds run the unit and stress tests. They leave out `tests/smoke`,
because the smoke tests launch the app with `QProcess`, and the TSan runtime
aborts on its vfork-based process start. Smoke tests run in every other
configuration.

Any report in Terra Soar's own code is a bug: fix it. Suppressions are only
for uninstrumented third-party code, each with a reason
(see `tests/tsan.supp`).

## AddressSanitizer and UBSan

```sh
mkdir -p build/asan && cd build/asan
qmake6 -spec linux-clang ../../terrasoar.pro CONFIG+=asan
make -j"$(nproc)"
ASAN_OPTIONS=detect_leaks=1 QT_QPA_PLATFORM=offscreen make check
```

The `asan` build finds memory errors and leaks (AddressSanitizer) and
undefined behaviour (UBSan). Undefined behaviour stops the program, so the
test fails. CI runs it on every push with no reports allowed. Like the TSan
job it uses the offscreen platform, because Mesa's llvmpipe isn't
instrumented.

## Static analysis

```sh
make analyze                                            # from a build directory
python3 tools/checks/run_static_analysis.py --changed   # only your changes
```

Runs cppcheck, clazy and clang-tidy, in that order, stopping at the first
with findings unless `--keep-going` is given (see
[building.md](building.md#static-analysis) and
[coding-standards.md](coding-standards.md#warnings-and-static-analysis)).
`--self-test` checks that each tool still reports the known-bad code in
`tests/static_analysis/`; CI runs it before every analysis.

## Before opening a pull request

1. `make check` in a normal build (with `CONFIG+=werror`).
2. `python3 tools/checks/run_all.py` for the style and documentation checks.
3. `make analyze`, or `run_static_analysis.py --changed`, for the static
   analysis.
4. For threading or memory changes, the TSan and ASan builds above.

CI runs all of these; running them first saves a round trip.

## Style and documentation checks

```sh
python3 tools/checks/run_all.py
```

These run clang-format, the include-order check, the no-`auto` check, the
translatable-string check, the licence audit, the translation-file check
and Doxygen
(see [coding-standards.md](coding-standards.md)). CI fails on any of them.

## Translation tests

- `update_translations.py --check` fails if a translatable string is
  missing from `translations/terrasoar_en.ts`, if the file has stale
  entries, or if any entry is unfinished.
- `check_translatable.py` fails if a literal reaches a user-visible API
  without being wrapped, or if a `QCoreApplication::translate()` context
  is a variable (lupdate would miss the strings).
- `tests/ui` and `tests/smoke` run the UI under the generated
  pseudo-locale (`--pseudo-locale`, about 30% longer, accented). They fail
  if any text is untranslated or truncated.

## Performance

**Benchmarks** are `QBENCHMARK` cases in the unit test projects. The
nightly workflow runs them and keeps the XML results as an artefact.

**Start-up, memory and idle CPU** are measured by running the app with
`--measure`:

```sh
python3 tools/perf/measure_startup.py build/release/app/terrasoar
```

It runs the app five times, takes the medians, and fails if:

- peak memory is over the 256 MB budget,
- idle CPU over 10 s is above 1% (the idle period starts once start-up
  work in the background, the base pack's checksum check, has finished), or
- start-up time or peak memory is more than 10% worse than the baseline
  (start-up also gets 50 ms of absolute slack for noisy runners).

Baselines are JSON files in `tools/perf/baselines/`:

| File | Recorded on |
| --- | --- |
| `empty-app.json` | A developer machine (Qt 6.4, GCC 13, offscreen); the default for local runs |
| `ci-linux-llvmpipe.json` | The nightly CI runner (Mesa llvmpipe under Xvfb). Not recorded yet; until it is, the nightly checks only the fixed budgets |
| `reference-pc.json` | The self-hosted reference PC (Core i3-4130, HD Graphics 4400, 4 GB) |

To record or update a baseline, use `--update-baseline --baseline <file>`
on the machine it describes, and commit the file with a note on why it
changed.

Later phases add scripted camera flights, frame-time and memory checks
during the flights, and a fake-clock test that replays the same input at
10, 20, 60 and 144 fps.

## Continuous integration

| Workflow | When | Jobs |
| --- | --- | --- |
| `ci.yml` | Every push and pull request | Style checks; Linux GCC and Clang × Qt 5.15/6 (GL tests under Xvfb + llvmpipe); Windows MSVC × Qt 5.15/6; ThreadSanitizer; AddressSanitizer + UBSan; static analysis of the changed files (whole tree on `main`), after the tooling self-test |
| `nightly.yml` | Nightly, on demand, from `release.yml` | Benchmarks, start-up/memory/idle checks, API docs artefact, optional reference-PC run; full-tree static analysis and MSVC `/analyze`, with reports as artefacts |
| `packages.yml` | Changes to the packaging, nightly, on demand, from `release.yml` | The AppImage, Flatpak bundle and Windows installer, each built with the base pack and install-tested (installed, started, base pack and PROJ database checked, imagery drawn; Windows also upgraded and uninstalled), with the licence audit of what they bundle ([packaging.md](release/packaging.md)) |
| `release.yml` | `v*` tags; dry run on changes to it or `tools/release/`, on demand | Version check, then `ci.yml`, `nightly.yml` and `packages.yml` on the tagged commit; only if all pass, the GitHub release with the packages, source tarball and checksums ([process.md](release/process.md)) |

On Windows, CI installs Mesa llvmpipe (from
[mesa-dist-win](https://github.com/pal1000/mesa-dist-win), version and
SHA-256 pinned in `ci.yml`) as Qt's `opengl32sw.dll`, and the GL tests
require a software OpenGL 3.3 context on both Qt 5 and Qt 6. Qt 5's own
`opengl32sw.dll` (Mesa 12) only offers OpenGL 3.0, so it is replaced.

Qt Test's console output doesn't reach the log on the Windows runners. CI
sets `TESTARGS="-o -,txt -o testresults.txt,txt"`, so each test also writes
`testresults.txt` in its build directory, and prints those files when a
test fails.

Golden-image tests (Phase 1 on), network mock-server tests (Phase 5) and
install tests (Phase 8) join these workflows in the phases that introduce
them.
