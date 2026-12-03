# Village weathering

The checked-in material packages are the runtime art. Editing this recipe alone does
not change the village. Regenerate on ASUS from the exact source revision, collect
the saved packages listed in `Saved/AlesinoImport/weathering.json`, then validate
and commit those packages together with the recipe. Keep the manifest with the
authoring/build evidence. The manifest hashes the real source files and records
the material-instance profiles; it does not certify shader or visual acceptance.

Run through the normal ASUS authoring queue (`Global\BuildboxHeavyWork`), using the
authoring worktree's editor and project paths:

```powershell
$env:ALESINO_STEPS = 'weathering'
& $UnrealEditorCmd $ProjectFile -run=pythonscript -script="$ProjectRoot\Tools\Alesino\import_alesino.py" -unattended -nosplash -stdout -FullStdOutLogOutput
Remove-Item Env:\ALESINO_STEPS
```

This mode loads the existing CC0 texture assets and wind collection. It saves only
`M_AL_KitWeathered`, `M_AL_PaintWeathered`, `M_AL_UVWeathered`, `M_AL_Road` and the
instances named in `weathering.py`. It does not reimport textures, build meshes or
modify terrain, foliage, wind, glass, vehicles or lamps. The original cheap kit,
paint and UV masters remain available to unweathered surfaces. Existing instance
paths, mesh slots, collision, destruction and distance culling remain unchanged.

`FRobotAutumnArt::Weathering(Component, BaseZcm, EaveZcm, Seed01, InstanceIndex)`
provides a house's foundation and eave heights plus its deterministic seed. For
live pieces it writes CPD 0..3; for building batches it writes PICD 0..3. These
channels belong only to building batches; foliage has its own data and components.
Apply the same context to all wall, gable and roof pieces of a house. The shader
uses it to avoid inventing a ground-dirt band at each separate panel's foot.

The wear is static: broad chalking and dusty roughness, gravity-aligned eave
runoff, foundation splash, a few repair patches, more moss on cool old fibre/slate
roofs, and sparse oxidation on exposed steel. Dirt and oxide reduce metallic
response as well as changing color. Asphalt gets shaped repairs, narrow cracks
and wider tar sealing; derivative filtering handles small distant cracks. All
existing Poly Haven credits remain in `Content/Alesino/LICENSES.md`; no textures
or texture samples are added.

Lightweight source checks on ALEX:

```powershell
python Tools/Alesino/test_weathering.py
```

The tests execute the real authoring functions with a graph-call recorder. They
check parameter wiring, material families, unchanged unrelated parents, custom
data indices, the exact save whitelist and deterministic provenance. They do not
replace Unreal shader compilation or rendered review.

Native acceptance on ASUS: reject material/HLSL compile errors or default-gray
fallbacks; inspect a light plaster house, painted siding, brick, steel and fibre
roofs, the church, and the water tower at street level and from above. Compare
both slopes of roofs, shared wall/gable boundaries, close and distant instances,
and one damaged house. The result should show age while retaining readable
house colors and sound roofs. Check asphalt repairs at close/medium distance for
aliasing and verify that foliage, car paint, lamps, glass and terrain retain their
previous materials. Repeat the import once: manifest hashes/profiles and saved
asset list must match; no additional packages should be touched.

Water-tower styles: `MI_AL_TowerBrick`, `MI_AL_TowerPlaster`, `MI_AL_TowerTank`
(faded blue-green painted steel) and `MI_AL_TowerIron` (ladder/platform iron).
The curved brick/plaster shaft uses its supplied circumferential metre UVs through
`M_AL_UVWeathered`, at 1.9 / 3.2 metres per texture repeat. Its `Splash` and `Stain`
controls retain the same foundation/eave context. This avoids the four angular
projection joins a curved shaft would get from the planar unit-kit material.

The revised look uses broken corrosion islands with fine pitting and short gated
runoff. Upward tank caps suppress the wall-direction trails, preventing diagonal
orange bands. Oxide is a muted brown; exposed clean steel retains its wet sheen.
Porous tile/fibre/felt roofs get broader dust/lichen patches and a worn matte
response after wetness is applied. Two extra scalar-noise evaluations are shared
by these masks; texture-sample counts and the 61-package scope remain unchanged.
The numerical checks bound coverage/directional variation and roughness; inspect
the native screenshots again, since these checks cannot establish visual quality.
