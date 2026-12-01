# Frostpeak Pass (/Game/Winter) asset licenses

Every downloaded asset in this folder is **CC0 1.0 Universal (public domain dedication)** from Poly Haven (https://polyhaven.com/license). No account was used and nothing was bought.

Downloaded on 2026-11-30 through the public API (`https://api.polyhaven.com/files/<id>`) by `Tools/Winter/download_winter.py`: 2K JPG texture sets and 2K glTF models, each file checked against the API's MD5. The raw downloads and `manifest.csv` are in `Saved/WinterDownloads/`. They were only read by the importer (`Tools/Winter/import_winter.py`); no script inside them was run. Two more models were downloaded for reference only and are not imported or shipped: fir_sapling, pine_sapling_small.

Made for this project (no third-party data): the conifer meshes and the twig atlas `T_FP_Twig` (`Tools/Winter/make_conifer.py`), the storm wind `Content/Audio/wind_*.wav` (`Tools/Winter/make_wind.py`), every `M_FP_*` / `MI_FP_*` material, `MPC_Frost`, the Niagara systems in `/Game/Winter/FX` and all the map's procedural meshes.

| Asset | Kind | Source | License |
|---|---|---|---|
| snow_02 | textures | https://polyhaven.com/a/snow_02 | CC0 (Poly Haven) |
| snow_04 | textures | https://polyhaven.com/a/snow_04 | CC0 (Poly Haven) |
| snow_field_aerial | textures | https://polyhaven.com/a/snow_field_aerial | CC0 (Poly Haven) |
| asphalt_snow | textures | https://polyhaven.com/a/asphalt_snow | CC0 (Poly Haven) |
| rock_face_03 | textures | https://polyhaven.com/a/rock_face_03 | CC0 (Poly Haven) |
| cliff_side | textures | https://polyhaven.com/a/cliff_side | CC0 (Poly Haven) |
| rock_wall_08 | textures | https://polyhaven.com/a/rock_wall_08 | CC0 (Poly Haven) |
| rocky_terrain_02 | textures | https://polyhaven.com/a/rocky_terrain_02 | CC0 (Poly Haven) |
| pine_bark | textures | https://polyhaven.com/a/pine_bark | CC0 (Poly Haven) |
| corrugated_iron_02 | textures | https://polyhaven.com/a/corrugated_iron_02 | CC0 (Poly Haven) |
| worn_corrugated_iron | textures | https://polyhaven.com/a/worn_corrugated_iron | CC0 (Poly Haven) |
| rusty_metal_sheet | textures | https://polyhaven.com/a/rusty_metal_sheet | CC0 (Poly Haven) |
| green_metal_rust | textures | https://polyhaven.com/a/green_metal_rust | CC0 (Poly Haven) |
| blue_metal_plate | textures | https://polyhaven.com/a/blue_metal_plate | CC0 (Poly Haven) |
| factory_wall | textures | https://polyhaven.com/a/factory_wall | CC0 (Poly Haven) |
| concrete_wall_008 | textures | https://polyhaven.com/a/concrete_wall_008 | CC0 (Poly Haven) |
| weathered_planks | textures | https://polyhaven.com/a/weathered_planks | CC0 (Poly Haven) |
| rusty_metal_grid | textures | https://polyhaven.com/a/rusty_metal_grid | CC0 (Poly Haven) |
| metal_plate | textures | https://polyhaven.com/a/metal_plate | CC0 (Poly Haven) |
| rock_face_01 | model | https://polyhaven.com/a/rock_face_01 | CC0 (Poly Haven) |
| rock_face_02 | model | https://polyhaven.com/a/rock_face_02 | CC0 (Poly Haven) |
| rock_07 | model | https://polyhaven.com/a/rock_07 | CC0 (Poly Haven) |
| rock_09 | model | https://polyhaven.com/a/rock_09 | CC0 (Poly Haven) |
| stone_01 | model | https://polyhaven.com/a/stone_01 | CC0 (Poly Haven) |
| mountainside | model | https://polyhaven.com/a/mountainside | CC0 (Poly Haven) |
| boulder_01 | model | https://polyhaven.com/a/boulder_01 | CC0 (Poly Haven) |
| dead_tree_trunk | model | https://polyhaven.com/a/dead_tree_trunk | CC0 (Poly Haven) |
| tree_stump_01 | model | https://polyhaven.com/a/tree_stump_01 | CC0 (Poly Haven) |
| tree_stump_02 | model | https://polyhaven.com/a/tree_stump_02 | CC0 (Poly Haven) |
| modular_pipes | model | https://polyhaven.com/a/modular_pipes | CC0 (Poly Haven) |
| modular_electricity_poles | model | https://polyhaven.com/a/modular_electricity_poles | CC0 (Poly Haven) |
| modular_fire_escape | model | https://polyhaven.com/a/modular_fire_escape | CC0 (Poly Haven) |
| rollershutter_door | model | https://polyhaven.com/a/rollershutter_door | CC0 (Poly Haven) |
| Barrel_01 | model | https://polyhaven.com/a/Barrel_01 | CC0 (Poly Haven) |
| propane_tank | model | https://polyhaven.com/a/propane_tank | CC0 (Poly Haven) |
| industrial_storage_cart | model | https://polyhaven.com/a/industrial_storage_cart | CC0 (Poly Haven) |
| concrete_road_barrier_02 | model | https://polyhaven.com/a/concrete_road_barrier_02 | CC0 (Poly Haven) |
| security_light | model | https://polyhaven.com/a/security_light | CC0 (Poly Haven) |
| utility_box_02 | model | https://polyhaven.com/a/utility_box_02 | CC0 (Poly Haven) |
| old_tyre | model | https://polyhaven.com/a/old_tyre | CC0 (Poly Haven) |
| modular_chainlink_fence | model | https://polyhaven.com/a/modular_chainlink_fence | CC0 (Poly Haven) |


Frostpeak Pro additions (Codex, 2026-11-30):
- Corrected conifer UVs, closed snow geometry, LOD authoring and material/code changes are project-authored work.
- T_FP_TwigPhoto is a separate AI-generated foliage albedo/alpha atlas made with the built-in OpenAI image_gen tool using the original project atlas as layout reference. It is not a downloaded Poly Haven asset and is not labelled CC0 here. Source and prompts are retained in ContentSource/Winter and the release Assets folder.
