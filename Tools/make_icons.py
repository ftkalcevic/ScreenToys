from PIL import Image, ImageDraw
import math, sys
SIZES=[16,20,24,32,40,48,64,256]
SS=8

def shield_path(W, inset):
    # shield outline points in a W×W canvas
    pts=[]
    l,r,t,b = W*0.12+inset, W*0.88-inset, W*0.06+inset, W*0.96-inset
    cx=(l+r)/2
    # top edge with slight notch dip
    pts += [(l,t+W*0.06),(cx-W*0.12,t),(cx,t+W*0.05),(cx+W*0.12,t),(r,t+W*0.06)]
    # sides down, then curve to bottom point
    side_end=t+(b-t)*0.52
    pts.append((r,side_end))
    for i in range(1,21):
        a=i/20
        x=r+(cx-r)*a
        y=side_end+(b-side_end)*math.sin(a*math.pi/2)
        pts.append((x,y))
    for i in range(1,21):
        a=i/20
        x=cx+(l-cx)*a
        y=b-(b-side_end)*(1-math.cos(a*math.pi/2))
        pts.append((x,y))
    return pts

def swat(size):
    W=size*SS; im=Image.new('RGBA',(W,W),(0,0,0,0)); d=ImageDraw.Draw(im)
    small=size<=24
    rim=W*(0.09 if small else 0.06)
    d.polygon(shield_path(W,0),fill=(232,182,40,255))           # gold rim
    d.polygon(shield_path(W,rim),fill=(22,34,64,255))           # navy face
    if not small:
        d.polygon(shield_path(W,rim*1.6),fill=(30,46,86,255))
    # rope down the middle
    cx=W*0.5
    lw=W*(0.11 if small else 0.065)
    top=W*0.36; bot=W*0.86
    d.line([(cx,top),(cx,bot)],fill=(245,245,245,255),width=int(lw))
    # grappling hook caught over the top of the badge: a short shank with
    # two prongs arching out and down like a "m" hooked over a ledge.
    hk=(220,224,232,255)
    hw=W*(0.11 if small else 0.075)
    crown=W*0.17
    d.line([(cx,crown),(cx,top+lw)],fill=hk,width=int(hw))
    pr=W*(0.15 if small else 0.14)
    for sgn in (-1,1):
        pts=[]
        for i in range(0,17):
            a=i/16*math.pi
            pts.append((cx+sgn*pr*(1-math.cos(a)), crown+pr*0.15 - pr*math.sin(a)*0.75 + (pr*0.55*(i/16)**2)))
        d.line(pts,fill=hk,width=int(hw),joint='curve')
        tip=pts[-1]
        # barbed tip pointing down
        d.polygon([(tip[0]-hw*0.75,tip[1]-hw*0.1),(tip[0]+hw*0.75,tip[1]-hw*0.1),(tip[0]+sgn*hw*0.1,tip[1]+hw*1.1)],fill=hk)
    d.ellipse([cx-hw*0.75,crown-hw*0.75,cx+hw*0.75,crown+hw*0.75],fill=hk)
    if not small:
        # a little climber silhouette on the rope
        s=W
        body=(250,250,250,255)
        hx,hy=cx-s*0.075,s*0.56
        d.ellipse([hx-s*0.045,hy-s*0.045,hx+s*0.045,hy+s*0.045],fill=body)
        d.line([(hx,hy+s*0.04),(hx+s*0.01,hy+s*0.17)],fill=body,width=int(s*0.055))
        d.line([(hx,hy+s*0.07),(cx,hy+s*0.02)],fill=body,width=int(s*0.03))
        d.line([(hx+s*0.01,hy+s*0.17),(cx,hy+s*0.25)],fill=body,width=int(s*0.035))
        d.line([(hx+s*0.01,hy+s*0.17),(hx-s*0.06,hy+s*0.26)],fill=body,width=int(s*0.035))
    return im.resize((size,size),Image.LANCZOS)

def demolition(size):
    W=size*SS; im=Image.new('RGBA',(W,W),(0,0,0,0)); d=ImageDraw.Draw(im)
    small=size<=24
    n=3
    stickW=W*0.20; gap=W*0.01
    total=n*stickW+(n-1)*gap
    x0=W*0.5-total/2
    top=W*0.36; bot=W*0.95
    for i in range(n):
        l=x0+i*(stickW+gap); r=l+stickW
        dy= -W*0.04 if i==1 else 0
        d.rounded_rectangle([l,top+dy,r,bot+dy*0.3],radius=stickW*0.25,fill=(200,30,30,255),outline=(90,10,10,255),width=int(W*0.02))
        if not small:
            d.rectangle([l+stickW*0.18,top+dy+W*0.03,l+stickW*0.36,bot-W*0.05],fill=(235,70,60,255))
    # tape bands
    for yb in ((0.52,0.60),(0.78,0.86)):
        d.rectangle([x0-W*0.015,W*yb[0],x0+total+W*0.015,W*yb[1]],fill=(40,40,40,255))
    # fuse from middle stick top, curling up-right
    fx,fy=W*0.5,top-W*0.04
    pts=[]
    for i in range(0,21):
        t=i/20
        pts.append((fx+W*0.28*t, fy-W*0.20*math.sin(t*math.pi*0.9)-W*0.02*t))
    d.line(pts,fill=(60,50,40,255),width=int(W*(0.06 if small else 0.04)),joint='curve')
    sx,sy=pts[-1]
    # spark
    R=W*(0.15 if small else 0.13)
    star=[]
    for k in range(16):
        a=k*math.pi/8
        rr=R if k%2==0 else R*0.45
        star.append((sx+rr*math.cos(a),sy+rr*math.sin(a)))
    d.polygon(star,fill=(255,170,20,255))
    d.ellipse([sx-R*0.35,sy-R*0.35,sx+R*0.35,sy+R*0.35],fill=(255,250,200,255))
    return im.resize((size,size),Image.LANCZOS)

for name,fn in (('Swat',swat),('Demolition',demolition)):
    imgs=[fn(s) for s in SIZES]
    big=imgs[-1]
    big.save(f'./{name}.ico',format='ICO',sizes=[(s,s) for s in SIZES],append_images=imgs[:-1])
    # preview sheet
    sheet=Image.new('RGBA',(sum(SIZES)+10*len(SIZES),260),(200,200,200,255))
    x=0
    for im in imgs:
        sheet.paste(im,(x,0),im); x+=im.width+10
    sheet.save(f'./{name}_preview.png')
