"""Creates only the isolated stage-two map and its simple studio-sky material."""
import unreal as u
eal=u.EditorAssetLibrary
mel=u.MaterialEditingLibrary
art='/Game/FactoryAssault/Art'
eal.make_directory(art)
path=art+'/M_FactorySky'
if not eal.does_asset_exist(path):
    m=u.AssetToolsHelpers.get_asset_tools().create_asset('M_FactorySky',art,u.Material,u.MaterialFactoryNew())
    m.set_editor_property('two_sided',True)
    m.set_editor_property('shading_model',u.MaterialShadingModel.MSM_UNLIT)
    def ex(cls,**kw):
        obj=mel.create_material_expression(m,cls)
        for key,value in kw.items():obj.set_editor_property(key,value)
        return obj
    def link(a,b,pin,out=''):
        names=list(mel.get_material_expression_input_names(b))
        for target in [pin]+(names[:1] if pin=='Input' else []):
            if mel.connect_material_expressions(a,out,b,target):return
        raise RuntimeError('Sky connection failed '+pin+' '+str(names))
    pos=ex(u.MaterialExpressionWorldPosition)
    z=ex(u.MaterialExpressionComponentMask,r=False,g=False,b=True,a=False);link(pos,z,'Input')
    div=ex(u.MaterialExpressionDivide,const_b=70000.);link(z,div,'A')
    clamp=ex(u.MaterialExpressionClamp,min_default=0.,max_default=1.);link(div,clamp,'Input')
    horizon=ex(u.MaterialExpressionConstant3Vector,constant=u.LinearColor(.36,.43,.46,1))
    zenith=ex(u.MaterialExpressionConstant3Vector,constant=u.LinearColor(.08,.16,.25,1))
    lerp=ex(u.MaterialExpressionLinearInterpolate);link(horizon,lerp,'A');link(zenith,lerp,'B');link(clamp,lerp,'Alpha')
    assert mel.connect_material_property(lerp,'',u.MaterialProperty.MP_EMISSIVE_COLOR)
    mel.layout_material_expressions(m);mel.recompile_material(m);eal.save_loaded_asset(m)
level='/Game/FactoryAssault/FoundryLane'
if not eal.does_asset_exist(level):assert u.EditorLevelLibrary.new_level(level)
else:u.EditorLevelLibrary.load_level(level)
world=u.EditorLevelLibrary.get_editor_world()
world.get_world_settings().set_editor_property('default_game_mode',u.load_class(None,'/Script/RobotDuel.RobotFactoryLaneMode'))
u.EditorLevelLibrary.save_current_level()
print('FACTORY_LANE_ASSETS_SAVED',level)
