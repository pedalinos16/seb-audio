import numpy as np
def Hs(num,den,f):
    s=2j*np.pi*f; return np.polyval(num,s)/np.polyval(den,s)
def bell(f0,G,Q):
    A=10**(G/40); w=2*np.pi*f0; return [1,w*A/Q,w*w],[1,w/(A*Q),w*w]
def lowshelf(f0,G,Q):
    A=10**(G/40); w=2*np.pi*f0; return [A,A*np.sqrt(A)/Q*w,A*A*w*w],[A,np.sqrt(A)/Q*w,w*w]
def poles_ii(den,fs):
    r=np.roots(den); z=np.exp(r/fs)
    if len(z)==1: return np.array([1,-z[0].real,0.0])
    return np.array([1,-(z[0]+z[1]).real,(z[0]*z[1]).real])
def mag2(p,w):
    lg,lk,a,b,c=p; g=np.exp(lg); k=np.exp(lk); t=np.tan(w/2)/g; u=t*t
    return ((c-a*u)**2+(b*t)**2)/((1-u)**2+(k*t)**2)
def fitnum(den,fs,w,T):
    a=poles_ii(den,fs); a1,a2=a[1],a[2]
    g=np.sqrt((1+a1+a2)/(1-a1+a2)); k=(2-2*a2)/((1-a1+a2)*g)
    t=np.tan(w/2)/g; u=t*t; D=(1-u)**2+(k*t)**2
    M=np.stack([np.ones_like(u),u,u*u],1); y=T*D; wt=1/y
    c0,c1,c2=np.linalg.lstsq(M*wt[:,None],y*wt,rcond=None)[0]
    A=np.sqrt(max(c2,0)); C=np.sqrt(max(c0,0)); B=np.sqrt(max(c1+2*A*C,0))
    return np.array([np.log(g),np.log(k),A,B,C])
def run(fs,fns,fit,fmax=20000):
  f=np.geomspace(20,20000,2000); W=2*np.pi*f/fs
  for name,fn in fns:
    tab={}
    for f0 in [10,20,100,1000,3000,5000,10000,15000,18000,20000,25000,30000]:
      m=(0,)
      for G in [-30,-12,-3,3,6,12,30]:
        for Q in [0.025,0.1,0.3,0.707,1,4,10,40]:
          num,den=fn(f0,G,Q)
          fg=np.geomspace(10,min(fmax,0.45*fs),64); wg=2*np.pi*fg/fs
          p=fit(den,fs,wg,np.abs(Hs(num,den,fg))**2)
          e=np.max(np.abs(10*np.log10(mag2(p,W)/np.abs(Hs(num,den,f))**2)))
          m=max(m,(round(float(e),3),G,Q))
      tab[f0]=m
    print(name,fs,tab)
