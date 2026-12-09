# Third-party notices

The [MIT license](LICENSE) covers Coyt Barringer's original firmware, documentation, and hardware design contributions, including the original board and schematic design. The following materials retain their respective authors' licenses.

## Immanence generative artwork

MoonFingerRF created the Immanence sketches and runtime. The clock bundles 15 Processing sketches in `art/immanence/`. Their compiled form is `src/media/sketch_programs.inc`. The runtime under `lib/immanence-sketches/` is MIT-licensed by MoonFingerRF except for the components listed below.

- [Immanence gallery](https://immanencepure.xyz/)
- [Upstream source](https://github.com/MoonFingerRF/immanence-sketches)
- [MoonFingerRF's MIT copyright and permission notice](lib/immanence-sketches/LICENSE)
- [Upstream component notices and distribution guidance](lib/immanence-sketches/THIRD-PARTY.md)
- The Processing-derived noise and 3D renderer components identified in the upstream notices use the [GNU Lesser General Public License 2.1](lib/immanence-sketches/LICENSES/LGPL-2.1.txt).
- The Processing Sans Pro font data uses the [SIL Open Font License 1.1](lib/immanence-sketches/LICENSES/OFL-1.1-ProcessingSansPro.txt). Copyright 2010, 2012, 2014 Adobe Systems Incorporated.

## Libraries embedded in the hardware design

The EAGLE schematic and board embed component definitions from multiple libraries. Their descriptions retain the original notices. The `camdenConnectors` library identifies SparkFun Connectors as its source and specifies [Creative Commons Attribution-ShareAlike 4.0 International](https://creativecommons.org/licenses/by-sa/4.0/). The schematic also includes the microBuilder.eu EAGLE Footprint Library with its public-domain dedication and warranty disclaimer. Preserve those notices when redistributing the component definitions.
