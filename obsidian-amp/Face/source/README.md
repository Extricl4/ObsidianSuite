# How the amp face is made
Blender 4.2 (bpy) renders, in this order:
1. `build_obsidian.py`: writes the render specs (one per switch position) and the panel art (labels, tick marks, the control-row line, the ribbed plate). Uses `visuals/tools/panel_art.py` from the repo.
2. `render_layers.sh`: renders the base faces (on, off), the knob pointers (their own layer, turned by the window), and the switch and selector sprites (region renders) with `head.py`.
3. `build_face.py`: trims and packs it all into `Face/obsidian.json` + `Face/img/`.
4. `tools/make_ui.py`: builds `WebUI/index.html` from `Face/`.

The knobs are `shape='pro'` in head.py: knurled base flange with a white index dot, fluted black body, chamfer,
spun-metal cap with an engraved ring and an engraved pointer. The selector is the detailed chicken head, the
toggles `toggle_style: pro` (knurled ring, hex nut, threaded bushing, tapered bat).
(These scripts were written for the build machine's folders; the paths at their tops say where things go.)
