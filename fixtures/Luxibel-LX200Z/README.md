# Luxibel LX200Z fixture profiles

These profiles are derived from the LX200Z DMX chart and the supplied
`Luxibel_LX200Z.d4` Avolites definition.

## Files

- `qlcplus/Luxibel-LX200Z.qxf` — one QLC+ definition with 15-, 17-, and
  24-channel modes.
- `dot2/Luxibel-LX200Z-dot2-modes.zip` — dot2/MA XML fixture types for all
  three modes. MA's fixture format represents each mode as a separate fixture
  type, so the ZIP contains three XML files.

## Import

### QLC+

Open the `.qxf` in QLC+'s Fixture Definition Editor, save it into the user
fixture library, then restart QLC+ and patch the mode matching the fixture's
menu setting.

### dot2

Import the XML for the fixture's selected DMX mode through the MA Fixture
Builder or dot2 fixture import workflow. Choose the 15, 17, or 24 DMX profile
that matches the mode selected on the head.

These are generated community profiles, not manufacturer-supplied files.
Please test pan/tilt, dimmer, shutter, RGBW, zoom, and reset functions with
fixtures safely positioned before using them in a show. The manual and D4
definition differ slightly in the 24-channel P/T-function range; the profile
uses the D4 mapping (`0–31` normal, `32–255` move-in-dark).
