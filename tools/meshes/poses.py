import sys, glob
from PIL import Image, ImageDraw
fs=sys.argv[2:]
ims=[Image.open(f).convert('RGB') for f in fs]
W=480; H=max(int(i.height*W/i.width) for i in ims); n=4
page=Image.new('RGB',(n*W,-(-len(ims)//n)*(H+14)),'white'); d=ImageDraw.Draw(page)
for k,(f,i) in enumerate(zip(fs,ims)):
    i=i.resize((W,int(i.height*W/i.width))); page.paste(i,(k%n*W,k//n*(H+14)+14)); d.text((k%n*W+4,k//n*(H+14)+1),f.split('/')[-1],fill='red')
page.save(sys.argv[1],quality=85)
