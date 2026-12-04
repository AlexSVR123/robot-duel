# DUEL-007 — Fit translated UI text inside the existing controls

Refs #32

## Summary

Russian shop, hangar, codex, contract, weapon-lab, and minimap text now fits the controls that already exist. Button sizes, panel sizes, colours, marker positions, and combat formulas are unchanged. English source strings are unchanged. A label that does not fit shrinks inside its control, or wraps where a sentence needs it, and a hover shows the full string when the control cannot.

## What changed

- Shop and hangar: measure the font that is drawn, shrink inside the original button, and use short Russian captions only where the full phrase would shrink the control too far (`Kinetic chip`, `Service tab`, `Click to wear`).
- Codex and contracts: headers and descriptions wrap to the existing panel. Text that still does not fit is on the hover. Branch rewards wrap only when one line would fall below 85% and the second line stays clear of the progress bar.
- Weapon lab: one type size per button group, measured with the lab canvas font. Stat lines shrink as a whole so numbers and units stay visible. Lab-only captions: `Lab single`, `Lab combined`, `Lab run`, `Lab oblique`, `Lab free look`, `Lab fire`, `Lab next`, `Lab shot`, `Lab burst`, `Lab resume`.
- Minimap: the English shop mark stays `SHOP`. Russian uses `Shop mark` (`МАГ.`) and moves inward only when a corner would leave the ring. Point letters use the same clamp. Sector-control badges are not moved.
- Review: the hangar no longer keeps a second copy of `MenuMeasure`. Width uses the same function `MenuText` draws with.

## Not in this change

- VIS-053 weapon-lab fragments are still untranslated: `deg`, distances, `plate armour`, `HP`, `backer HP`, `MK1 common`, `case %d / %d`, impact names, `Crossfire`, the fixture sentence, manual-fire status, and the dynamic-plate line.
- No gameplay, balance, or TeamCity changes.
- Not merged with `origin/main` (`c84f4f4`, menu audio). The merge-base is `2d13eb4`. A merge-tree of the two sides shows no conflict markers. Merge separately when this branch is ready.

## Checks

- `python3 Tools/check_dynamic_locale.py`
- `python3 Tools/check_repository.py --tracked-only`
- In-game pass: `docs/localization/duel-007-visual-check.md`, section «Единый чеклист DUEL-007». Russian and English, about 1280 and about 1920. An Unreal editor is required; it was not run for this branch.
