#include "dsp/Halfband.h"
#include <cstdio>
#include <cmath>
#include <complex>
#include <vector>
using namespace peq;
int main(){ for(double fs:{44100.,48000.,96000.}){ Halfband2x up,dn; up.setup(fs,0.4535*fs); dn.setup(fs,0.4535*fs);
 int N=1<<16; std::vector<double> x(N,0),u(2*N),y(N); x[0]=1; up.upsample(x.data(),u.data(),N);
 // image rejection: response of upsampler at hi-rate freq fs - f
 double worstImg=-999, worstFlat=0;
 dn.downsample(u.data(),y.data(),N);
 for(int j=0;j<300;++j){ double f=20*std::pow(1000.,j/299.); if(f>0.4535*fs) break;
   std::complex<double> H=0,I=0,Y=0; for(int n=0;n<2*N;++n){ H+=u[n]*std::polar(1.,-2*M_PI*f*n/(2*fs)); I+=u[n]*std::polar(1.,-2*M_PI*(fs-f)*n/(2*fs)); }
   for(int n=0;n<N;++n) Y+=y[n]*std::polar(1.,-2*M_PI*f*n/fs);
   worstImg=std::max(worstImg,20*std::log10(std::abs(I)/std::abs(H))); worstFlat=std::max(worstFlat,std::abs(20*std::log10(std::abs(Y))));}
 std::printf("fs %g coefs %d image %g dB (near edge) flat %g dB\n",fs,up.numCoefs(),worstImg,worstFlat);
 // image rejection away from edge (f<=18k)
}}
