"""Frostpeak conifers: corrected OBJ texture coordinates and supported, volumetric snow clumps.
Uses the project's deterministic botanical generator, retaining its bark/needle atlas.
No downloaded content or image edits. Units centimetres.
"""
from pathlib import Path
import importlib.util,sys,math,random,shutil,json,inspect
P=Path(__file__).resolve().parents[2]
OUT=Path(sys.argv[1]) if len(sys.argv)>1 else P/'Saved/WinterGeneratedPro'
OUT.mkdir(parents=True,exist_ok=True)
sys.argv=[sys.argv[0],str(OUT)]
spec=importlib.util.spec_from_file_location('frost_original',P/'Tools/Winter/make_conifer.py');b=importlib.util.module_from_spec(spec);spec.loader.exec_module(b)
def write(self,path,name):
 with open(path,'w',encoding='ascii') as f:
  f.write('# Frostpeak Pro: V preflipped because UE OBJ import flips V.\no '+name+'\n')
  for x,y,z in self.v:f.write('v %.4f %.4f %.4f\n'%(x,-y,z))
  for u,v in self.t:f.write('vt %.6f %.6f\n'%(u,1-v))
  for x,y,z in self.n:f.write('vn %.5f %.5f %.5f\n'%(x,-y,z))
  for a,c,d in self.f:f.write('f %d/%d/%d %d/%d/%d %d/%d/%d\n'%(a,a,a,d,d,d,c,c,c))
b.Mesh.write=write
def cap(m,c,yaw,across,along,height,rng):
 """Closed, irregular pillow of supported snow. Real rounded silhouette, 24 triangles."""
 ax=(math.cos(yaw),math.sin(yaw),0);side=(-ax[1],ax[0],0);rings=[];sides=6
 shape=[rng.uniform(.8,1.15) for _ in range(sides)]
 for scale,z,up in [(1.,0.,.3),(.72,height*.72,.75)]:
  ring=[]
  for k in range(sides):
   a=k*math.tau/sides;xx=math.cos(a)*across*scale*shape[k];yy=math.sin(a)*along*scale*shape[k]
   p=(c[0]+side[0]*xx+ax[0]*yy,c[1]+side[1]*xx+ax[1]*yy,c[2]+z-height*.13*math.sin(a*3+1))
   n=b.nrm((side[0]*math.cos(a)*.55+ax[0]*math.sin(a)*.55,side[1]*math.cos(a)*.55+ax[1]*math.sin(a)*.55,up))
   ring.append(m.add(p,(.75+math.cos(a)*.22*scale,.75+math.sin(a)*.22*scale),n))
  rings.append(ring)
 top=m.add((c[0],c[1],c[2]+height),(.75,.75),(0,0,1));bottom=m.add((c[0],c[1],c[2]-height*.10),(.75,.75),(0,0,-1))
 for k in range(sides):
  j=(k+1)%sides;m.quad(rings[0][k],rings[0][j],rings[1][j],rings[1][k]);m.f.append((top,rings[1][k],rings[1][j]));m.f.append((bottom,rings[0][j],rings[0][k]))
old_bough=b.bough
def bough(m,snow,root,yaw,length,width,droop,lift,rng,snow_k,uv=(0.,.5),hang=True):
 old_bough(m,None,root,yaw,length,width,droop,lift,rng,snow_k,uv,hang)
 if snow is None or rng.random()>.64:return
 # Separated supported pillows; leave needles and the spaces between branches visible.
 for t in ([.32,.66] if length>150 and rng.random()<.60 else [rng.uniform(.30,.72)]):
  z=-droop*length*t**1.5+lift*length*t**4
  c=(root[0]+math.cos(yaw)*length*t,root[1]+math.sin(yaw)*length*t,root[2]+z+2.)
  w=width*(.35+.65*math.sin(math.pi*min(1.,t*.85+.15)))*(1.-.55*t*t)
  cap(snow,c,yaw,max(7.,w*rng.uniform(.30,.48)),min(57.,length*rng.uniform(.11,.17)),rng.uniform(6.,12.),rng)
b.bough=bough
old_tuft=b.tuft
def tuft(m,snow,c,size,rng,snow_k):
 old_tuft(m,None,c,size,rng,snow_k)
 if snow is not None and rng.random()<.58:cap(snow,(c[0],c[1],c[2]+size*.12),rng.uniform(0,math.tau),size*.35,size*.48,size*.12,rng)
b.tuft=tuft
# Original pine intentionally omitted its snow mesh; save our supported clumps.
pine_source=inspect.getsource(b.pine).replace('if os.path.exists(p): os.remove(p)', "S.write(p,'snow')")
exec(pine_source,b.__dict__)
rep={}
rep['spruce_a']=b.spruce('spruce_a',11,1450.,21.,.10,330.,1.)
rep['spruce_b']=b.spruce('spruce_b',23,1780.,19.,.16,250.,.8,gaps=.2,whorl_gap=105.)
rep['spruce_c']=b.spruce('spruce_c',37,1250.,25.,.22,340.,.75,broken=.2,gaps=.34,lean=.03)
rep['spruce_y']=b.spruce('spruce_y',41,560.,8.,.06,170.,1.1,gaps=.1,whorl_gap=62.)
rep['pine_a']=b.pine('pine_a',53,1400.,22.,.55,330.,lean=.02)
rep['pine_b']=b.pine('pine_b',67,760.,17.,.4,300.,lean=.16,flag=.6)
rep['spruce_far']=b.spruce('spruce_far',83,1500.,20.,.12,330.,.95,gaps=.15,whorl_gap=260.,far=True)
rep['snag']=b.pine('snag',71,820.,18.,.3,260.,lean=.05,dead=True)
shutil.copy2(P/'Saved/WinterGenerated/T_FP_Twig.png',OUT/'T_FP_Twig.png')
(OUT/'report.json').write_text(json.dumps({'triangles':rep,'obj_v_compensated':True,'snow_geometry':'closed irregular pillows, gaps preserved'},indent=2))
print(json.dumps(rep),flush=True)
