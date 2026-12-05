# Projects

A project is a folder. It holds the project file and the data the
project owns, so it can be moved, copied or backed up as a whole. Terra
Soar never writes to a file outside the open project. Data is imported:
KML is always copied in, and other data is copied in or linked (read
only).

`ts::ProjectStore` (`core/include/ts/project/projectstore.h`) owns the
open project folder. The project file's JSON is described in
[layer-model.md](layer-model.md#project-files).

## In the program

- The program always works in a project. At start-up it opens the one
  used last (the setting `projects/last`), else the default project,
  `default` in the projects folder, made the first time with the layers a
  new project starts with. If neither opens (both open in other
  programs), the window works without a project and says that nothing
  will be saved; **Save Copy of Project As** then saves what is shown as a
  new project, which becomes the open one. A project given on the command
  line is opened instead.
- **Autosave** (`ProjectAutosaver`, `app/src/projectautosaver.h`): a
  change to the layer tree (rows added, removed or moved, names, ticks,
  opacity; not a layer's status) is saved one second after the last one;
  a change of the view (camera, globe or map, projection, a clock started,
  stopped or set) within ten seconds. Opening a project is no change. No
  timer runs while nothing changes, so an idle program does nothing. The
  project is also saved, as it is, when the window closes and before
  changing to another project. A backup is taken after a save when one is
  due.
- File menu: New Project (Ctrl+N), Open Project (Ctrl+O), Open Default
  Project (greyed out in it), Save Copy of Project As (`copyProject()`,
  data hard-linked where it can be), Restore Earlier Version (the
  backups, newest first).
- The layer tree's top entry is the project's, named after it (renaming
  it renames the project, not its folder). The tree's folders are the
  data folder's: `ts::ProjectFolderSync` renames and moves the data on
  disk as folders are renamed and entries moved
  ([layer-model.md](layer-model.md#folders-on-disk)).
- **Importing data** (`MainWindow::askToCopy()`, `startDataCopy()`):
  a layer added from a local file (imagery, elevation, satellites,
  ADS-B, AIS) with a project open asks Copy or Link (`ImportModeDialog`;
  Link first above 1 GB; RPF `A.TOC` always linked). A copy runs on a
  thread (`ProjectStore::copyInto()`, the file and its sidecars) into
  the folder of the layer's tree folder; meanwhile the layer shows the
  file where it is, with the status `Busy` ("Being copied into the
  project: n %", polled every 250 ms only while copies run), then its
  source's `path` becomes the copy. Removing the layer cancels the copy
  (a copy finished all the same goes to the trash); closing or changing
  the project cancels and waits for copies.
- **Paths**: the program works with absolute paths; the project file
  gives data in the project relative to its folder
  (`ProjectStore::relativePaths()` on saving, `absolutePaths()` on
  opening), so a project can be moved or copied whole.
- A folder's **Save as Project…** (`copyFolderAsProject()`) makes a new
  project of what is in it: its folder on disk becomes the new project's
  `data` (hard-linked or copied), paths in it are changed to match,
  linked files are kept, and the view is the current one. The project
  stays open.

## The folder

```
Survey/
  Survey.terrasoar        the project file (format version 3)
  .lock                   held while the project is open
  .journal.json           only while a move is not yet recorded
  .backups/<time>/        snapshots: the project file and the data
  .trash/<time>           data taken out, with <time>.path saying from where
  data/                   the project's data, its folders those of the tree
    Drawn sites/doc.kml
    Survey/
      Roads/doc.kml
      Roads/files/…
      ortho.tif
      ortho.tif.aux.xml
      2023/ortho.tif
```

- The project folder and file get the project's name, made safe for
  every system (`ProjectStore::diskName()`): `< > : " / \ | ? *` and
  control characters become `_`, leading and trailing spaces and trailing
  dots go, a leading dot becomes `_`, Windows device names (`CON`,
  `COM1`…) get a `_`, and names are cut to 100 characters. The name shown
  in the program is kept as typed in the project file (`name`).
- Paths in the project file are relative to the project folder, with `/`
  (`data/Survey/ortho.tif`). Data is found by its relative path in a
  `path` member; a folder's own folder on disk in a `dir` member.
- A name already taken gets a number: `ortho (2).tif`, `Survey (2)`.
  Sidecars (`ortho.tif.aux.xml`, `ortho.tfw`) are renamed with their
  file. `ProjectStore::datasetFiles()` finds them with GDAL's file list.
- A project can't be made inside another one (searching up from the
  folder for a project file of version 3 or later), nor in a folder that
  exists and isn't empty.
- The default projects folder is `TerraSoar` in the user's documents
  folder. The environment variable `TS_PROJECTS_DIR` replaces it; the
  tests set it so that they never touch the real one.

## Safety

The project file is the truth: the files follow it.

- **Every write replaces a file, never changes it in place.** The project
  file and KML documents are written with `QSaveFile` (to a temporary
  file, then renamed over the old one). Copies are made as `<name>.part`
  and renamed when whole; a `.part` left by a crash is deleted when the
  project next opens. A crash leaves the old file or the new one, never a
  mix.
- **Moves are journalled.** When a folder of the tree is renamed or moved,
  or a layer moved to another folder, its data moves on disk too
  (`ProjectStore::move()`). The move is written to `.journal.json` first,
  then made, and the project file is saved with the new paths at once;
  saving clears the journal. If the program stops between the move and
  the save, opening the project finds the journal and, for each move that
  happened (the old path gone, the new one there), rewrites the paths in
  the project file. A move that didn't happen is forgotten.
- **One program at a time.** A `QLockFile` (`.lock`) is held while the
  project is open. Another program, or another window of this one, can't
  open the project; the message names the program, process and computer.
  A lock left by a program that has gone is taken over.

## Trash and backups

- Data taken out of the project (its layer removed) moves to `.trash`,
  with a `.path` file saying where it was. When the project opens, trash
  that neither the project file nor any backup refers to is deleted.
- A backup (`ProjectStore::backup()`) is taken at most every ten minutes
  while the project is being changed, and the ten newest are kept. It
  holds a copy of the project file and **hard links** to every data file,
  which take no space: since files are only ever replaced, a link keeps
  the file as it was. Where hard links can't be made (FAT file systems),
  KML documents are copied and other data, which never changes, is kept
  by the trash for as long as a backup refers to it.
- Restoring a backup (`ProjectStore::restoreBackup()`) first takes a
  backup of the present, so the restore itself can be undone. It puts
  back the KML documents as they were, links back any data file of the
  backup that has gone, takes back from the trash what the backup refers
  to and couldn't be linked, and writes the backup's project file. Data
  added since stays in the folder.
