# Lighting: day and night

The first part of the roadmap's Phase 14 sun lighting: the night side of
the Earth from the program's clock. The night-lights layer, shading the
terrain by the Sun and the atmosphere are still to come.

## The Sun's place

`ts::sunPosition()` (`core/include/ts/orbits/sun.h`) gives the Sun's
declination, the longitude it is overhead at, and the unit vector to it
from the Earth's centre in the ECEF axes the globe uses. It uses the
Astronomical Almanac's low-precision formulae:

1. Days from J2000.0, *n*; the mean longitude *L* = 280.460° + 0.9856474° *n*
   and mean anomaly *g* = 357.528° + 0.9856003° *n*.
2. The ecliptic longitude λ = *L* + 1.915° sin *g* + 0.020° sin 2*g*, and
   the obliquity ε = 23.439° − 0.0000004° *n*.
3. Right ascension and declination from λ and ε.
4. Turned into the Earth's frame by Greenwich mean sidereal time (IAU 1982,
   `greenwichSiderealRad()`, the one SGP4 uses): overhead at longitude
   α − GMST.

This is good to about 0.01° (a kilometre on the ground) between 1950 and
2050. UTC stands in for both UT1 and TT (under 70 s apart, a few
hundredths of a degree); the difference between the Earth's centre and a
point on its surface (the Sun's parallax, 0.002°) is left out.
`sunElevationDeg()` is the Sun's angle above the horizon at a point,
using the geodetic normal there.

`tst_orbits::sunPositions` checks it against the almanac: declination 0 at
the March 2024 equinox and ±23.44° at the 2024 solstices; the longitude it
is overhead at noon UTC on the equation of time's extremes (+16.4 min on
3 November, −14.2 min on 11 February); and the overhead point at the
equinox (135.4° E at 03:06 UTC).

## The night side

A **Day and Night** layer (`builtin:night`, source `{"kind": "night"}`,
style `{"nightOpacity": 0.6}`) is a vector layer, drawn in its order among
the vector layers like the graticule, so it darkens everything below it.
`vectorDrawsForStack()` makes it a `VectorLayerDraw` of kind `Night`
carrying `nightSideOpacity()`, and `GlobeRenderer` draws it in
`drawNight()`.

Each pixel gets black at the night side's opacity (times the layer's
opacity in the tree) times *tsNight*(*n*), where *n* is the surface normal
there and *s* = *n* · *sun* is the sine of the Sun's elevation:

    tsNight = 1 − smoothstep(sin(−12°), sin(−0.833°), s)

None while the Sun's upper limb is above the horizon (−0.833°: refraction
34′ and the semidiameter 16′, the almanac's sunrise and sunset); rising
through civil and nautical twilight; full from the end of nautical twilight
(−12°). The two sines come from `sunsetElevationDeg` and
`nightElevationDeg` (`nightDefinesGlsl()`), so the shaders and the tests
use the same numbers.

The "Night" uniform block (`nightBlockGlsl`) has the Graticule block's
layout, the colour and then the Sun's direction, and is bound at
`graticuleBinding`: `writeGraticuleUniforms()` writes the night layers'
blocks into the same buffer.

| Where | How |
| --- | --- |
| The globe, terrain off | Ray-cast, as the graticule: `traceSurface()` gives the ellipsoid's normal for each pixel; antialiased at the limb by its coverage |
| The map, the morph, the globe with terrain | `TileRenderer::drawNight()` on the tiles' own geometry: the normal from the fragment's longitude and latitude; over the tiles (`tsOverlayDepth()`, no depth write); fading into a tilted map's haze |

The tile pass leaves out the tiles' skirts (`tileMeshGridIndexCount()`,
the grid's indices come first): a skirt seen edge-on at the globe's limb
would otherwise darken a pixel twice, showing as dark specks in a ring.

## The clock

`MainWindow::updateSun()` gives `GlobeView::setSunDirection()` the Sun's
direction at the program clock's time, whenever the clock moves and when
the layers change. While a Day and Night layer is shown, the main window is
one of the clock's ticking clients, so the night moves while the clock
plays. The Earth turns 0.01° in 2.4 s, so the view keeps back a move of the
Sun smaller than that rather than draw a frame for it: a real-time clock
costs about one frame every 2.4 s, and none while no such layer is drawn.

## Tests

- `tst_globe::nightSide`: a grey globe with the Sun over 0° N 90° E, on the
  ray-cast globe, the map and the globe with terrain; at each sampled pixel
  the darkening matches *tsNight* at the longitude and latitude picked
  there (within 0.06), with full night, full day and twilight all sampled.
- `tst_mainwindow::dayAndNightLayer`: the layer is offered, has its own
  Properties, makes the clock tick, follows the clock's time to the Sun's
  direction, and takes a new opacity; the dialog's values.
