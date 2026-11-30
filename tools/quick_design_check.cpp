#include "dsp/SectionDesign.h"
#include <cstdio>
#include <cmath>
using namespace peq;
int main(){ double worst=0; BandType ts[]={BandType::Bell,BandType::LowShelf,BandType::HighShelf,BandType::LowCut,BandType::HighCut,BandType::TiltShelf};
 for(auto t:ts) for(double f0:{30.,1000.,10000.,15000.,20000.}) for(double G:{-30.,-12.,12.,30.}) for(double q:{0.3,1.,4.}) for(int sl:{6,12,24,48}){
  BandParams p; p.type=t; p.freq=f0; p.gainDb=G; p.q=q; p.slopeDbPerOct=sl; AnalogSection s[8]; int n=designAnalog(p,s); SvfCoeffs c[8];
  for(int i=0;i<n;++i)c[i]=designSection(s[i],176400);
  for(int j=0;j<200;++j){double f=20*std::pow(1000.,j/199.); auto ha=evalBandAnalog(p,f); std::complex<double> hd=1; for(int i=0;i<n;++i)hd*=evalSvf(c[i],f,176400);
   if(std::abs(ha)<1e-3) continue; double e=std::abs(20*std::log10(std::abs(hd)/std::abs(ha))); if(e>worst){worst=e; std::printf("%d f0=%g G=%g q=%g sl=%d f=%g err=%g\n",(int)t,f0,G,q,sl,f,e);} }}
 std::printf("worst %g\n",worst);}
