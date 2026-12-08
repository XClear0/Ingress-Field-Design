# Ingress-Field-Design

## How to compiler?

```bash
mkdir build
cd build
cmake ..
make
make install
```

FanField and its terminal interface use UTF-8 on Windows as well. Keep exported
Portal files in UTF-8; no GBK conversion is needed for these tools.

<!--
### Linux
```bash
mkdir build
cd build
cmake -DCMAKE_BUILD_TYPE=Release ..
make
make install
```

### Windows
```bash
(linux)
find ./src -type f -name "*.txt" -exec enca -L none -x GBK {} \;
find ./src -type f -name "*.cpp" -exec enca -L none -x GBK {} \;
(win)
mkdir buildwin
cd buildwin
cmake -DCMAKE_BUILD_TYPE=Release -G"MinGW Makefiles" ..
make
make install
(linux)
find ./src -type f -name "*.txt" -exec enca -L zh_CN -x UTF-8 {} \;
find ./src -type f -name "*.cpp" -exec enca -L zh_CN -x UTF-8 {} \;
```
-->

## How to use it?

[English](https://github.com/Konano/Ingress-Field-Design/wiki/Instructions-for-use)

[中文](https://github.com/Konano/Ingress-Field-Design/wiki/%E4%BD%BF%E7%94%A8%E8%AF%B4%E6%98%8E)

### Terminal interface

Run `field-tui` (`field-tui.exe` on Windows) for the complete project menu.
Choose FanField, BAF, HCF, HCF MoreKeys, MultField, TriField, RESWUE conversion,
or single-agent action tables. Set Portal groups, HCF levels and route files
directly in the terminal, run a tool, and inspect its logs and results. F4 / M
returns to the module menu. The compatible `FanField/fan-tui` entry is also available.

```bash
field-tui
field-tui --module hcf --input maxfield-portals.txt --layers 3
fan-tui --input maxfield-portals.txt --output-dir fan-output
```

In FanField, use arrows to highlight a Portal and Enter to choose the anchor. Tab switches
map/links/keys, F3 sets the output directory, and F6 exports the Overlay files.
Press F1 for help or Q to quit. The minimum terminal size is 80 x 24.
See the [complete TUI guide](src/Tui/README.md) and [FanField controls](src/FanField/TUI.md).

All public modules now accept Exporter TXT, Bookmarks JSON and common Plan JSON/reports,
and export the same report, Overlay TXT/CSV and walking-route TXT/CSV/DrawTools files.
Walking optimization includes collecting missing keys before linking, preserves field
creation dependencies and AP, and accepts a fixed Portal start with `--start-id N`
(or S / X in the TUI). Distances are great-circle estimates; overall route optimality
is not guaranteed. RESWUE and SingleWork can generate HCF structure from plain Portal
input, while SingleWork can also optimize an existing common Plan directly.

### Single-anchor fan fields

`FanField/fan-choose` requires every other input Portal to connect to one fixed
anchor and maximizes base linking/fielding AP (313 per new link, 1250 per new
field). It adds noncrossing peripheral links, including nested triangles and
closed rims when legal, and calculates fields in execution order. An `OPTIMAL`
result reaches a proven AP upper bound; constrained results that do not reach
it are explicitly marked `BEST FOUND`. It reads `maxfield-portals.txt` directly from
[Maxfield Portal Exporter](https://github.com/XClear0/Maxfield-Portal-Exporter),
including key counts, optional SBUL and compatible retained `EXISTING_LINK`s.
Portal IDs start at 0 and follow Portal rows. Bookmarks JSON remains supported.

```bash
fan-choose --input maxfield-portals.txt --list-portals
fan-choose --input maxfield-portals.txt --anchor-id 0 --output fan-result.txt
```

The result contains DrawTools JSON and Plan JSON with ordered links, fields,
inventory and key shortages. Bookmarks are available for GUID-bearing JSON
input; the Exporter text format contains no real Portal GUIDs. Each run also writes
`agent_assignments.txt`, `agent_1_assignment.txt`, and `agent_assignments.csv`
beside the report, ready to import into
[Maxfield Link Overlay](https://github.com/XClear0/Maxfield-Link-Overlay).
Use a separate output directory for each plan. See
[FanField instructions](src/FanField/README.md) for the algorithm and limits.

## Refactoring……

- [x] BAF
- [x] HCF
- [ ] HCF-MoreKeys
- [ ] HCF-RESWUEV1
- [ ] HCF-SingleWork
- [x] MultField
- [x] FanField (single fixed anchor)
- [ ] TriField
