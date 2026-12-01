"""Run in the Unreal editor's Python commandlet; isolated winter asset polish only."""
from pathlib import Path
import os,unreal,json
P=Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()))
src=(P/'Tools/Winter/import_winter.py').read_text(encoding='utf-8')
src=src[:src.index('CONIFERS_ONLY =')]
# Integer hashing replaces trigonometric hashing throughout the terrain/snow masters.
old='float h2(float2 p){return frac(sin(dot(p,float2(127.1,311.7)))*43758.5453);} '
new='float h2(float2 p){uint2 u=(uint2)(int2)floor(p);uint h=(u.x*374761393u)^(u.y*668265263u)^1442695041u;h=(h^(h>>13))*1274126177u;h^=h>>16;return (h&16777215u)/16777215.0;} '
assert old in src;src=src.replace(old,new)
old='float crack(float2 p){return saturate(1-vor(p)*16);}'
new='float crack(float2 p){float2 q=p+float2(vn(p*.27+3.7),vn(p*.31+17.1))*1.4;float d=vor(q);float w=max(fwidth(d)*.65,.0025);float g=smoothstep(.28,.53,vn(p*.63+31.));return (1-smoothstep(w,w*2.2,d))*g;}'
assert old in src;src=src.replace(old,new)
src=src.replace('float ck=fpn.crack(xy*0.11)+0.45*fpn.crack(xy*0.43+9.1);','float ck=fpn.crack(xy*0.11+float2(2.1,7.8));')
src=src.replace('float3(0.03,0.21,0.27),float3(0.16,0.47,0.52)','float3(0.025,0.075,0.095),float3(0.12,0.25,0.30)')
src=src.replace('float3(0.72,0.9,0.93),saturate(ck*0.8)','float3(0.43,0.62,0.68),saturate(ck*0.65)')
src=src.replace('float3(0.05,0.3,0.4),float3(0.3,0.66,0.74)','float3(0.025,0.075,0.095),float3(0.12,0.25,0.30)')
src=src.replace('float3(0.8,0.93,0.96),saturate(ck*0.7)','float3(0.43,0.62,0.68),saturate(ck*0.6)')
src=src.replace('return float3(0.1,0.42,0.5)*rim*0.45*(1-snow);','return float3(0,0,0);')
src=src.replace('lerp(0.07+ck*0.25+a*0.08,0.8,snow)','lerp(0.18+ck*0.20+a*0.08,0.84,snow)')
# Restrained submerged fractures: no luminous cell outlines across the basin.
src=src.replace('float ck=fpn.crack(p.xy*0.3+p.z*0.31)+fpn.crack(p.xz*0.4+p.y*0.23)*0.7;', 'float ck=fpn.crack(p.xy*0.18+p.z*0.19)*0.28+fpn.crack(p.xz*0.21+p.y*0.13)*0.09;')
src=src.replace('saturate(ck*0.65)', 'saturate(ck*0.10)').replace('saturate(ck*0.6)', 'saturate(ck*0.24)')
src=src.replace('float ck=fpn.crack(xy*0.11);', 'float ck=fpn.crack(xy*0.11)*0.15;')
src=src.replace('K.rgb*2.6;', 'K.rgb*1.30;')
exec(compile(src,str(P/'Tools/Winter/import_winter.py'),'exec'),globals())
GEN=str(P/'Saved/WinterGeneratedPro')
load_textures();collection();MATERIALS_ONLY=True;terrain_material();ice_material();needle_material();tree_snow_material()
# Closed snow geometry has no alpha cutout or floating card edge.
m=unreal.EditorAssetLibrary.load_asset('/Game/Winter/Materials/M_FP_TreeSnow')
m.set_editor_property('blend_mode',unreal.BlendMode.BLEND_OPAQUE)
m.set_editor_property('two_sided',False)
unreal.MaterialEditingLibrary.recompile_material(m)
unreal.EditorAssetLibrary.save_directory('/Game/Winter',only_if_is_dirty=True,recursive=True)
unreal.log('WINTER_PRO_ASSETS_COMPLETE trees=8 uv_v=corrected snow=volumetric ice=warped_nonuniform hash=integer')
