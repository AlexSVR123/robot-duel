"""Project-authored micro-surface maps for the MULE hard-surface material; no downloaded content."""
from pathlib import Path
import numpy as np
from PIL import Image

root=Path(__file__).resolve().parents[2]
out=root/'ContentSource/FactoryAssault';out.mkdir(parents=True,exist_ok=True)
rng=np.random.default_rng(17109);n=512
field=rng.normal(0,.035,(n,n))
field+=rng.normal(0,.025,(n,1))
for _ in range(160):
    y=int(rng.integers(n));x=int(rng.integers(n));length=int(rng.integers(3,45))
    field[y,x:min(n,x+length)]+=float(rng.uniform(-.15,.10))
g=np.clip(.5+field,0,1)
rgb=np.stack([g,g,g],axis=-1)
Image.fromarray(np.uint8(rgb*255)).save(out/'T_MuleMicro.png')
dy,dx=np.gradient(field)
normal=np.stack([-dx*1.0,-dy*1.0,np.ones_like(dx)],axis=-1)
normal/=np.linalg.norm(normal,axis=-1,keepdims=True)
Image.fromarray(np.uint8(np.clip(normal*.5+.5,0,1)*255)).save(out/'T_MuleMicroN.png')
print('MULE_SURFACE_SOURCES',out)
