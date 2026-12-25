/**
 *  Many Types of 1st order Filters
 *
 *  Copyright (C) 2006-2018 Teru Kamogashira
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program; if not, write to the Free Software
 *  Foundation, Inc., 59 Temple Place - Suite 330, Boston, MA 02111-1307, USA.
 */

class _FV3_(iir_1st)
{
 public:
  _FV3_(iir_1st)();
  void printconfig();
  void mute();
  _fv3_float_t get_A1(){return 1;}
  _fv3_float_t get_A2(){return a2;}
  _fv3_float_t get_B1(){return b1;}
  _fv3_float_t get_B2(){return b2;}
  void set_A2(_fv3_float_t v){a2=v;}
  void set_B1(_fv3_float_t v){b1=v;}
  void set_B2(_fv3_float_t v){b2=v;}
  
  void setCoefficients(_fv3_float_t _b1, _fv3_float_t _b2, _fv3_float_t _a2);

  void setLPF_BW(_fv3_float_t fc, _fv3_float_t fs);
  void setHPF_BW(_fv3_float_t fc, _fv3_float_t fs);

  void setLPF_A(_fv3_float_t fc, _fv3_float_t fs);
  void setHPF_A(_fv3_float_t fc, _fv3_float_t fs);
  void setLSF_A(_fv3_float_t f1, _fv3_float_t f2, _fv3_float_t fs);
  void setHSF_A(_fv3_float_t f1, _fv3_float_t f2, _fv3_float_t fs);
  void setHPFwLFS_A(_fv3_float_t fc, _fv3_float_t fs);
  void setLPF_C(_fv3_float_t fc, _fv3_float_t fs);
  void setHPF_C(_fv3_float_t fc, _fv3_float_t fs);

  void setPole(_fv3_float_t v);
  void setZero(_fv3_float_t v);
  void setPoleLPF(_fv3_float_t fc, _fv3_float_t fs);
  void setPoleHPF(_fv3_float_t fc, _fv3_float_t fs);
  void setZeroLPF(_fv3_float_t fc, _fv3_float_t fs);
  void setZeroHPF(_fv3_float_t fc, _fv3_float_t fs);
  
  inline _fv3_float_t process(_fv3_float_t input)
  {
    return this->processd1(input);
  }
  inline _fv3_float_t operator()(_fv3_float_t input){return this->process(input);}

  // Direct form I
  inline _fv3_float_t processd1(_fv3_float_t input)
  {
    _fv3_float_t output = input * b1 + y1;
    UNDENORMAL(output);
    y1 = output * a2 + input * b2;
    UNDENORMAL(y1);
    return output;
  }
  
 private:
  _FV3_(iir_1st)(const _FV3_(iir_1st)& x);
  _FV3_(iir_1st)& operator=(const _FV3_(iir_1st)& x);
  _fv3_float_t a2, b1, b2, y1;
};

class _FV3_(iir_lr2)
{
 public:
  void setLPF(_fv3_float_t fc, _fv3_float_t fs){ iir1.setLPF_BW(fc,fs); iir2.setLPF_BW(fc,fs); }
  void setHPF(_fv3_float_t fc, _fv3_float_t fs){ iir1.setHPF_BW(fc,fs); iir2.setHPF_BW(fc,fs); }

  inline _fv3_float_t process(_fv3_float_t input){ return iir2(iir1(input)); }
  inline _fv3_float_t operator()(_fv3_float_t input){ return this->process(input); }

 private:
  _FV3_(iir_lr2)(const _FV3_(iir_lr2)& x );
  _FV3_(iir_lr2)& operator=(const _FV3_(iir_lr2)& x);
  _FV3_(iir_1st) iir1, iir2;
};

class _FV3_(efilter)
{
public:
  _FV3_(efilter)();
  inline _fv3_float_t processL(_fv3_float_t input)
  {
    return lpfL.process(hpfL.process(input*(-1)));
  }
  inline _fv3_float_t processR(_fv3_float_t input)
  {
    return lpfR.process(hpfR.process(input*(-1)));
  }
  void setLPF(_fv3_float_t val);
  _fv3_float_t getLPF();
  void setHPF(_fv3_float_t val);
  _fv3_float_t getHPF();
  void mute();
  
private:
  _FV3_(efilter)(const _FV3_(efilter)& x );
  _FV3_(efilter)& operator=(const _FV3_(efilter)& x);
  _FV3_(iir_1st) lpfL, lpfR, hpfL, hpfR;
  _fv3_float_t pole, zero;
};

class _FV3_(dccut)
{
 public:
  _FV3_(dccut)();

  inline _fv3_float_t process(_fv3_float_t input)
  {
    return this->processd1(input);
  }
  inline _fv3_float_t operator()(_fv3_float_t input){return this->process(input);}

  inline _fv3_float_t processp(_fv3_float_t input)
  {
    // if you want precisely normalized signals,
    // the input signals should be *(1+gain)/2.
    return this->processd1(input*(1.+gain)/2.);
  }

  // Direct form I
  inline _fv3_float_t processd1(_fv3_float_t input)
  {
    _fv3_float_t output = input;
    output -= y1; y1 = input;
    output += gain * y2; y2 = output;
    UNDENORMAL(output);
    return output;
  }
  
  void mute();
  void seta(_fv3_float_t val);
  _fv3_float_t geta();
  void setCutOnFreq(_fv3_float_t fc, _fv3_float_t fs);
  _fv3_float_t getCutOnFreq();
  _fv3_float_t getCutOnFreq(_fv3_float_t fs);

 private:
  _FV3_(dccut)(const _FV3_(dccut)& x);
  _FV3_(dccut)& operator=(const _FV3_(dccut)& x);  
  _fv3_float_t gain, y1, y2;
};

class _FV3_(lfo)
{
 public:
  _FV3_(lfo)(){ setRCount(FV3_LFO_RCOUNT); mute(); }
  inline _fv3_float_t processarc()
  {
    _fv3_float_t out = im;
    _fv3_float_t new_re = re*arc_re - im*arc_im;
    _fv3_float_t new_im = re*arc_im + im*arc_re;
    UNDENORMAL(new_re); UNDENORMAL(new_im);
    re = new_re; im = new_im;
    if(count++ > count_max)
      {
	count = 0;
	_fv3_float_t arc_r = std::sqrt(re*re + im*im);
	UNDENORMAL(arc_r);
	re /= arc_r; im /= arc_r;
      }
    LIMIT_PLUSMINUS_ONE(out);
    return out;
  }
  inline _fv3_float_t process(_fv3_float_t input){ return this->process()*input; }
  inline _fv3_float_t operator()(_fv3_float_t input){ return this->process()*input; }
  inline _fv3_float_t process(){ return this->processarc(); }
  inline _fv3_float_t operator()(){ return this->processarc(); }

  void mute(){ re = 1; im = 0; count = 0; }
  void setFreq(_fv3_float_t freq, _fv3_float_t fs){setFreq(freq/fs);}
  void setFreq(_fv3_float_t fc){ s_fc = fc; _fv3_float_t theta = 2.*M_PI*fc; arc_re = std::cos(theta); arc_im = std::sin(theta); }
  void setRCount(long v){if(v>0)count_max=v;}

 private:
  _FV3_(lfo)(const _FV3_(lfo)& x);
  _FV3_(lfo)& operator=(const _FV3_(lfo)& x);
  _fv3_float_t s_fc, re, im, arc_re, arc_im;
  long count_max, count;
};

class _FV3_(ahdsr)
{
 public:
  _FV3_(ahdsr)();
  _fv3_float_t process(_fv3_float_t input);
  inline _fv3_float_t operator()(_fv3_float_t input){ return this->process(input); }
  inline _fv3_float_t process(){ return this->process(1); }
  inline _fv3_float_t operator()(){ return this->process(1); }
  void setRAHDSR(long samples, _fv3_float_t _attack, _fv3_float_t _hold, _fv3_float_t _decay, _fv3_float_t _sustain, _fv3_float_t _release);
  void setLoopMode(bool mode);
  void mute(){init();}
  void init();

 private:
  _FV3_(ahdsr)(const _FV3_(ahdsr)& x);
  _FV3_(ahdsr)& operator=(const _FV3_(ahdsr)& x);
  _fv3_float_t Attack, Hold, Decay, Sustain, Release, sustainLevel;
  long count, countTotal, attack, hold, decay, sustain, release;
  bool loopMode;
};

class _FV3_(noisegen_pink_frac)
{
 public:
  _FV3_(noisegen_pink_frac)()
  {
    setParams(FV3_NOISEGEN_PINK_FRACTAL_1_DEFAULT_HURST_CONST, FV3_NOISEGEN_PINK_FRACTAL_1_DEFAULT_BUFSIZE);
  }

  /**
   * Set the pink noise parameters. Allocates and makes the first buffer: not for the audio thread.
   * @param[in] param1 The Hurst constant, between 0 and 0.9999 (fractal dimension).
   * @param[in] length The fractal noise generator size will be 2^length.
   */
  void setParams(_fv3_float_t param1, long length)
  {
    pfn1_param = param1;
    pfn1_length = (1<<length);
    pfn1_slot[0].alloc(pfn1_length, 1);
    pfn1_slot[1].alloc(pfn1_length, 1);
    pfn1_seed = 0x2545F491u;
    pfn1_current = 0;
    startNext();
    while(!pfn1_done) stepNext();
    pfn1_current = 1; // the buffer just made plays; the other is made while it does
    startNext();
    pfn1_count = pfn1_length;
    pfn1_work = 0;
  }

  /** The noise is a modulation source, not a sound: there is no tail to clear, so it runs on. */
  void mute(){}

  /** @return how many midpoints the last process() computed: at most one (the next buffer is made a sample at a time). */
  long lastWork() const { return pfn1_work; }

  inline _fv3_float_t process()
  {
    if(pfn1_count == 0)
      {
	while(!pfn1_done) stepNext(); // already done: it takes as many samples to make as to play
	pfn1_current = 1 - pfn1_current;
	startNext();
	pfn1_count = pfn1_length;
      }
    pfn1_count --;
    const _fv3_float_t out = pfn1_slot[1 - pfn1_current].L[pfn1_length - (pfn1_count+1)];
    pfn1_work = pfn1_done ? 0 : 1;
    stepNext();
    return out;
  }
  inline _fv3_float_t operator()(){ return this->process(); }
  inline _fv3_float_t process(_fv3_float_t input){ return this->process()*input; }
  inline _fv3_float_t operator()(_fv3_float_t input){ return this->process()*input; }
  
 private:
  _FV3_(noisegen_pink_frac)(const _FV3_(noisegen_pink_frac)& x);
  _FV3_(noisegen_pink_frac)& operator=(const _FV3_(noisegen_pink_frac)& x);

  /** @return a number in [0, 1) from this generator's own state (xorshift32): no global state, the same every run. */
  inline _fv3_float_t uniform()
  {
    pfn1_seed ^= pfn1_seed << 13;
    pfn1_seed ^= pfn1_seed >> 17;
    pfn1_seed ^= pfn1_seed << 5;
    return (_fv3_float_t)(pfn1_seed >> 8) * (_fv3_float_t)(1.0 / 16777216.0);
  }

  /** Begin the next buffer, the one that does not play (see stepNext). */
  void startNext()
  {
    pfn1_l = pfn1_length;
    pfn1_c = 0;
    pfn1_r = 2.0 * (pfn1_param*pfn1_param) + 0.3;
    pfn1_slot[pfn1_current].L[0] = 0;
    pfn1_done = false;
  }

  /**
   * One midpoint of the next buffer: the fractal pattern by the Midpoint Displacement Method (based on the
   * tap-plugins), made a point at a time. A buffer of N points takes N - 1 midpoints, one for each sample the
   * other buffer plays, so no call computes more than one. The same pattern as making it all at once, from
   * this generator's own random numbers instead of rand(), which is a global state shared by every instance
   * (and a lock on some systems), and a buffer at once took 250 us on the audio thread.
   * The buffer is N long, a power of 2; the Hurst constant is between 0 and 0.9999.
   */
  inline void stepNext()
  {
    if(pfn1_done) return;
    _fv3_float_t * v = pfn1_slot[pfn1_current].L;
    const long at = pfn1_c*pfn1_l + pfn1_l/2;
    v[at] = (v[pfn1_c*pfn1_l] + v[((pfn1_c+1) * pfn1_l) % pfn1_length]) / 2.0
      + 2.0 * pfn1_r * (uniform() - 0.5);
    if(v[at] < -1.) v[at] = -1.;
    if(v[at] >  1.) v[at] =  1.;
    if(++pfn1_c >= pfn1_length / pfn1_l)
      {
	pfn1_c = 0;
	pfn1_l /= 2;
	pfn1_r /= std::pow((_fv3_float_t)2., pfn1_param);
	if(pfn1_l <= 1) pfn1_done = true;
      }
  }
  
  _fv3_float_t pfn1_param, pfn1_r;
  long pfn1_length, pfn1_count, pfn1_l, pfn1_c, pfn1_work;
  int pfn1_current; // the buffer being made; the other one plays
  bool pfn1_done;
  unsigned int pfn1_seed;
  _FV3_(slot) pfn1_slot[2];
};

class _FV3_(noisegen_gaussian_white_noise_1)
{
 public:
  _FV3_(noisegen_gaussian_white_noise_1)(){ mute(); }
  void mute(){ gwn1_pass = false; gwn1_y2 = 0; }
  inline _fv3_float_t process()
  {
    // http://www.musicdsp.org/archive.php?classid=1#109
    _fv3_float_t x1, x2, w, y1;
    if(gwn1_pass) y1 = gwn1_y2;
    else 
      {
	do
	  {
	    x1 = 2.0 * ((_fv3_float_t)std::rand() / (_fv3_float_t) RAND_MAX) - 1.0;
	    x2 = 2.0 * ((_fv3_float_t)std::rand() / (_fv3_float_t) RAND_MAX) - 1.0;
	    w = x1 * x1 + x2 * x2;
	  } while(w >= 1.0f);
	w = std::sqrt (-2.0 * std::log (w) / w);
	y1 = x1 * w;
	gwn1_y2 = x2 * w;
      }
    gwn1_pass = !gwn1_pass;
    return y1;
  }
  inline _fv3_float_t operator()(){ return this->process(); }
  inline _fv3_float_t process(_fv3_float_t input){ return this->process()*input; }
  inline _fv3_float_t operator()(_fv3_float_t input){ return this->process()*input; }
  
 private:
  _FV3_(noisegen_gaussian_white_noise_1)(const _FV3_(noisegen_gaussian_white_noise_1)& x);
  _FV3_(noisegen_gaussian_white_noise_1)& operator=(const _FV3_(noisegen_gaussian_white_noise_1)& x);
  _fv3_float_t gwn1_y2; bool gwn1_pass;
};

class _FV3_(noisegen_gaussian_white_noise_2)
{
 public:
  inline _fv3_float_t process()
  {
    // http://www.musicdsp.org/archive.php?classid=1#113
    _fv3_float_t R1 = (_fv3_float_t)std::rand() / (_fv3_float_t)RAND_MAX;
    _fv3_float_t R2 = (_fv3_float_t)std::rand() / (_fv3_float_t)RAND_MAX;
    return (_fv3_float_t)std::sqrt(-2.0*std::log(R1))*std::cos(2.0*M_PI*R2);
  }
  inline _fv3_float_t operator()(){ return this->process(); }
  inline _fv3_float_t process(_fv3_float_t input){ return this->process()*input; }
  inline _fv3_float_t operator()(_fv3_float_t input){ return this->process()*input; }

 private:
  _FV3_(noisegen_gaussian_white_noise_2)(const _FV3_(noisegen_gaussian_white_noise_2)& x);
  _FV3_(noisegen_gaussian_white_noise_2)& operator=(const _FV3_(noisegen_gaussian_white_noise_2)& x);
};

class _FV3_(noisegen_gaussian_white_noise_3)
{
 public:
  _FV3_(noisegen_gaussian_white_noise_3)(){ setParam(FV3_NOISEGEN_GAUSSIAN_WHITE_3_DEFAULT_PRECISION); }
  void setParam(long prec)
  {
    long q = prec;
    _fv3_float_t c1 = (1 << q) - 1;
    gwn3_c2 = ((long)(c1 / 3)) + 1;
    gwn3_c3 = 1. / c1;
  }
  
  inline _fv3_float_t process()
  {
    // http://www.musicdsp.org/archive.php?classid=0#129
    // http://www.musicdsp.org/archive.php?classid=1#168
    // This algorithm (adapted from "Natur als fraktale Grafik" by Reinhard Scholl) implements a generation method for gaussian
    // distributed random numbers with mean=0 and variance=1 (standard gaussian distribution) mapped to the range of
    // -1 to +1 with the maximum at 0.
    // For only positive results you might abs() the return value. The q variable defines the precision, with q=15 the smallest
    // distance between two numbers will be 1/(2^q div 3)=1/10922 which usually gives good results.
    // Note: the random() function used is the standard random function from Delphi/Pascal that produces *linear*
    // distributed numbers from 0 to parameter-1, the equivalent C function is probably rand().
    _fv3_float_t random = ((_fv3_float_t)std::rand() / (_fv3_float_t)(RAND_MAX));
    return (2. * ((random * gwn3_c2) + (random * gwn3_c2) + (random * gwn3_c2)) - 3. * (gwn3_c2 - 1.)) * gwn3_c3;
  }
  inline _fv3_float_t operator()(){ return this->process(); }
  inline _fv3_float_t process(_fv3_float_t input){ return this->process()*input; }
  inline _fv3_float_t operator()(_fv3_float_t input){ return this->process()*input; }

 private:
  _FV3_(noisegen_gaussian_white_noise_3)(const _FV3_(noisegen_gaussian_white_noise_3)& x);
  _FV3_(noisegen_gaussian_white_noise_3)& operator=(const _FV3_(noisegen_gaussian_white_noise_3)& x);
  _fv3_float_t gwn3_c2, gwn3_c3;
};
