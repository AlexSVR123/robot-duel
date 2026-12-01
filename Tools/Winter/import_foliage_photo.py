from pathlib import Path
import unreal
P=Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()))
task=unreal.AssetImportTask();task.filename=str(P/'ContentSource/Winter/T_FP_TwigPhoto.png');task.destination_path='/Game/Winter/Textures/conifer';task.destination_name='T_FP_TwigPhoto';task.automated=True;task.save=True
unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
t=unreal.EditorAssetLibrary.load_asset('/Game/Winter/Textures/conifer/T_FP_TwigPhoto');assert t
for n,v in [('srgb',True),('compression_settings',unreal.TextureCompressionSettings.TC_BC7),('compression_no_alpha',False),('power_of_two_mode',unreal.TexturePowerOfTwoSetting.RESIZE_TO_SPECIFIC_RESOLUTION),('resize_during_build_x',1024),('resize_during_build_y',1024),('address_x',unreal.TextureAddress.TA_CLAMP),('address_y',unreal.TextureAddress.TA_CLAMP),('mip_gen_settings',unreal.TextureMipGenSettings.TMGS_SIMPLE_AVERAGE)]:
 t.set_editor_property(n,v)
unreal.EditorAssetLibrary.save_loaded_asset(t)
m=unreal.EditorAssetLibrary.load_asset('/Game/Winter/Materials/M_FP_Needles')
# Parameter defaults live in the material expression collection, edited through the material helper.
for o in unreal.ObjectIterator():
 if isinstance(o,unreal.MaterialExpressionTextureSampleParameter2D) and o.get_outer()==m and str(o.get_editor_property('parameter_name'))=='Twig':o.set_editor_property('texture',t)
unreal.MaterialEditingLibrary.recompile_material(m);unreal.EditorAssetLibrary.save_loaded_asset(m)
unreal.log('FROST_PHOTO_ATLAS_COMPLETE source=1254 build=1024 alpha=BC7 material=M_FP_Needles')
