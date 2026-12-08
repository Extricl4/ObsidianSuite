#!/bin/bash
# OBSIDIAN layer renders for the plugin face. Skips what's done (safe to re-run).
cd /home/claude/moros
PY=/home/claude/bpyenv/bin/python
r() { local spec=$1 out=$2; shift 2; local k=$(basename $spec .json)
      [ -f out/layers/$k/$out.png ] || $PY render/head.py -- $spec front out=$out "$@" 2>&1 | grep -E "RENDERED|rror"; }
r specs/obsidian.json on
r specs/obsidian_pwdn.json off off
r specs/obsidian.json ptr layer=ptr
echo BASE-DONE
# sprite variants: only the switch / selector area is rendered (border render), same camera and lights
R_HL=330:557:394:635; R_VO=857:557:921:635; R_SEL=1285:539:1399:653
r specs/obsidian_hl.json spr region=$R_HL
r specs/obsidian_vo.json spr region=$R_VO
for i in 1 2 3 4; do r specs/obsidian_sel$i.json spr region=$R_SEL; done
echo SPRITES-DONE
