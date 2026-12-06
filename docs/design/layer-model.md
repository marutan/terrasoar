# Layer model

What the user sees on the globe is described by a tree of layers and
collections. This page defines the tree's semantics, how it turns into
what is drawn, the JSON of layer definitions and project files, and the
rules about versions. Code: `core/include/ts/layers/`,
`core/include/ts/globe/layerstackdraws.h`, `app/src/layertreedock.h`.

## The tree

`ts::LayerTreeModel` is a `QAbstractItemModel` with one column. Each
entry is either

- a **layer**: a name, visibility, opacity, and a layer definition (what
  it draws, see below), or
- a **collection**: a name, opacity, "Composite as group", and any number
  of child entries (layers and collections, nested freely). Its
  visibility follows its children (below).

Every entry has exactly one parent and a unique id (a UUID, kept in
project files). **Row 0 is drawn on top**, as in the layer lists of GIS
applications: an entry covers the ones below it. The user interface calls
collections **folders**.

In the program the tree has one top entry, the **project entry**
(`setProjectRoot()`, `IsProjectRootRole`), named after the project and
holding everything else. It can't be dragged or removed, and nothing goes
beside it: what is added or moved to the top of the tree goes into it.
Renaming it renames the project (its `name`), not its folder. Its tick,
opacity and "Composite as group" are kept in the project's `root`.
`toJson()` and `fromJson()` are of what is in it.

### KML in the tree

The entry of a KML document is marked `KmlKind::Document`
(`setKmlDocument()`, `KmlKindRole`), and everything below it
`KmlKind::Feature`; an entry added inside KML later is a feature too. The
marks are saved (`"kml": "document"` or `"feature"`). The rules live in
the model (`canDropMimeData()`):

- what isn't KML can never go inside KML;
- a KML document's entry can go anywhere that isn't KML;
- an entry inside a document moves only within KML: within its
  document, or into another one, which the window does by changing the
  documents (`kmlTransferRequested()`, a copy with Ctrl; the only copy
  drag and drop allows).

New entries go where `insertionPoint()` says: at the top of a selected
folder, else above the selected entry, else at the top of the project;
for a KML entry, just above its document's entry, never inside it.
Layers the user adds, KML files opened and new documents, satellites,
ships and aircraft all use it. The dock draws a document's entry with a
pin and a greyed "KML" after its name (not part of the name).

### Folders on disk

A project's `data` folder mirrors the folders of the tree
([projects.md](projects.md)). A folder has its own folder on disk once
something with data is put in it (`DirRole`, `"dir"` in the project, the
path relative to the project folder: `data/Survey/Roads`); a KML
document's entry has its document's folder the same way.
`ts::ProjectFolderSync` keeps them in step: a folder renamed in the tree
is renamed on disk; an entry with data moved to another folder has its
data moved into that folder's folder on disk, made then if it has none
(a layer's file with the files that go with it, such as world files and
`.aux.xml`). Paths in the tree follow, and the project is saved at once,
which clears the journal. A move that fails on disk is undone in the tree
and the user is told why.

| Rule | Definition |
| --- | --- |
| Visibility | Only layers are switched on or off themselves. A collection's check box shows its children: ticked if all are, empty if none is, a dash (`Qt::PartiallyChecked`, drawn as a dash by the dock's style whatever the platform's) for a mixture. Each collection counts its ticked and unticked children, so this is cheap in a folder of 100,000. |
| Switching a collection | Ticking or unticking it does the same to everything below it; a dash clicked (the view sends `Checked`) turns everything on. Ticking a layer gives its collections a dash. |
| Adding and moving | An entry added into a collection that is all off is off too (what it hid stays hidden: a NetworkLink's document loaded into it, a layer added to it). A moved entry keeps its state. A collection emptied keeps the state it had. |
| Effective visibility | A layer is drawn when it is ticked (`EffectivelyVisibleRole`; for a collection, anything in it ticked). |
| Effective opacity | The product of the entry's and all its ancestors' opacities (`EffectiveOpacityRole`). |
| Collection opacity, default ("multiply") | A collection's opacity multiplies into its children. Costs nothing. |
| "Composite as group" | The collection's layers are drawn together into an offscreen image, which is then faded as one with the collection's opacity (and its ancestors'). Layers inside see only their own and their in-group ancestors' opacities. Costs a full-screen buffer and an extra pass. Only the outermost composite group composites; groups nested inside it multiply. |
| Software rendering | Software rasterisers don't composite: a group's opacity multiplies into its layers, and the option's tooltip says so. |
| Mixed types | Collections may hold imagery and vector layers together. All imagery is drawn first, in tree order; vector layers are drawn after it, in tree order, so a vector layer is never hidden by imagery whatever its position in the tree. |
| Sharing | Entries whose sources are equal share one provider (`ts::ProviderRegistry`, keyed by the source's canonical JSON), and through it one loader, decoded-image cache and set of GPU textures. A second entry for the same source costs almost nothing. |
| Blend modes | Alpha ("over", premultiplied) only. The compositing code keeps each layer's colour and alpha separate until the blend, so multiply or screen can be added per layer later. |

The view edits the model directly: check boxes set visibility (a
collection's for everything in it), drag and
drop moves entries (also between collections; a collection can't be
moved into itself), double click renames, and the dock's slider and
check box set opacity and "Composite as group". Every change emits
`layerStackChanged()`; the main window rebuilds what is drawn and the
globe view shows it in the next frame.

## From tree to pixels

`LayerTreeModel::layerStack()` flattens the visible tree, bottom to top:

```
LayerStack
├── imagery  [ {definition, alpha, group}, … ]   bottom → top
├── groups   [ {alpha}, … ]                       composite groups
└── vectors  [ {definition, alpha}, … ]           bottom → top, above all imagery
```

The members of one composite group are contiguous in `imagery`.
`ts::imageryDrawsForStack()` gets each entry's provider from the
registry, and `ts::TileRenderer` draws them on the tile quadtree
([tiling.md](tiling.md)):

- Each selected tile is drawn with up to **8 layers blended in the tile
  fragment shader**, bottom to top: `result = layer + result × (1 − α)`
  in premultiplied colour, each layer at its alpha. More layers draw the
  tile again over itself (depth test "less or equal"), 8 at a time.
- A layer whose image for a tile hasn't loaded uses the **nearest loaded
  ancestor's** image, through a texture transform, so a new or reordered
  layer shows at once, blurred, and sharpens as its tiles arrive. A tile
  the provider has no image for stays transparent.
- A **composite group** ends the main pass, draws its layers into an
  offscreen target (cleared to transparent, with its own depth), resumes
  the main pass and draws that image over the scene at the group's
  opacity.

Tests: `tests/layers` (model, stack, JSON, projects, sharing) and the
golden images `two-layers-50`, `group-composite` and `group-multiply`
in `tests/globe`.

## Layer definitions

A layer definition says what a layer shows. The same JSON is used in
project files, the built-in list, and (Phase 5) server catalogues:

```json
{
  "id": "builtin:checkerboard",
  "origin": "builtin",
  "type": "imagery",
  "name": "Checkerboard",
  "source": { "kind": "checkerboard", "tileSize": 256 }
}
```

| Member | Values |
| --- | --- |
| `id` | Unique within its origin: `builtin:…`, `catalogue:<server>:…`, `user:…` |
| `origin` | `builtin` (shipped), `catalogue` (from a server's or pack's catalogue), `user` (added by the user) |
| `type` | `imagery`, `vector` (Phase 3), `elevation` (Phase 7: the terrain, see [terrain.md](terrain.md)) |
| `name` | Default name; built-in names are translated |
| `source` | Provider parameters; `kind` selects the provider. Now: `checkerboard` (`tileSize`, `maximumLevel`), `solid` (`color` as `#aarrggbb`, `tileSize`, `maximumLevel`), `basepack` (`dataset`: a dataset of the base pack, imagery, features or elevation, or of an installed pack (VMAP0's); for a pack's features also `tables` and `styleRules`, see [packs.md](packs.md#pack-layers)), `file` (imagery: `path` of a raster GDAL reads, an RPF `A.TOC` included, see [rpf.md](rpf.md); elevation: `path` of a DEM GDAL reads, `/vsicurl/<address>` for one on a web server, `verticalDatum` `egm2008`, `egm96` or `ellipsoid`, optional `attribution`; see [terrain.md](terrain.md)), `web` (elevation: web terrain tiles, `url` with `{z}/{x}/{y}`, `encoding` `terrarium` or `terrain-rgb`, `maximumZoom`, `tileSize`, `verticalDatum`, `attribution`), `graticule` (generated lines), `wms`, `wmts` and `xyz` (web map services: [wms.md](wms.md), [wmts.md](wmts.md), [xyz.md](xyz.md)), `wfs` (vector: [wfs.md](wfs.md)). Imagery sources with times keep `"time"` ([wms.md](wms.md#time)) |
| `style` | Optional. Vector layers: `fill` and `outline` as `#rrggbbaa` (alpha last) and `outlineWidthPx` (see [vector-rendering.md](vector-rendering.md)). Elevation layers: `exaggeration` (1; 0.1–20) |

A layer in the tree keeps a copy of its definition, so a project file is
self-contained.

## Project files

A project is a folder holding its project file (`<name>.terrasoar`) and
the data it owns; [projects.md](projects.md) describes the folder. The
project file is an indented JSON document:

```json
{
  "format": "terrasoar-project",
  "version": 3,
  "name": "Survey",
  "root": { "opacity": 0.8 },
  "camera": { "targetLatDeg": 48, "targetLonDeg": 10, "rangeM": 2500000,
              "headingDeg": 10, "tiltDeg": 35 },
  "view": { "mode": "globe", "projection": "mercator" },
  "layers": [
    { "kind": "collection", "id": "…", "name": "Overlays",
      "visible": true, "opacity": 0.75, "compositeAsGroup": true,
      "dir": "data/Overlays",
      "children": [ { "kind": "layer", "id": "…", "name": "…",
                      "visible": true, "opacity": 1,
                      "definition": { … } } ] },
    { "kind": "layer", … }
  ]
}
```

- `layers` lists the entries in the project entry, top to bottom, like
  the tree; `root` holds the project entry's own `visible`, `opacity` and
  `compositeAsGroup` when they aren't the defaults.
- `dir` is an entry's own folder on disk (folders and KML documents);
  `kml` marks KML entries (`"document"`, `"feature"`).
- A collection's `visible` is false only when everything in it is off. A
  project written before a collection's box followed its children may
  have a collection off with layers on inside it: they are read as off,
  as they were drawn.
- A WMS layer's `definition.source` is `{"kind": "wms", "url": …,
  "version": …, "layers": […], "styles": […], "format": …,
  "transparent": …, "crs": …, "tileSize": …, "maximumLevel": …,
  "bounds": [w, s, e, n], "title": …, "attribution": …}`
  ([wms.md](wms.md)); its `origin` is `"catalogue"`. Everything needed to
  draw it is there: opening a project asks the server for nothing but
  tiles.
- A WMTS layer's `definition.source` is `{"kind": "wmts", "url": … or
  "template": …, "layer": …, "style": …, "format": …, "tileMatrixSet": …,
  "crs": …, "matrices": [{"id", "pixelSize", "x", "y", "tileWidth",
  "tileHeight", "matrixWidth", "matrixHeight", "minRow", "maxRow",
  "minColumn", "maxColumn"}, …], "dimensions": [[id, value], …],
  "tileSize": …, "maximumLevel": …, "bounds": […], "title": …,
  "attribution": …}` ([wmts.md](wmts.md)). The tile matrices are kept in
  the project, so it too asks the server for nothing but tiles.
- KML documents in the tree are listed in `kml` (only when there are
  any): `[{"node": <id of the document's entry in layers>, "path":
  "data/…/doc.kml", "editable": true|false}, …]`, the path relative to
  the project folder (KML is copied into the project). Only a window
  with no project open writes absolute paths or `"text"` (the KML
  itself). Their entries in `layers` keep the document's name,
  visibility, place and folder (`dir`); what is inside is made again
  from the file or text when the
  project opens ([kml.md](kml.md#projects)). Layer sources of KML are
  `kml` and `kmloverlay` ([kml.md](kml.md)).
- `view.mode` is `"globe"` or `"map"`; `view.projection` is the flat
  map's projection by its identifier ([projections.md](projections.md)),
  kept also while the globe is shown. A projection this build doesn't
  know leaves the current one.
- Writing is deterministic (sorted keys): save → load → save gives the
  same bytes. Saving goes through `QSaveFile`, so a failed save never
  leaves a half-written file.
- A file that isn't a project, or is damaged, is refused with a message;
  the open project stays as it was.

### Versions

- `version` is the format version, `ts::projectFormatVersion` (3).
  Version 2 added `view`. Version 3 made a project a folder that owns its
  data, with `name` and `root` (the project entry's own `visible`,
  `opacity` and `compositeAsGroup`) and paths relative to the folder.
- A file of a **newer** version is refused ("saved by a newer version of
  the program"), never half-read.
- Files of versions 1 and 2 (single files naming data anywhere by its
  absolute path, saved by Terra Soar 0.0.9 and earlier) are refused: "This
  project was made by Terra Soar 0.0.9 or earlier and can no longer be
  opened." `tests/layers` and `tests/project` check this with the
  fixtures `v1-basic.terrasoar` and `v2-map.terrasoar`; `v3-map/` is the
  current format.
- Optional members may be added without a new version as long as older
  files load with the right defaults.
