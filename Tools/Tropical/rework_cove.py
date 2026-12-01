"""Rebuild Coral Cove materials in the editor; no downloads or engine-content edits."""
import os,unreal
project=unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
source=open(os.path.join(project,'Tools/Tropical/import_tropical.py'),encoding='utf-8').read()
exec(compile(source[:source.index('MATERIALS_ONLY =')],'<tropical-material-functions>','exec'))
load_textures()
terrain_material();water_material();frond_material()
world=eal.load_asset(ROOT+'/Materials/M_TC_WorldPBR')
instance('MI_TC_Limestone',world,'rock_face_03',3.5,(.85,.86,.77,1),.7,.95)
instance('MI_TC_MossStone',world,'rock_face_03',3.0,(.52,.66,.4,1),.8,1.0)

grass_path=ROOT+'/Meshes/grass_bermuda_01/grass_bermuda_01_2k/Textures/grass_bermuda_01_diff'
m=new_material('M_TC_GroundGrass')
m.set_editor_property('blend_mode',unreal.BlendMode.BLEND_MASKED)
m.set_editor_property('shading_model',unreal.MaterialShadingModel.MSM_TWO_SIDED_FOLIAGE)
m.set_editor_property('two_sided',True);m.set_editor_property('used_with_instanced_static_meshes',True);m.set_editor_property('used_with_nanite',True)
t=node(m,unreal.MaterialExpressionTextureSampleParameter2D,-1100,0);t.set_editor_property('parameter_name','GrassTex');t.set_editor_property('texture',eal.load_asset(grass_path))
r=node(m,unreal.MaterialExpressionPerInstanceRandom,-1100,200)
c=custom(m,'return C.rgb*lerp(float3(0.68,0.85,0.55),float3(0.98,1.1,0.7),R);',['C','R'],F3,-700,0)
mel.connect_material_expressions(t,'RGB',c,'C');mel.connect_material_expressions(r,'',c,'R');mel.connect_material_property(c,'',MP.MP_BASE_COLOR)
mel.connect_material_property(t,'A',MP.MP_OPACITY_MASK)
ss=custom(m,'return C.rgb*float3(.35,.48,.18);',['C'],F3,-700,200);mel.connect_material_expressions(t,'RGB',ss,'C');mel.connect_material_property(ss,'',MP.MP_SUBSURFACE_COLOR)
rough=scalar(m,'Roughness',.78,-700,350);mel.connect_material_property(rough,'',MP.MP_ROUGHNESS)
tm=node(m,unreal.MaterialExpressionTime,-1100,400);wp=node(m,unreal.MaterialExpressionWorldPosition,-1100,550)
wind=custom(m,'float h=saturate(P.z*.002);return float3(sin(P.x*.011+T*1.4),cos(P.y*.013+T*1.1),0)*2.2*h;',['P','T'],F3,-700,500)
mel.connect_material_expressions(tm,'',wind,'T');mel.connect_material_expressions(wp,'',wind,'P');mel.connect_material_property(wind,'',MP.MP_WORLD_POSITION_OFFSET)
finish(m)

m=new_material('M_TC_Meadow');m.set_editor_property('shading_model',unreal.MaterialShadingModel.MSM_TWO_SIDED_FOLIAGE)
m.set_editor_property('two_sided',True);m.set_editor_property('used_with_instanced_static_meshes',True)
uv=node(m,unreal.MaterialExpressionTextureCoordinate,-1000,0);rnd=node(m,unreal.MaterialExpressionPerInstanceRandom,-1000,150)
c=custom(m,'float t=saturate(U.y/.65);float3 c=lerp(float3(.025,.065,.012),float3(.14,.23,.04),t);c*=lerp(.72,1.3,R);return lerp(c,float3(.24,.2,.07),saturate((R-.94)*10)*t);',['U','R'],F3,-650,0)
mel.connect_material_expressions(uv,'',c,'U');mel.connect_material_expressions(rnd,'',c,'R');mel.connect_material_property(c,'',MP.MP_BASE_COLOR)
ss=vector(m,'Subsurface',(.06,.12,.025,1),-650,200);mel.connect_material_property(ss,'',MP.MP_SUBSURFACE_COLOR)
rough=scalar(m,'Roughness',.82,-650,350);mel.connect_material_property(rough,'',MP.MP_ROUGHNESS)
tm=node(m,unreal.MaterialExpressionTime,-1000,400);wp=node(m,unreal.MaterialExpressionWorldPosition,-1000,550)
w=custom(m,'float tip=saturate(U.y/.65);float phase=dot(P.xy,float2(.0017,.0023))+R*6;return float3(sin(T*1.8+phase),cos(T*1.3+phase),0)*1.7*tip*tip;',['U','P','R','T'],F3,-650,500)
for obj,name in [(uv,'U'),(wp,'P'),(rnd,'R'),(tm,'T')]:mel.connect_material_expressions(obj,'',w,name)
mel.connect_material_property(w,'',MP.MP_WORLD_POSITION_OFFSET);finish(m)

m=new_material('M_TC_NightStars');m.set_editor_property('shading_model',unreal.MaterialShadingModel.MSM_UNLIT)
m.set_editor_property('blend_mode',unreal.BlendMode.BLEND_ADDITIVE);m.set_editor_property('two_sided',True);m.set_editor_property('is_sky',False)
wp=node(m,unreal.MaterialExpressionWorldPosition,-1100,0);cam=node(m,unreal.MaterialExpressionCameraPositionWS,-1100,150);night=scalar(m,'Night',0,-1100,300)
code='''float3 d=normalize(P-C);float2 u=float2(atan2(d.y,d.x)*0.1591549+.5,acos(clamp(d.z,-1,1))*.3183099);
float2 q=u*float2(1100,550),id=floor(q),f=frac(q)-.5;
float h=frac(sin(dot(id,float2(127.1,311.7)))*43758.5453);
float2 offset=float2(frac(h*17.3),frac(h*53.1))*.5-.25;
float a=max(length(ddx(q)),length(ddy(q)));float radius=lerp(.025,.095,frac(h*37));
float star=(1-smoothstep(radius,radius+max(a*.65,.025),length(f-offset)))*step(.988,h)*lerp(.4,2.4,frac(h*71));
float band=exp(-pow((d.x*.31+d.y*.45+d.z*.83-.25)*5,2));
float haze=band*(.012+.012*sin(u.x*78)*sin(u.y*120));
return (star*lerp(float3(.55,.7,1),float3(1,.85,.65),frac(h*11))+haze*float3(.35,.45,.65))*N*smoothstep(-.04,.25,d.z);'''
c=custom(m,code,['P','C','N'],F3,-650,0)
for obj,name in [(wp,'P'),(cam,'C'),(night,'N')]:mel.connect_material_expressions(obj,'',c,name)
mel.connect_material_property(c,'',MP.MP_EMISSIVE_COLOR)
opacity=scalar(m,'Opacity',1,-650,250);mel.connect_material_property(opacity,'',MP.MP_OPACITY);finish(m)

m=new_material('M_TC_Mist');m.set_editor_property('blend_mode',unreal.BlendMode.BLEND_TRANSLUCENT);m.set_editor_property('shading_model',unreal.MaterialShadingModel.MSM_UNLIT)
m.set_editor_property('two_sided',True);m.set_editor_property('used_with_instanced_static_meshes',True)
uv=node(m,unreal.MaterialExpressionTextureCoordinate,-1000,0);tm=node(m,unreal.MaterialExpressionTime,-1000,140);amount=scalar(m,'Amount',.14,-1000,280)
code='''float2 p=(U-.5)*float2(2,2.7);p.x+=sin(p.y*5+T*.1)*.17;p.y+=sin(p.x*7-T*.13)*.12;
float edge=exp(-dot(p,p)*2.4);float n=.48+.22*sin(U.x*24+T*.08)*sin(U.y*15-T*.1)+.15*sin(U.x*57+U.y*23-T*.11);
return saturate(edge*smoothstep(.24,.8,n)*A);'''
c=custom(m,code,['U','T','A'],F1,-600,0)
for obj,name in [(uv,'U'),(tm,'T'),(amount,'A')]:mel.connect_material_expressions(obj,'',c,name)
fade=node(m,unreal.MaterialExpressionDepthFade,-350,0);mel.connect_material_expressions(c,'',fade,'Opacity');fade.set_editor_property('fade_distance_default',120.)
mel.connect_material_property(fade,'',MP.MP_OPACITY)
color=vector(m,'Color',(.48,.6,.62,1),-350,200);mel.connect_material_property(color,'',MP.MP_EMISSIVE_COLOR);finish(m)

# Preserve masked palm leaf coverage at distance; no texture resampling is needed.
leaf=eal.load_asset(ROOT+'/Textures/palm/T_TC_Frond')
if leaf:
 try:
  leaf.set_editor_property('do_scale_mips_for_alpha_coverage',True)
  leaf.set_editor_property('alpha_coverage_thresholds',unreal.Vector4(0,0,0,.33))
  eal.save_loaded_asset(leaf)
 except Exception as e:unreal.log_warning('COVE leaf mip coverage: '+str(e))
unreal.log('COVE_MATERIALS_COMPLETE terrain water foliage stone night_sky mist')
