# Layers and projects

The **Layers** list (on the left; View → Layers shows it again if closed)
holds everything the globe can show. Its top entry is the open project,
named after it; everything else is in it. Tick a layer to show it, untick
it to hide it. Drag layers to change their order: higher in the list is
drawn on top.

## Built-in layers

A new project starts with:

| Layer (top to bottom) | What |
| --- | --- |
| Graticule | Lines of latitude and longitude |
| Shoreline | Land outlines (GSHHG), with more detail as you zoom in |
| Blue Marble | NASA's picture of the Earth, July 2004 |
| Terrain | Relief from the built-in elevation data, off at first ([terrain](terrain.md)) |

**Add Layer** adds more: the built-in layers again (also Land, the
shoreline filled, Day and Night, and test patterns), a
[WMS layer](adding-wms-layers.md),
an [imagery file](#imagery-files), an
[elevation file or web terrain](terrain.md), or a solid colour (a tint
over what is below).

To change the colours of the Graticule, Shoreline or Land, right-click it
and choose **Properties…**: the Graticule and Shoreline have a line
colour and width, Land a fill colour (each with its transparency).
**Restore Defaults** puts back the built-in colours. A project keeps the
colours you chose.

## Day and night

**Add Layer → Day and Night** darkens the side of the Earth where it is
night, on the globe and on the map. It follows the program's clock (the
time at the bottom of the window): playing the clock, or moving its time,
moves the night across the Earth. The night starts at sunset, when the
Sun's top edge goes below the horizon, and deepens through twilight to
its full darkness where the Sun is 12° below the horizon (the end of
nautical twilight). The Sun's place is worked out to about a hundredth of
a degree, a kilometre or so on the ground.

Right-click the layer and choose **Properties…** to set the **night side
opacity**: 0 % leaves the night as bright as day, 100 % makes it black;
the default is 60 %. Like any vector layer it darkens what is below it in
the list, so put it above the imagery and lines it should cover (the
layer's own opacity, below the list, fades it further).

## Imagery files

**Local Sources → Import Imagery File…** (or **Imagery File…** under **Add
Layer**) adds a georeferenced image from your computer: a GeoTIFF, JPEG
2000 or another raster that says where on the Earth it is. For military
charts and imagery in the Raster Product Format (CADRG, CIB), choose the
disc's or folder's `A.TOC`: every chart it lists is shown, and the layer
is named after the disc or folder. To see such charts as they were made,
use View → Map Projection → **ARC Zones (RPF)** ([getting
around](getting-around.md)). Images are fitted to the globe's tiles, so
they are a little softer than the file, most of all near the poles.

### Copy or link

When you add a file to a project (imagery, elevation, satellites from a
file, ADS-B or AIS recordings), Terra Soar asks how it becomes part of
the project:

- **Copy it into the project** (the first choice for files up to 1 GB):
  the copy goes in the project's `data` folder, in the folder of the
  list's folder it is in, and the project keeps it whatever happens to
  the file. The layer shows the file at once; while it is being copied
  its entry says so, and when the copy is done the layer uses it.
  Removing the layer while it is copied stops the copy.
- **Link to it where it is** (the first choice for larger files):
  nothing is copied; the project reads the file where it is and never
  changes it, but needs it to stay there.

RPF charts (an `A.TOC` and its folders) are always linked. KML is always
copied ([KML](kml.md)).

Vector layers (shoreline, graticule) are always drawn above imagery, in
their order in the list.

## Folders

**Add Folder** (also on the right-click menu) makes a folder for layers,
at the top of the folder you selected, or above the entry you selected.
Ticking or unticking a folder does the same to everything in it. When
some of its layers are on and some off, its box shows a dash; clicking
the dash turns everything in it on. Its opacity fades all of its layers.
**Composite as group** draws a folder's layers together first and fades
the result as one picture, so overlapping layers don't show through each
other.

The project's `data` folder has the same folders as the list: data that
belongs to the project is kept in the folder of the folder it is in.
Renaming a folder, or moving it or a layer to another folder, renames or
moves its data too. If that can't be done (a file in use, say), the
change is undone and Terra Soar says why.

Right-click a folder and choose **Save as Project…** to make a new
project of what is in it, with its data and the current view; you stay
in this project.

A KML file's entry has a pin and a grey **KML** after its name. Nothing
else can go inside a KML file's entries: with one of them selected, new
layers and folders go just above the file's entry. Its own entries move
only within it.

## Opacity and removing

Select a layer or folder and set its **Opacity** with the slider.
For a KML file, or a folder or entry in it, this fades all it draws:
icons, labels, lines, areas, shapes above the ground and pictures.
**Remove** deletes the selected entry (not its data: a WMS layer's saved
tiles stay until you clear them). The project's own entry can't be
removed.

## Imagery and terrain layer properties

Right-click an imagery layer (a WMS, WMTS or XYZ service, an imagery
file, a pack's imagery such as Blue Marble, or a solid colour) and choose
**Properties…** to change its **name** and **opacity** in one place. The
dialog also shows where its tiles come from: the kind of service, its
address, layers and format, the file or the pack's dataset, whom to
credit, and what is wrong if the layer cannot be drawn. Those are there
to read and copy; to use another service or layer, add it again.

Terrain layers (the built-in Terrain, web terrain and elevation files)
have **Properties…** too: their name, and where their heights come from,
with a web service's encoding and zoom levels and what the heights are
measured from (sea level or the ellipsoid). Terrain has no opacity.

## Time

Some layers show a different picture for each time: daily satellite
images, forecasts, radar, or Blue Marble month by month once its pack is
installed. These follow the program's **clock**, which starts at the
current time.

When you add the first such layer, the **time slider** appears under the
view (**View → Time Slider** shows or hides it):

- Drag the **slider** to move through the times the layers have; the
  date next to it is the time shown. Each place on the slider is a time
  at least one layer has a picture for.
- **◀◀** and **▶▶** go to the previous and next time.
- **▶ Play** shows the times one after another, each for as long as the
  box beside it says (¼ s to 5 s), and stops at the last. Each time's
  tiles are fetched as it comes; times seen before come back from the
  saved tiles at once.

A layer shows the latest of its times not after the clock's, so layers
with daily and monthly pictures can be shown together. Right-click a layer
and use **Time** to have it follow the clock, follow only the clock's
month (for monthly pictures, in any year), or stay at one time of its own.

The clock's time is saved in projects.

## Projects

A project keeps the layer list (with each layer's settings, such as
opacity, exaggeration and hillshade), the view and the clock. A project
is a folder: it holds the project file (`<name>.terrasoar`) and a `data`
folder for the project's own data.

Terra Soar always works in a project, and **saves it as you go**: a
change to the layers is saved a moment after you make it, and the view
every few seconds while it moves and when you quit. There is no Save to
remember. The first time it starts, Terra Soar makes the project
**default** in the `TerraSoar` folder in your documents; after that it
starts in the project you used last.

- **File → New Project…** (Ctrl+N) asks for a name and where to put it,
  makes the project's folder there with the layers a new project starts
  with, and changes to it. A project can't be made inside another
  project's folder.
- **File → Open Project…** (Ctrl+O) changes to another project: choose
  its `.terrasoar` file.
- **File → Open Default Project** changes back to the default project
  (greyed out when you are in it).
- **File → Save Copy of Project As…** saves a copy of the project, with
  its data, as a new project; you stay in this one.
- Rename the project's entry at the top of the list to rename the
  project (its folder keeps its name). Its tick and opacity apply to
  everything.
- **File → Restore Earlier Version…** puts the project back as it was
  earlier. While a project changes, a version is kept every ten minutes
  (the last ten are kept); restoring keeps the version it replaces, so a
  restore can be undone the same way.

A project can be open in only one Terra Soar window at a time: opening it
in a second one says where it is open.

Projects saved by Terra Soar 0.0.9 and earlier (single `.terrasoar`
files) can't be opened: add their layers again in a new project.

Files a project links to are referred to by their path, so keep them
where they were, or open the project and add them again. Files copied
into the project move with it.

