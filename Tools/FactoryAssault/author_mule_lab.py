"""Run once in UnrealEditor-Cmd -run=pythonscript. Saves only /Game/FactoryAssault assets."""
import os
import unreal as u

root=u.Paths.convert_relative_path_to_full(u.Paths.project_dir())
art='/Game/FactoryAssault/Art';eal=u.EditorAssetLibrary
eal.make_directory(art)
at=u.AssetToolsHelpers.get_asset_tools();mel=u.MaterialEditingLibrary
for name in ['T_MuleMicro','T_MuleMicroN']:
    t=u.AssetImportTask();t.filename=os.path.join(root,'ContentSource','FactoryAssault',name+'.png');t.destination_path=art;t.automated=True;t.save=True;t.replace_existing=True
    at.import_asset_tasks([t]);tex=eal.load_asset(art+'/'+name)
    tex.set_editor_property('srgb',False)
    if name.endswith('N'):tex.set_editor_property('compression_settings',u.TextureCompressionSettings.TC_NORMALMAP)
    eal.save_loaded_asset(tex)
m=eal.load_asset(art+'/M_MuleSurface') if eal.does_asset_exist(art+'/M_MuleSurface') else None
if m is None:m=at.create_asset('M_MuleSurface',art,u.Material,u.MaterialFactoryNew())
mel.delete_all_material_expressions(m);m.set_editor_property('two_sided',True)
def ex(klass,**props):
    x=mel.create_material_expression(m,klass)
    for k,v in props.items():x.set_editor_property(k,v)
    return x
def link(a,b,pin,out=''):
    # Unreal 5.8 exposes shortened graph pin names (TextureSample uses UVs).
    names=list(mel.get_material_expression_input_names(b))
    candidates=[pin]
    if pin=='Coordinates':candidates+=['UVs','UV']+names[:1]
    if pin=='Input':candidates+=names[:1]+['']
    for target in candidates:
        for output in ([out,''] if out=='RGB' else [out]):
            if mel.connect_material_expressions(a,output,b,target):return
    raise RuntimeError('Material connection failed: '+str(a.get_class().get_name())+' '+out+' -> '+pin+' inputs='+str(names))
vc=ex(u.MaterialExpressionVertexColor)
color=ex(u.MaterialExpressionVectorParameter,parameter_name='Color',default_value=u.LinearColor(1,1,1,1))
base=ex(u.MaterialExpressionMultiply);link(vc,base,'A','RGB');link(color,base,'B')
uv=ex(u.MaterialExpressionTextureCoordinate,u_tiling=8.,v_tiling=8.)
sample=ex(u.MaterialExpressionTextureSample,texture=eal.load_asset(art+'/T_MuleMicro'));link(uv,sample,'Coordinates')
amp=ex(u.MaterialExpressionMultiply,const_b=.18);link(sample,amp,'A','R')
factor=ex(u.MaterialExpressionAdd,const_b=.91);link(amp,factor,'A')
finish=ex(u.MaterialExpressionMultiply);link(base,finish,'A');link(factor,finish,'B')
mel.connect_material_property(finish,'',u.MaterialProperty.MP_BASE_COLOR)
data=ex(u.MaterialExpressionTextureCoordinate,coordinate_index=1)
rough=ex(u.MaterialExpressionComponentMask,r=True,g=False,b=False,a=False);link(data,rough,'Input');mel.connect_material_property(rough,'',u.MaterialProperty.MP_ROUGHNESS)
metal=ex(u.MaterialExpressionComponentMask,r=False,g=True,b=False,a=False);link(data,metal,'Input');mel.connect_material_property(metal,'',u.MaterialProperty.MP_METALLIC)
normal=ex(u.MaterialExpressionTextureSample,texture=eal.load_asset(art+'/T_MuleMicroN'),sampler_type=u.MaterialSamplerType.SAMPLERTYPE_NORMAL);link(uv,normal,'Coordinates');assert mel.connect_material_property(normal,'',u.MaterialProperty.MP_NORMAL)
glowdata=ex(u.MaterialExpressionTextureCoordinate,coordinate_index=2)
glowmask=ex(u.MaterialExpressionComponentMask,r=True,g=False,b=False,a=False);link(glowdata,glowmask,'Input')
glow=ex(u.MaterialExpressionMultiply);link(base,glow,'A');link(glowmask,glow,'B')
power=ex(u.MaterialExpressionScalarParameter,parameter_name='Power',default_value=1.)
emissive=ex(u.MaterialExpressionMultiply);link(glow,emissive,'A');link(power,emissive,'B');mel.connect_material_property(emissive,'',u.MaterialProperty.MP_EMISSIVE_COLOR)
mel.recompile_material(m);mel.layout_material_expressions(m);eal.save_loaded_asset(m)
level='/Game/FactoryAssault/MuleLab'
if not eal.does_asset_exist(level):
    assert u.EditorLevelLibrary.new_level(level),'Could not create isolated laboratory map'
else:u.EditorLevelLibrary.load_level(level)
world=u.EditorLevelLibrary.get_editor_world()
world.get_world_settings().set_editor_property('default_game_mode',u.load_class(None,'/Script/RobotDuel.RobotMuleLabMode'))
u.EditorLevelLibrary.save_current_level()
print('MULE_LAB_ASSETS_SAVED',level)
