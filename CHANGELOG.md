# Changelog

All notable changes to Terra Soar. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/); versions follow
[Semantic Versioning](https://semver.org/) (see
[docs/release/process.md](docs/release/process.md)).

## [Unreleased]

### Changed

- Add Folder in the Layers panel's right-click menu, on an entry in a KML
  file, adds a folder to that KML file (where the entry is) instead of to
  the project.

## [0.0.10] – 2026-12-06

### Added

- Places, paths, areas, overlays and folders can be dragged from one KML
  file into another in the Layers panel (Ctrl copies them), with their
  styles and pictures; Undo takes back the change in both files.

### Changed

- Projects are now folders that hold their own data (format version 3).
  Projects saved by Terra Soar 0.0.9 and earlier can no longer be opened.
- Terra Soar always works in a project and saves it as you go: there is
  no Save any more. It starts in the project used last, or in the
  **default** project (in `TerraSoar` in your documents), made the first
  time.
- The File menu has **New Project…**, **Open Project…**, **Open Default
  Project**, **Save Copy of Project As…** and **Restore Earlier
  Version…** (a version is kept every ten minutes while a project
  changes). A project can be open in one window at a time.
- The Layers list's top entry is the project, named after it (rename it
  to rename the project); everything else is inside it. **Add
  Collection** is now **Add Folder**, also on the right-click menu.
- The project's `data` folder follows the list's folders: renaming a
  folder, or moving it or a layer to another folder, renames or moves its
  data too. A folder's **Save as Project…** makes a new project of it.
- KML and KMZ files opened in a project are copied into it (a folder
  of their own in `data`, the KMZ unpacked) and edited there; the file
  you opened never changes. There is no **Edit This Document** any more:
  just change a document. **Save KML Document** and **Save KML Document
  As…** are now **Export KML or KMZ…**. Removing a document's entry
  moves its folder to the project's trash.
- Imagery, elevation, satellite, ADS-B and AIS files added to a project
  are copied into it or linked where they are, as you choose (copied
  in the background; larger than 1 GB, Link is suggested). **Open KML or
  KMZ…**, **Add Imagery File…** and **Add Elevation File…** are now
  **Import…**. Data in the project is saved relative to its folder.
- A KML file's entry has a pin and a grey **KML** after its name. Nothing
  else can go inside a KML file: with one of its entries selected, new
  layers, folders, KML files, satellites, ships and aircraft go just
  above it.

## [0.0.9] – 2026-12-04

### Added

- Imagery and terrain layers have **Properties…** in their right-click
  menu in the layer list: their name (and an imagery layer's opacity),
  and where their tiles come from (the service, its address, layers and
  format, a terrain service's encoding and height reference, the file or
  pack, the credit, and any problem).

### Fixed

- With the terrain on and the view tilted towards the horizon, zooming
  out fast no longer opens gaps to the background at tile edges and in
  the distance: heights for the tiles coming into view are fetched first,
  and the edges between tiles hang down far enough to cover the steps.
- Changing between the globe and the map no longer draws a second copy of
  the shoreline, land and imagery beside the Earth during the change.
- The clock's buttons in the status bar (step back, play or pause, step
  forward) are drawn in the theme's text colour, so they can be seen in
  dark mode.
- Moving, turning or resizing a KML ground overlay, or undoing it, no
  longer resets its opacity to fully opaque.

## [0.0.8] – 2026-12-03

### Added

- Escape while dragging a KML point or ground overlay handle cancels the
  drag, leaving everything where it was.
- More services in the catalogues. XYZ: the National Library of
  Scotland's historical maps, three of the world (1790, 1881 and 1920)
  and twenty of Britain and Ireland (Ordnance Survey and Bartholomew
  maps from 1789 to 1975, post-war air photographs, the Geological
  Survey's one-inch maps) and Ordnance Survey open data. WMTS: the World
  Navigation Charts (through Esri) and the British Geological Survey's
  1:50,000 geology of Great Britain.
- A ground overlay's picture can be in another projection: KML → Add
  Ground Overlay… asks which (Web Mercator, as web maps and their
  screenshots are, by default; longitude and latitude; or any EPSG code,
  such as 27700 for Britain's national grid), and it is drawn in it
  between its corners, so large pictures line up all the way across.
  Saving bakes a copy in longitude and latitude, so other programs draw it
  in the same place.
- File → Save Image… saves the globe or map as it is shown now (with its
  labels, scale bar and credits, without the navigation controls) to a PNG
  file at the screen's full resolution.
- A Day and Night layer (Add Layer → Day and Night) darkens the night
  side of the Earth on the globe and the map, from sunset through twilight
  to full night where the Sun is 12° below the horizon. It follows the
  program's clock, and its Properties set how dark the night side is (60 %
  by default).
- Space and C move the view straight up and down, looking the same way,
  and two new navigation controls under the tilt arc, Move up and Move
  down, do the same (a click doubles or halves the height; held, they
  keep going). Looking straight down this is the same as zooming; tilted,
  the view slides ahead as you rise, keeping the ground below you.
- Satellite, ship and aircraft layers have a text size in their
  Properties, beside the marker size, for the names and labels drawn by
  their markers (50 % to 400 % of the program's normal text).

### Changed

- Shift and Ctrl while dragging a KML ground overlay's handles need no
  longer be held: pressed at any time during the drag, resizing about the
  middle (Shift) or turning (Ctrl) lasts until the mouse button is let
  go, so letting go of the key first no longer switches back.

### Fixed

- Moving back over imagery (tilted, say), tiles no longer flick to a much
  coarser image for a moment where the detail steps down a level: the
  finer tiles stay until the coarser tile's own image is here, and that
  image is fetched even while the camera is moving.
- In the 3D view an aircraft's wings now stay level as the view turns
  around it; they no longer tilt towards the viewer when it is seen from
  low down at the side.
- Labels on the globe and map (aircraft, ships, satellites and KML
  places) are drawn whole and smooth: thin strokes of their letters no
  longer lose pixels, which made them hard to read. They are also quicker
  to draw.
- On a tilted map with the terrain on, the ground near the bottom of the
  view is no longer missing, which showed the background as if looking
  under the terrain (as on the globe before 0.0.7).

## [0.0.7] – 2026-11-30

### Added

- WMS layers offered only in another coordinate system with an EPSG code,
  such as the British National Grid (EPSG:27700), UTM or LAEA Europe, can
  now be added: Terra Soar asks for images in that system and reshapes
  them to fit, over the area the system is made for. Servers that also
  offer latitude and longitude or Web Mercator are asked for those, as
  before.
- A KML ground overlay being edited has a cross in its middle: dragging it
  moves the whole picture without changing its size.
- A KML ground overlay being edited has a T in the middle of each side:
  dragging one moves that side only, making the picture wider or taller
  without changing the other way (the corners still stretch both).
- A rotated KML ground overlay's handles now sit on the picture as it is
  drawn, and dragging a corner or side resizes it along its own turned
  sides, keeping its rotation and the opposite corner or side in place.
- Holding Shift while dragging a KML ground overlay's corner or side
  resizes it about its middle, which stays put: the opposite corner or
  side moves the same amount the other way.
- Holding Ctrl while dragging a KML ground overlay's corner turns the
  picture about its middle, keeping its size; the picture and its handles
  turn as you drag.
- Right-clicking a KML element on the globe or map opens a menu with its
  Properties….

### Changed

- Hillshade on the map (View → Hillshade on the Map) is now off by
  default. Projects that didn't switch it explicitly open with it off.
- Dragging a corner of a KML ground overlay now moves the two corners
  beside it as you go, and the picture stretches to the new shape while
  you drag, so you can see the result before letting go.
- Clicking a KML element on the globe or map (left or right) selects its
  entry in the Layers panel, opening its folders and scrolling to it.

### Fixed

- A KML file's opacity in the Layers panel, and its folders' and
  entries', now fade its icons, labels, stalks, shapes above the ground
  and screen overlays too, not only its lines, areas and ground overlays;
  a ground overlay being reshaped is previewed at its opacity.
- The camera can no longer end up below the ground with the terrain on,
  exaggerated or not. It now rises clear when the terrain's heights load
  (or sharpen) under it after it has stopped, and close to the ground the
  ground near it is no longer cut away, which looked like seeing it from
  underneath.
- The Placemark window shown on clicking a KML element is readable in dark
  mode: without a BalloonStyle it follows the program's colours instead of
  putting light text on a white background, and a BalloonStyle's text
  colour is now used. Likewise the colour buttons in a KML element's
  Properties write their colour name in black or white to stand out on
  the colour itself, and error messages in the Add WMS, WMTS, WFS and
  XYZ dialogs are a lighter red, and the Satellite information window's
  warning about old orbit data a lighter orange, in dark mode.
- Zoomed in past the deepest tiles a web map server has, or where it
  answers with errors, Terra Soar now shows the most detailed tiles it
  could get, enlarged, instead of nothing, whatever deepest level the
  layer's settings give. This covers "not found", other error codes,
  answers that aren't images and network failures; failed tiles are still
  asked for again later. Such errors no longer put an error icon on the
  layer when a less detailed picture of the place is shown instead; an
  error with nothing to show still does.

## [0.0.6] – 2026-11-29

### Added

- Properties… on the Graticule, Shoreline and Land layers (right-click in
  the Layers panel): their line colour and width, or fill colour, with
  Restore Defaults. Projects keep the colours.

### Changed

- The navigation controls over the globe and map are about 70% of their
  former size (at least 6.3 mm across, growing with a larger font).
- The navigation controls' turn arrows have heads that follow the line's
  direction, and the pan arrows sit a little towards where they point.
- In the 3D view an aircraft is drawn as if flying along its trail: its
  nose follows its path up or down as well as its heading, its wings are
  level, and a tilted view sees it in perspective.
- A collection's tick box in the Layers panel now follows what is in it:
  ticking or unticking it switches everything inside on or off, and when
  some of it is on and some off it shows a dash, which turns it all on
  when clicked. Projects saved before open as they were drawn.
- KML and KMZ files in the Layers panel list every place, however many a
  folder has: a folder of more than 500 is no longer one Places entry.
  (A folder the file asks to show as one item still is.)

### Fixed

- Turning the view while tilted towards the horizon, a detailed area of
  XYZ, WMTS or WMS imagery now and then went back to a blurrier picture
  until it was downloaded again; the detail now stays. Vector layers
  (shorelines, packs' maps, KML) keep their detail in the same way.
- Switching a whole large KML file on or off in the Layers panel took
  about 20 seconds for 90,000 places; it now takes about a second.
- In the 3D view with terrain on, the graticule (and the globe's colour
  under transparent imagery) wasn't drawn: it now lies on the ground.
- Opening a very large KML or KMZ file (tens of thousands of placemarks
  in many folders) no longer locks up the program: a file of 90,000
  placemarks opens in seconds. Switching such a file on no longer makes
  the program quit, and it then draws smoothly: the entries of a file
  are drawn together, and all vector layers share one set of worker
  threads. A switched-off file is no longer read again from disk
  whenever the view moves.

## [0.0.5] – 2026-11-28

### Added

- New data packs with layers of their own: Natural Earth's map layers
  (rivers, lakes, places, roads, railways, airports, ports, time zones,
  state borders, peaks), its relief, hypsometric and shaded relief maps,
  Black Marble (the Earth at night, 2012 and 2016), WDBII borders and
  rivers, OurAirports' airports, runways and navigation aids, and place
  names.
- Esri's basemaps in the XYZ catalogue (Online Sources → Add XYZ Tile
  Layer…): World Imagery, World Physical Map, World Shaded Relief, World
  Street Map, World Terrain Base and World Topo Map. Esri's terms of use
  apply; no offline regions of them.
- A toolbar under the menus: 2D Map and Reset View, the KML drawing
  tools, and Quick Maps, a menu that adds OpenStreetMap, OpenTopoMap,
  Google Maps (road map, satellite, hybrid) and Esri's World Imagery,
  Street Map and Topo Map at once, without a dialog.

### Changed

- KML and KMZ files in the Layers panel: each place, path and area is
  an entry of its own, named as in the file (or Placemark, Path or
  Polygon), instead of one Places entry per folder; a folder of more than
  500 still has one Places entry. Right-click an entry and choose
  Properties… to see and change it: a file opened as it is switches to
  editing when something changes. Choosing an entry selects the element.
  A Region on a single placemark now applies to its entry, and a radio
  folder's choices are its placemarks.
- File menu items and their dialogs say what they are: Add Web Map
  Service (WMS) Layer…, Add Web Map Tile Service (WMTS) Layer…, Add Web
  Feature Service (WFS) Layer…, Import Aircraft ADS-B Data…, Connect to
  Aircraft ADS-B Receiver…, Import Maritime AIS Data… and Add Maritime AIS
  Source…. Their keyboard shortcuts are unchanged. The Layers panel's
  Add Layer menu names the web services in the same way.
- The menus are File, View, Tools, Local Sources, Online Sources, Tracks,
  KML and Help. Imagery and elevation files are added from Local Sources;
  WMS, WMTS, WFS and XYZ layers and web terrain from Online Sources;
  aircraft, ships and satellites from Tracks; and the elevation profile is
  under Tools. Open KML or KMZ… is under Local Sources, and the Clock
  and What Is Here on Click under Tools.

### Fixed

- Features of a data pack that appear only when zoomed in further than
  their stored detail were never drawn: VMAP0's airports and contour
  lines now show.
- On some graphics cards (NVIDIA's among them), Web Mercator imagery
  (XYZ layers such as Google Maps, and WMTS) zoomed in past about level
  17 was drawn in distorted horizontal strips, and the finer levels never
  looked sharper. The maps in the Mercator, Miller and Gall projections
  were out in the same way.
- The 2D map vanished when turned or tilted while zoomed out further than
  about 10,000 km (as Rotated Mercator's whole map is), in every
  projection.

## [0.0.4] – 2026-11-22

### Changed

- On the globe the view tilts up to 180°: past 85° you stay where you
  are and look up, through the horizon to straight up at the sky (the
  flat map still tilts to 70°). Keys, dragging and the tilt arc all go
  that far.
- Map tiles, terrain heights and vector tiles load from the middle of
  the view outwards, instead of in an order that could start at an edge
  of the screen.
- Fewer map tiles are downloaded: none for a layer hidden under an
  opaque layer or set fully transparent, no rough preview where a finer
  image already shows, and, while the view moves fast, only rough
  previews until it slows down.
- A tile that leaves the view while it is arriving finishes downloading
  and is kept in the cache, instead of being cut off: the connection to
  the server stays open for the next tile.
- Layers from different servers load side by side: up to 6 requests to
  each server and 16 in all, instead of 6 in all.
- Map, terrain and WFS tiles use HTTP/2 where the server offers it, so
  one connection carries many tiles at once. Data pack downloads keep to
  HTTP/1.1.
- WMS layers ask for four tiles at a time (one image twice the size, cut
  in four), for a quarter of the requests to the server.

### Fixed

- Windows: `--software-gl` makes the bundled software renderer use
  llvmpipe, as tested. Without that, on a machine with a graphics card it
  could pick a hardware driver instead, and the program could close at
  start without a message.

## [0.0.3] – 2026-11-22

### Added

- Google Maps (road map, satellite and hybrid) in the XYZ catalogue
  (Add Layer → XYZ Tile Layer). They use Google's own tile server, not a
  published service: check Google's terms before use. No offline
  regions of them.
- NGA's Vector Map Level 0 (VMAP0, 1:1,000,000) as data packs, in File →
  Data Packs: international boundaries (disputed ones drawn differently),
  hydrography (rivers, lakes, coastlines, canals), transportation (roads
  by class, railways, ferries, airports with their names), population
  (built-up areas, settlements named on the view), elevation (contours,
  spot heights, depth contours), vegetation, and ice, ground, industry
  and utilities. Hydrography, elevation and vegetation come as four
  regional packs each, read together. First-order administrative
  boundaries and areas, which ESRI owns and licenses for non-commercial
  use only, are a pack of their own. An installed pack's layers are in
  Add Layer → Data Packs (one by one, or All Layers as a collection), with
  default styles and each class shown from its own zoom level; What Is
  Here shows a feature's class and attributes in plain words.
- Navigation controls on the view (View → Navigation Controls, shown by
  default; View → Navigation Controls Corner): a compass to turn the view
  and back to north up, arrows to move it (faster the longer they are
  held), Home, zoom buttons and a height slider, and tilt buttons and an
  arc. They work by mouse, touch and keyboard (Tab into them), name their
  keys in tooltips, are at least 9 mm across, grow with the system font,
  stay readable on any background (3:1 contrast), and follow the system's
  high-contrast setting. Terra Soar remembers whether they are shown and
  where.
- The flat map can be turned and tilted (right drag, Q / E and R / F, or
  the controls), up to 70°: towards its horizon detail falls off with
  distance, the map fades into a haze with a sky beyond, and with
  terrain on the mountains stand up in relief. It still starts north up
  and straight down; N and Reset View go back.
- Ships from AIS (File → Import AIS Data…, and dragging a file onto the
  window): NMEA logs (`!AIVDM`/`!AIVDO`, with tag-block, prefixed or no
  times) and CSV (NOAA MarineCadastre's columns recognised, others
  chosen), decoded by Terra Soar's own AIS decoder (Class A and B
  positions and static data, base stations, SAR aircraft, aids to
  navigation, long-range reports). Ships are drawn turned to their
  heading (or course) and coloured by type, moored and anchored ships
  differently, hulls to scale when close in, with names (and speeds and
  destinations), course vectors and trails: off, a time span before the
  clock, or all the data, coloured by type, the layer's colour or speed.
  Recordings play on the clock; ships stay drawn for a time that depends
  on their class and speed. A list to find, show, hide and give ships
  their own trails; details on click; following a ship; filters by name
  or MMSI, type, status, speed and area; tracks exported as KML, GPX or
  CSV.
- Live ships (File → Add AIS Source…): from a receiver (AIS-catcher,
  rtl-ais, a ship's AIS) over TCP or UDP, recorded for replay if wanted,
  or from open feeds: Fintraffic's Digitraffic (CC BY 4.0, credited) and
  the Norwegian Coastal Administration's stream (NLOD).
- Aircraft from ADS-B (File → Import ADS-B Data…, and dragging a file
  onto the window): SBS, raw Mode S messages (AVR, timed), Beast,
  dump1090/readsb aircraft.json, tar1090 traces and CSV with chosen
  columns, decoded by Terra Soar's own Mode S/ADS-B decoder. Aircraft are
  drawn at their height above the globe, turned to their heading, with
  callsigns (and altitudes and speeds), optional lines to the ground, and
  trails: off, a time span before the clock, or all the data, coloured by
  aircraft, altitude (with a legend) or vertical rate, broken at gaps.
  Recordings play on the clock, with the time slider spanning them. A
  list to find, show, hide and give aircraft their own trails; details on
  click; following an aircraft; filters by callsign, address, altitude
  and area; tracks exported as KML, GPX or CSV.
- Live aircraft from a receiver (File → Connect to ADS-B Receiver…):
  dump1090 or readsb over SBS, raw AVR or Beast, or their aircraft.json,
  reconnecting when the receiver drops, and recording the session for
  replay.
- Satellites (File → Add Satellites…): CelesTrak's groups (kept for use
  offline), TLE and OMM files, or TLEs pasted in, shown where they are
  at the clock's time with their names, past tracks fading with age and
  dashed future tracks over chosen spans (in orbits or minutes, per layer
  or per satellite), optional ground tracks and footprints; on the maps as
  ground tracks. A list to show, hide and filter them; details and the
  next pass on click; old elements marked, with Refresh Elements.
  Positions come from Terra Soar's own SGP4/SDP4, checked against the
  reference test set. Whole constellations such as Starlink can be shown.
- A clock in the status bar (and View → Clock): real time at first
  (shown to the minute, so an idle program stays idle; to the second when
  paused or at another speed), play and pause, faster and slower
  (backwards too), steps, and jumping to a date and time. Projects keep
  it.
- KML and KMZ (File → Open KML or KMZ…, dragging files onto the window,
  or Open With): folders as collections in the Layers panel, places with
  their icons and names, paths and areas in their styles and at their
  heights (with walls where the file asks), pictures on the ground and on
  the screen, places and tracks shown by the program's clock, network
  links (refreshed, and offline from the last copy), regions, and a
  balloon for each place with Fly There. Documents of your own (KML →
  New KML Document) and opened files can be edited: placemarks, paths,
  polygons and holes drawn on the view, properties, undo and redo, the
  clipboard; saved as KML or as a KMZ with its pictures, and kept in
  projects. The elevation profile and offline regions export as KML.
- File → Add XYZ Tile Layer…: web maps served as `{z}/{x}/{y}` tiles
  (OpenStreetMap, OpenTopoMap, USGS imagery, NASA GIBS, EMODnet), TMS row
  order and subdomains, from a catalogue or typed in; cached and kept
  offline like WMS layers where their terms allow it.
- A program clock and the time slider (View → Time Slider): WMS and WMTS
  layers with dates (daily satellite pictures, forecasts, radar) follow
  it, with back, forward and play; each layer can instead keep a time of
  its own (its Time menu in the Layers panel). Projects save the time.
- Blue Marble month by month: a data pack with NASA's picture for every
  month, so the seasons follow the clock.
- What Is Here: clicking the globe or the map lists what the WMS layers
  that can be asked, and WFS layers, have at that point (View → What Is
  Here on Click).
- File → Add WFS Layer…: points, lines and areas from web feature
  services (WFS 2.0, GeoJSON or GML) with their attributes, loaded for
  the area in view, cached and kept offline; features drawn in their own
  colours where the data or style rules give them.

- Three more projections for the flat map (View → Map Projection):
  Equidistant Cylindrical (Plate Carrée), Gall Stereographic and
  Gall–Peters (Gall Orthographic, equal-area).
- View → Map Projection → Projection Settings…: a projection's settings,
  such as Equidistant Cylindrical's standard parallel. Projects remember
  them.
- Transverse Mercator, Universal Transverse Mercator (any zone) and
  Cassini–Soldner, with their central meridian, scale factor or zone in
  Projection Settings. These maps end at the edge of the area they show
  (40° or 30° from the central meridian) instead of wrapping round.
- Robinson, Mollweide and Winkel Tripel world maps.
- The ARC zones of the Raster Product Format (CADRG charts, CIB imagery):
  each zone's band, pixel for pixel at the product's scale, following the
  view by default, and the polar zones.
- File → Add Imagery File…: a georeferenced image from your computer
  (GeoTIFF, JPEG 2000, …) as a layer, and RPF charts and imagery (CADRG,
  CIB) through their A.TOC.
- Azimuthal Equidistant (centred on any point, with polar presets),
  Gnomonic, and Polar Stereographic for the Arctic and Antarctic (as
  EPSG:3413 and EPSG:3031).
- Lambert Conformal Conic (one or two standard parallels; it starts as
  Europe's EPSG:3034) and the American Polyconic.
- Rotated Mercator (Oblique Mercator): Mercator about a centre line of
  your choice, set by its centre and azimuth or through two places, for
  long, narrow areas that don't run north–south. The map ends cleanly at
  the edge of the area it can show.
- The UK National Grid (Ordnance Survey, OSGB36) as a map projection,
  with the grid reference under the pointer in the status bar. Positions
  convert from WGS 84 to within a few metres, or about 10 cm with the
  OSTN15 transformation, which the updated "UK grids" data pack
  (formerly the OSGM15 geoid pack) now includes.

### Fixed

- The flat map chooses its detail by the larger of a tile's height and
  width, so maps whose tiles are wider than tall (Gall–Peters near the
  poles) aren't drawn too coarse.

## [0.0.2] – 2026-11-19

### Added

- WMTS layers: File → Add WMTS Layer… (or Add Layer → WMTS Layer… in the
  Layers panel) adds a layer from a Web Map Tile Service: national base
  maps, aerial photographs, NASA's satellite imagery and more, from a list
  of open services or any address (KVP or `WMTSCapabilities.xml`). Choose
  the style, image format, tile matrix set and dates or other dimensions;
  the service's terms and credit are shown before adding. Tile matrix sets
  in latitude/longitude, in Web Mercator and in national grids (any
  coordinate system with an EPSG code, such as the British National Grid)
  are drawn, on the globe, the maps and through the change between them.
  WMTS layers cache their tiles, work offline from saved tiles and can be
  kept as offline regions, like WMS layers.
- The user guide inside the program: Help → User Guide (F1) opens it in a
  window of its own, offline and matching the installed version, with the
  pages down the side, search across the pages, find in page, Back and
  Forward, and links to other documents opened on GitHub at this
  version's tag. F1 in the Add WMS Layer, Add Web Terrain, Offline
  Regions, New Offline Region, Data Packs and Elevation Profile windows
  opens the guide at their section, and the About window links to it.
- View → Attributions shows or hides the credits in the bottom-right
  corner of the view (shown by default), next to View → Scale Bar.

### Changed

- The About window shows the copyright notice under the version. The
  separate Help → About Qt entry is gone; Qt's licence is with the other
  third-party notices in the About window.

### Fixed

- Zooming, panning and tilting with an imagery layer such as a WMS layer
  no longer makes the detail drop to a coarse level and come back
  (flicker): what the view relies on is no longer evicted from the GPU.
- Close to the ground and looking towards the horizon (terrain off), the
  globe's plain blue no longer shows through the imagery in the distance.
- Changing between the globe and the map while zoomed in no longer makes
  the detail of the map flicker during the change: the tiles picked on
  the way are the ones actually in view, not thousands more.

## [0.0.1] – 2026-11-14

The first public build: everything below is new.

### The globe and the map

- A 3D globe on the WGS 84 ellipsoid, drawn with OpenGL 3.3, precise from
  space down to a metre above the ground (relative-to-eye rendering with
  split doubles).
- Mouse and keyboard navigation with inertia and smooth flights; double-click
  to fly in; Home flies back.
- A flat map in Mercator, Web Mercator or Miller Cylindrical, morphing
  smoothly to and from the globe with every layer intact, wrapping round
  east to west.
- The pointer's position and the eye height in the status bar; an optional
  scale bar; a debug overlay (F3).

### Layers

- A layer list with collections, opacity, ordering by drag and drop, and
  collections composited as one picture; projects saved as `.terrasoar`
  files.
- Built in, offline (the base pack, 63 MB): NASA Blue Marble, the GSHHG
  shoreline and land, a graticule, Natural Earth country outlines, the
  ETOPO 2022 global DEM and the EGM2008 and EGM96 geoids.
- WMS layers (1.3.0 and 1.1.1) from a catalogue of public services or any
  address, in the server's geographic or Web Mercator CRS, with credits
  shown on screen.

### Online and offline

- A disk cache for web tiles with HTTP revalidation; when a server can't be
  reached, saved tiles are shown and the layer says it is offline.
- Offline regions: keep an area of a WMS layer (a rectangle, a polygon,
  the current view or a country) on the computer, with a size estimate
  and pause/resume.
- Data packs, downloaded from inside the program: Blue Marble and the
  shoreline at full resolution, EGM2008 at 2.5′, OSGM15 for Great Britain.

### Terrain

- Terrain from the built-in DEM, off by default: draped imagery and
  shorelines, vertical exaggeration, crack-free tiles, picking and a camera
  that stays above the ground; it flattens on the map, where it is
  hillshaded instead.
- Your own DEM files (GeoTIFF/COG and anything GDAL reads, in any CRS),
  Terrarium and Terrain-RGB web tiles, and Cloud Optimized GeoTIFFs over
  HTTP; every visible elevation layer is used, the upper ones first.
- Heights converted between datums: EGM2008, EGM96, Ordnance Datum Newlyn
  (with the OSGM15 pack) and the ellipsoid; the height under the pointer
  above sea level or the ellipsoid.
- Elevation profiles along a line drawn on the globe, with CSV export.

### Program

- Windows 10+ installer and Linux AppImage, Flatpak bundle and source
  tarball, each with the base pack.
- An About window with the data in use, its sources, licences and credits,
  and the third-party notices.
- English text throughout, ready for translation (Qt Linguist).

[Unreleased]: https://github.com/marutan/terrasoar/compare/v0.0.10...HEAD
[0.0.10]: https://github.com/marutan/terrasoar/compare/v0.0.9...v0.0.10
[0.0.9]: https://github.com/marutan/terrasoar/compare/v0.0.8...v0.0.9
[0.0.8]: https://github.com/marutan/terrasoar/compare/v0.0.7...v0.0.8
[0.0.7]: https://github.com/marutan/terrasoar/compare/v0.0.6...v0.0.7
[0.0.6]: https://github.com/marutan/terrasoar/compare/v0.0.5...v0.0.6
[0.0.5]: https://github.com/marutan/terrasoar/compare/v0.0.4...v0.0.5
[0.0.4]: https://github.com/marutan/terrasoar/compare/v0.0.3...v0.0.4
[0.0.3]: https://github.com/marutan/terrasoar/compare/v0.0.2...v0.0.3
[0.0.2]: https://github.com/marutan/terrasoar/compare/v0.0.1...v0.0.2
[0.0.1]: https://github.com/marutan/terrasoar/releases/tag/v0.0.1
