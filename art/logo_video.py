# Makes the logo's video from a clip: a soft start, 4 seconds, a fade out.  logo_video.py IN.mp4 OUT.mp4
import subprocess,sys,numpy as np
V,O=sys.argv[1:3]
W,H,N,F=1280,720,96,24
r=subprocess.Popen(['ffmpeg','-v','error','-i',V,'-t','4','-f','rawvideo','-pix_fmt','rgb24','-'],stdout=subprocess.PIPE)
w=subprocess.Popen(['ffmpeg','-v','error','-y','-f','rawvideo','-pix_fmt','rgb24','-s',f'{W}x{H}','-r',str(F),'-i','-','-i',V,'-map','0:v','-map','1:a','-t','4',
 '-af','volume=-3dB,afade=t=in:st=0:d=1.5:curve=qsin,afade=t=in:st=0:d=0.9:curve=tri,afade=t=out:st=2.9:d=1.05:curve=tri',
 '-c:v','libx264','-crf','14','-preset','slow','-pix_fmt','yuv420p','-colorspace','bt709','-color_primaries','bt709','-color_trc','bt709','-vf','scale=out_color_matrix=bt709','-c:a','aac','-b:a','192k','-movflags','+faststart',O],stdin=subprocess.PIPE)
y,x=np.mgrid[0:H,0:W]; d=np.hypot(x-W/2,y-H/2).astype('f4'); rng=np.random.default_rng(1)
ss=lambda v:(lambda c:c*c*(3-2*c))(np.clip(v,0,1))
for i in range(N):
    b=r.stdout.read(W*H*3)
    if len(b)<W*H*3: break
    a=np.frombuffer(b,'u1').reshape(H,W,3).astype('f4'); t=i/F
    if t<1.25:
        k=ss(t/1.25); R=30+1100*k**1.6                       # a glow that widens from the middle
        m=np.exp(-(d/R)**2)[...,None]; m=m+(1-m)*k
        tint=np.array([k**.75,k**1.35,k**.45],'f4')           # violet first, white last
        a=a*m*tint
    if t>3.15: a=a*(1-ss((t-3.15)/.78))
    a+=rng.random(a.shape,dtype='f4')-.5 if a.max()>1 else 0  # against banding
    w.stdin.write(np.clip(a+.5,0,255).astype('u1').tobytes())
w.stdin.close(); r.stdout.close(); print(w.wait())
