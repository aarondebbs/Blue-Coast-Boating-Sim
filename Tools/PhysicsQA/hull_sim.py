import math,sys
rho=1025;g=9.81
def ss(a,b,x):
    t=min(max((x-a)/(b-a),0),1);return t*t*(3-2*t)
DR=dict(Bowrider=19,Offshore=24,CenterConsole=23,CabinCruiser=15,JetBoat=12,RIB=22,DayCruiser=21,SportCruiser=19,Runabout=17)
def wet(za,zb,w):
    lo,hi=min(za,zb),max(za,zb)
    if w<=lo: return 0,0
    if w>=hi or hi-lo<1: return 1,(w-0.5*(lo+hi))/100
    return (w-lo)/(hi-lo),0.5*(w-lo)/100
def build(L,B,H,cat):
    HX,HY,HZ=L*50,B*50,H*50;NX=14;b0=DR[cat];P=[]
    hb=lambda t:HY*0.92*max(math.sqrt(max(1-min(max((t-0.5)/0.5,0),1)**2,0)),0.05)
    kz=lambda t:-HZ+HZ*1.15*ss(0.45,1,t)**2
    dr=lambda t:math.radians(b0+(52-b0)*ss(0.4,1,t))
    dx=2*HX/NX;Ab=0;Awp=0
    for i in range(NX):
        t=(i+.5)/NX;x=-HX+(i+.5)*dx;b=hb(t);k=kz(t);be=dr(t)
        cz=min(k+b*math.tan(be),HZ*0.85);sl=(kz(min(t+.01,1))-kz(max(t-.01,0)))/(0.02*2*HX);tb=max((cz-k)/max(b,1),0)
        # 2D: merge both sides: normal (sl,0,-1)-ish projected; keep vertical & x comps of V panel, side forces cancel
        n=[sl,tb,-1];m=math.sqrt(sum(c*c for c in n));n=[c/m for c in n]
        A=dx*b*math.sqrt(1+sl*sl+tb*tb)/1e4*2
        P.append(dict(x=x,za=k,zb=cz,zc=(k+cz)/2,n=n,A=A,side=False,t=t,i=i,b=b/100,tb=tb,dx=dx/100));Ab+=A;Awp+=dx*b/1e4*2
        if HZ-cz>2:
            fl=0.12+(0.45-0.12)*ss(0.5,1,t);n2=[sl*0.3,1,-fl];m=math.sqrt(sum(c*c for c in n2));n2=[c/m for c in n2]
            P.append(dict(x=x,za=cz,zb=HZ,zc=(cz+HZ)/2,n=n2,A=dx*(HZ-cz)/1e4*2,side=True,t=t))
    return P,Ab,Awp,HZ
def run(name,L,B,H,M,hp,top,cat,eng=1,LCG=0.12,VCG=0.35,CM=1.0,TD=4):
    P,Ab,Awp,HZ=build(L,B,H,cat)
    vol=lambda wz:sum(wet(p['za'],p['zb'],wz)[1]*p['A']*wet(p['za'],p['zb'],wz)[0]*max(-p['n'][2],0) for p in P)
    lo,hi=-HZ,HZ
    for _ in range(40):
        mid=(lo+hi)/2
        if vol(mid)<M/rho: lo=mid
        else: hi=mid
    draft=(lo+hi)/2+HZ
    Vt=top*0.5144;Thr=hp*745.7*0.55/Vt
    Re=Vt*L*.6/1.19e-6;Cf=0.075/(math.log10(Re)-2)**2+.0004;Rf=0.5*rho*Cf*Vt**2*Ab*.33;Rp=M*g*0.061
    fs=1;Cx=0
    K=rho*g*Awp;hd=2*0.22*math.sqrt(K*M)/(rho*Awp)
    Iy=M*((L)**2+(H)**2)/12
    cgx=-LCG*L; cgz=-VCG*HZ/100   # metres from box centre
    def sim(tow,Cx,fs,secs,trim_deg=4,load_ramp=3):
        z=-(-HZ/100+draft/100);w=0;th=0;q=0;u=(tow if tow is not True else Vt) if tow else 0;dt=1/60;log=[];drag=(0,0);acc=[0,0,0]
        for step in range(int(secs*60)):
            tt=step*dt;load=min(tt/load_ramp,1)
            FF=0;Fx=Fz=My=0;c,s_=math.cos(th),math.sin(th);Tw=0;vd=0
            tmp=[]
            for p in P:
                wz=lambda lx,lz: z*100+lx*s_+lz*c
                f,d=wet(wz(p['x'],p['za']),wz(p['x'],p['zb']),0.0)
                tmp.append((f*p['A'],d));Tw+=f*p['A']
            # moments taken about the CG
            gx=cgx*c-cgz*s_; gz=cgx*s_+cgz*c
            if Tw>0:
             for p,(Aw,d) in zip(P,tmp):
                if Aw<=0: continue
                lx,lz=p['x']/100,p['zc']/100
                px=lx*c-lz*s_-gx;pz=lx*s_+lz*c-gz
                nx_,nz_=p['n'][0],p['n'][2]
                Nx=nx_*c-nz_*s_;Nz=nx_*s_+nz_*c
                vx=u-q*pz;vz=w+q*px
                vn=vx*Nx+vz*Nz;vtx=vx-vn*Nx;vtz=vz-vn*Nz;ut=math.hypot(vtx,vtz)
                fx=-Nx*rho*g*d*Aw;fz=-Nz*rho*g*d*Aw;vd+=d*Aw*max(-Nz,0)
                cpa=(0.5*vn if vn>0 else 0)+hd
                C=rho*Aw*cpa;ms=M*Aw/Tw;Ce=min(C,0.7*ms/dt)
                fx-=Nx*Ce*vn;fz-=Nz*Ce*vn
                if ut>.05:
                    Re=max(ut*L*.5/1.19e-6,1e5);cf=0.075/(math.log10(Re)-2)**2+.0004
                    ff=min(0.5*rho*cf*ut*ut*Aw*fs,0.7*ms*ut/dt);fx-=vtx/ut*ff;fz-=vtz/ut*ff;FF+=vtx/ut*ff
                Fx+=fx;Fz+=fz;My+=px*fz-pz*fx
            # momentum (2D+t) planing force per bottom section, upstream = bow side
            bsec=[p for p in P if not p["side"]]
            mw=[]
            for p in bsec:
                lx=p['x']/100
                kzw=z*100+p['x']*s_+p['za']*c
                dk=max(-kzw/100,0)
                cc=min(math.pi/2*dk/max(p['tb'],0.05),p['b'])
                ma=rho*math.pi/2*cc*cc*CM
                nx_,nz_=p['n'][0],p['n'][2];Nx=nx_*c-nz_*s_;Nz=nx_*s_+nz_*c
                px=lx*c-(p['zc']/100)*s_-gx; pz=lx*s_+(p['zc']/100)*c-gz
                vx=u-q*pz;vz=w+q*px
                vn=vx*Nx+vz*Nz
                U=max(vx*c+vz*s_,0)
                mw.append((ma*vn,U,Nx,Nz,px,pz))
            for j in range(len(bsec)):
                up=mw[j+1][0] if j+1<len(bsec) else 0
                m0,U,Nx,Nz,px,pz=mw[j]
                F=U*(m0-up)
                F=max(F,-0.12*abs(F))
                fx=-Nx*F;fz=-Nz*F
                Fx+=fx;Fz+=fz;My+=px*fz-pz*fx
            Fn=abs(u)/math.sqrt(g*L);Cw=0.05*math.exp(-((Fn-.45)/.22)**2);sub=min(max(vd/(M/rho),0),1.5)
            if u: Fx-=math.copysign(Cx*u*u+M*g*Cw*sub,u)
            if tow:
                n_=step-(secs-5)*60
                if n_>=0:
                    acc[0]+=-Fx;acc[1]+=FF;acc[2]+=1
                drag=(acc[0]/max(acc[2],1),acc[1]/max(acc[2],1))
            else:
                sb=min(2.4,Vt/max(u,Vt*0.05));T=Thr*sb*load
                tr=math.radians(trim_deg);tx,tz=math.cos(th-tr)*T,math.sin(th-tr)*T
                lx,lz=-L/2,(-HZ/100+H*.12)
                ppx=lx*c-lz*s_-gx;ppz=lx*s_+lz*c-gz
                Fx+=tx;Fz+=tz;My+=ppx*tz-ppz*tx
                u+=Fx/M*dt
            Fz-=M*g
            w+=Fz/M*dt;q+=My/Iy*dt;th+=q*dt;z+=w*dt
            if step%120==0: log.append((round(tt),round(u/0.5144,1),round(math.degrees(th),1),round(z*100,0)))
        return u,th,drag,log,z
    # tow calibration
    fs=1.0
    for it in range(2):
        _,thT,(R,Rf),_,_=sim(True,0,fs,14)
        Ro=R-Rf
        if R>0.85*Thr:
            fs=max(0.2,min(fs*(0.85*Thr-Ro)/max(Rf,1),1.0))
        else: break
    _,thT,(R,Rf),_,_=sim(True,0,fs,14)
    Cx=max(Thr-R,0)/Vt**2
    u,th,_,log,z=sim(False,Cx,fs,60,trim_deg=TD)
    print(f"{name:14s} fs {fs:4.2f} towtrim {math.degrees(thT):4.1f} R/Thr {R/Thr:4.2f} rest draft {draft:5.1f}cm  top {u/0.5144:5.1f}kn (rated {top})  trim {math.degrees(th):4.1f}deg")
    for e in log[:8]: print("   t,kn,trim,z",e)


for a in [("Coastline23",7,2.55,1.3,2100,300,47,"Bowrider"),("Vortex32",9.8,2.5,1.3,3200,900,78,"Offshore"),("Interceptor44",13.4,2.7,1.45,6200,3000,105,"Offshore"),("Baltic46",14.2,4.4,3.4,17500,1400,30,"CabinCruiser"),("Gulf42",12.8,3.7,2.0,8600,1800,62,"CenterConsole")]:
    run(*a,LCG=0.15)
run("Coastline23",7,2.55,1.3,2100,300,47,"Bowrider",LCG=0.15,TD=12)
