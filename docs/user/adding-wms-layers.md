# Adding WMS layers

A Web Map Service (WMS) is a server that draws maps on request: satellite
images, street maps, weather, ocean depths, geology and much more.
Thousands of agencies and projects run one. Terra Soar shows a WMS layer
like any other: on the globe and the flat maps, blended with your other
layers at the opacity you choose, and saved with your project.

## Adding a layer

1. Choose **Online Sources → Add Web Map Service (WMS) Layer…**, or **Add
   Layer → Web Map Service (WMS) Layer…** at the bottom of the Layers
   panel.
2. In **Service**, pick one of the listed services, or type the address of
   any WMS server, for example `https://ows.terrestris.de/osm/service`.
   The address the server's documentation gives for "GetCapabilities"
   works too.
3. Press **Connect**. The server's layers appear in a tree; groups open to
   show the layers inside them.
4. Choose a layer. Below the list you can pick its **Style**, if the
   server offers more than one, and the image **Format**. Terra Soar
   suggests PNG for layers drawn over others (it keeps the background
   clear) and JPEG for layers that cover everything (smaller and faster).
5. If the layer changes with time (daily satellite pictures, forecasts,
   radar), a **Time** choice appears: **Follow the program's clock**
   (the time slider, see [Time](layers.md#time)), **The clock's month,
   any year** for monthly pictures, or **Always this time** with the
   time chosen from the list.
6. Read the lines under the list: which coordinate system will be used,
   who to credit, and the server's own terms. Then press **Add**.

The layer goes to the top of the Layers panel (or into the collection you
had selected). Move it, hide it or change its opacity like any layer.

## What is here

Many WMS layers can tell you about the place you click: the name of a
road, the depth of the sea, the reading of a weather station. Click the
globe or the map (without dragging) on such a layer, and the **What Is
Here** window lists, for each visible layer that can be asked, topmost
first, what the server has at that point: each feature with its
attributes, or the server's text. "Nothing here" means the server found
nothing at that point.

- Only layers the server marks as queryable are asked; others (and WMTS,
  XYZ and built-in layers) aren't listed.
- A layer with times is asked about the time it shows.
- Pictures and links in a server's answer are not loaded or followed;
  only its text is shown.
- **Tools → What Is Here on Click** turns it off, so clicks only move the
  view.
- Layers added with a version of Terra Soar before 0.0.3 don't know how
  to be asked; add them again.

## The listed services

The list in the dialog comes with Terra Soar and is updated online, so
new services can appear without installing a new version. It contains
services that charge no fees and allow general use; check each one's
terms (the link under its description) before using its maps in your own
work.

| Service | What it shows |
| --- | --- |
| NASA GIBS | Satellite images of the whole Earth, daily and historical |
| OpenStreetMap (terrestris) | A street map of the world |
| GEBCO | Ocean depths and land heights. Not for navigation |
| USGS The National Map | Topographic maps of the United States |
| NOAA nowCOAST | Weather, ocean and coastal observations and forecasts, mostly for the United States |

## Credits

Most services ask to be credited. While a WMS layer is on screen its
credit is shown in the bottom-right corner of the view, as for the
built-in layers. If you publish a picture made with a WMS layer, keep the
credit in it.

## Saved tiles and working offline

Every tile Terra Soar downloads is kept on your computer (up to 256 MB per
layer; the least recently used go first). Places you have looked at come
back at once next time, without asking the server, for as long as the
server says its maps stay valid (a week when it doesn't say).

When a server can't be reached, for example without an internet
connection, Terra Soar shows the tiles it has saved, even old ones, and
coarser tiles where it has no fine ones. The layer gets a **warning icon**
in the Layers panel; hold the pointer over it to see which server can't be
reached. When the server is back, the next time you move the view the
layer catches up and the icon goes.

If a server answers with an error (for example because a layer was
withdrawn), the layer gets an **error icon** with the server's message,
and the message also appears in the status bar. Where a less detailed
picture of the same place has already come (a server with nothing past
some zoom level, say), Terra Soar shows that one enlarged instead and
doesn't flag the layer.

The saved tiles are in your cache folder: on Linux
`~/.cache/Terra Soar/terrasoar/wms`, on Windows
`%LOCALAPPDATA%\Terra Soar\terrasoar\cache\wms`. You can delete that
folder at any time; it fills up again as you browse (but it also holds
your offline regions).

To keep an area for certain, whatever else you look at, download it as an
offline region: see [Using Terra Soar offline](offline-use.md).

## Things to know

- **Coordinate systems.** Terra Soar asks for maps in plain latitude and
  longitude (EPSG:4326 or CRS:84). If a server only draws Web Mercator
  (EPSG:3857, the system of web maps), Terra Soar asks for that and
  reshapes the images to fit; the dialog says so. Such layers have no
  data within about 5° of the poles, which Web Mercator can't show. A
  layer offered only in another system with an EPSG code, such as the
  British National Grid (EPSG:27700), UTM or LAEA Europe, is asked for in
  that system and reshaped to fit; the dialog names the system. Such a
  layer is drawn only over the area its system is made for (Great Britain
  for the British National Grid).
- **Old servers.** Terra Soar speaks WMS 1.3.0 and 1.1.1 and asks for
  1.3.0 first; if a server refuses, it asks again in 1.1.1.
- **Several layers of one server.** Add them one at a time; each gets its
  own opacity and place in the tree.
- **Proxies.** Terra Soar uses your system's proxy settings (on Linux the
  `http_proxy`, `https_proxy` and `no_proxy` environment variables).
- **Speed.** Each tile is a request to the server, at most six at once.
  Busy or distant servers make layers fill in slowly the first time;
  saved tiles are fast afterwards.
- **Projects.** A project remembers the server's address and your
  choices, not the server's list of layers; opening it on another
  computer draws the same layer without connecting first.
