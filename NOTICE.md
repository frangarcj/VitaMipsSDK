# Notices

VitaMipsSDK is released under the GNU General Public License version 3. See `LICENSE`.

It is a derivative work of [VitaMips](https://github.com/TheOfficialFloW/VitaMips) by
TheFloW, whose README also credits xerpi. That repository publishes no licence, so this
notice cannot grant rights over the parts derived from it. Permission from its authors
is needed before those parts are distributed under GPLv3.

Other material it contains or follows:

- PSPSDK samples and build files keep their [BSD licence](LICENSES/PSPSDK.txt) and copyright lines, including
  the PSPSDK 8x8 font.
- The separate packaging tool in `tools/pcbctool` includes Segher Boessenkool’s
  `bn.c`, `ec.c` and `ecdsa.h` under [GPL version 2](LICENSES/GPL-2.0.txt).
  See the individual source files for additional credits and terms.
- Some GE behaviour follows PPSSPP (GPLv2 or later), mostly as measurements cited in
  comments and `docs/ge.md`. `vitamips_ge_transfer_overlap_row` follows its algorithm
  closely.
