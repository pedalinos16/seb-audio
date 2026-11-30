#include "dsp/FirHalfband.h"
#include <cstdio>
#include <cmath>
#include <complex>
#include <vector>
using namespace peq;
int main(){ for(double fs:{44100.,48000.,96000.}){ FirHalfband2x hb; hb.setup(fs,0.4535*fs,100); FirHalfband2x hb2; hb2.setup(2*fs,0.4535*fs,100);
 int N=1<<14; std::vector<double> x(N,0),u(2*N),u2(4*N),d2(2*N),y(N); x[0]=1;
 hb.upsample(x.data(),u.data(),N); hb2.upsample(u.data(),u2.data(),2*N); hb2.downsample(u2.data(),d2.data(),2*N); hb.downsample(d2.data(),y.data(),N);
 double lat=hb.pairLatencyBase()+hb2.pairLatencyBase()/2; double wm=0,wp=0, img=-999;
 for(int j=0;j<200;++j){double f=20*std::pow(1000.,j/199.); if(f>0.4535*fs)break; std::complex<double> Y=0; for(int n=0;n<N;++n) Y+=y[n]*std::polar(1.,-2*M_PI*f*n/fs);
  Y*=std::polar(1.,2*M_PI*f*lat/fs); wm=std::max(wm,std::abs(20*std::log10(std::abs(Y)))); wp=std::max(wp,std::abs(std::arg(Y))*180/M_PI);
  std::complex<double> I=0; for(int n=0;n<2*N;++n) I+=u[n]*std::polar(1.,-2*M_PI*(fs-f)*n/(2*fs)); img=std::max(img,20*std::log10(std::abs(I)/2+1e-30)); }
 std::printf("fs %g taps %d/%d latency %.2f base samples (%.2f ms) mag %.5f dB phase %.4f deg image %.1f dB\n",fs,hb.taps(),hb2.taps(),lat,lat/fs*1000,wm,wp,img);}}
