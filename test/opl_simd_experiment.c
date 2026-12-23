/* Standalone reference, sparse-render regression and experimental AVX2
 * stable-envelope synthesis, AVX-512 transition and mask regression.
 * Not linked into the library.
 * gcc -O3 -std=gnu23 -Iinclude test/opl_simd_experiment.c -lm -o opl-simd-experiment
 */
#define EASTWOOD_OPL_TEST_HOOK 1
#include "../src/adl/fmopl.c"
#include <time.h>

typedef void (*Render)(FM_OPL*,INT16*,int);

/* Original sample-major loop. Never call the optimized entry point
 * from this oracle, including for rhythm and short blocks. */
static void referenceRender(FM_OPL *chip,INT16 *buffer,int length)
{
    UINT32 am=chip->amsCnt,vib=chip->vibCnt;
    const int rhythm=chip->rythm&0x20;
    select_legacy_render_cache(chip);
    for(int i=0;i<length;++i) {
        const OPLModulation lfo=sample_modulation(&am,&vib);
        outd[0]=0;
        render_fm_channels(chip,rhythm,lfo);
        buffer[i]=Limit(outd[0],OPL_MAXOUT,OPL_MINOUT)>>OPL_OUTSB;
    }
    chip->amsCnt=am;chip->vibCnt=vib;
}

#if (defined(__GNUC__) || defined(__clang__)) && (defined(__i386__) || defined(__x86_64__)) && !defined(_MSC_VER)
#define OPL_EXPERIMENT_AVX2 1
#include <immintrin.h>

/* Private experimental index table preserves the emulator's exact
 * waveform selection and level table, without changing FM_OPL's ABI. */
static INT32 waveOffsets[4*SIN_ENT];
static unsigned stableBlocks;
static void initWaveOffsets(void)
{
    for(int i=0;i<4*SIN_ENT;++i)
        waveOffsets[i]=(INT32)(shared_tables->waveforms[i]-shared_tables->total_level);
}

static int stableSlot(const OPL_SLOT *slot)
{
    return !slot->ams && !slot->vib && slot->evs==0 &&
        slot->evc>=0 && slot->evc<=EG_OFF && slot->evc<slot->eve &&
        slot->TLL>=0 && slot->TLL<=TL_MAX;
}

/* Stable operators need no envelope state changes. FB=0 has no
 * inter-sample phase feedback. The phase arithmetic is unsigned modulo
 * 2^32, and the two gathers are exactly the original pointer lookup. */
__attribute__((target("avx2"),always_inline))
static inline __m256i stableOperator(OPL_SLOT* slot,__m256i modulation)
{
    const int env=slot->TLL+ENV_CURVE[slot->evc>>ENV_BITS];
    if(env>=EG_ENT-1)return _mm256_setzero_si256();
    const __m256i phase=_mm256_add_epi32(_mm256_set1_epi32((int)slot->Cnt),
        _mm256_mullo_epi32(_mm256_set1_epi32((int)slot->Incr),_mm256_setr_epi32(1,2,3,4,5,6,7,8)));
    slot->Cnt+=8u*slot->Incr;
    const __m256i index=_mm256_and_si256(_mm256_srli_epi32(_mm256_add_epi32(phase,modulation),13),
        _mm256_set1_epi32(SIN_ENT-1));
    const INT32* offsets=waveOffsets+(slot->wavetable-shared_tables->waveforms);
    const __m256i level=_mm256_i32gather_epi32(offsets,index,4);
    return _mm256_i32gather_epi32(shared_tables->total_level+env,level,4);
}

__attribute__((target("avx2"),noinline))
static void renderBlock(FM_OPL* chip,INT16* buffer,int length)
{
    if (chip->rythm&0x20) {
        YM3812UpdateOne(chip,buffer,length);
        return;
    }
    select_legacy_render_cache(chip);
    UINT32 am=chip->amsCnt,vib=chip->vibCnt;
    for (;length>=8;length-=8,buffer+=8) {
        OPLModulation lfo[8];
        for (int j=0;j<8;++j) lfo[j]=sample_modulation(&am,&vib);
        __m256i sum=_mm256_setzero_si256();
        for (int c=0;c<9;++c) {
            OPL_CH* ch=&chip->P_CH[c];
            if(finished_melodic_slot(&ch->SLOT[0]) && finished_melodic_slot(&ch->SLOT[1])) {
                ch->op1_out[0]=ch->op1_out[1]=feedback2=0;
                continue;
            }
            if(!ch->FB && stableSlot(&ch->SLOT[0]) && stableSlot(&ch->SLOT[1])) {
                ++stableBlocks;
                const __m256i zero=_mm256_setzero_si256();
                const int env=ch->SLOT[0].TLL+ENV_CURVE[ch->SLOT[0].evc>>ENV_BITS];
                if(env>=EG_ENT-1)ch->op1_out[0]=ch->op1_out[1]=0;
                const __m256i mod=stableOperator(&ch->SLOT[0],zero);
                const __m256i car=stableOperator(&ch->SLOT[1],ch->CON?zero:mod);
                sum=_mm256_add_epi32(sum,ch->CON?_mm256_add_epi32(mod,car):car);
                feedback2=ch->CON?0:_mm256_extract_epi32(mod,7);
            } else {
                INT32 contribution[8];
                for (int j=0;j<8;++j) {
                    outd[0]=0;
                    OPL_CALC_CH(ch,lfo[j]);
                    contribution[j]=outd[0];
                }
                sum=_mm256_add_epi32(sum,_mm256_loadu_si256((const __m256i*)contribution));
            }
        }
        outd[0]=_mm256_extract_epi32(sum,7);
        sum=_mm256_max_epi32(_mm256_set1_epi32(OPL_MINOUT),_mm256_min_epi32(sum,_mm256_set1_epi32(OPL_MAXOUT)));
        sum=_mm256_srai_epi32(sum,OPL_OUTSB);
        const __m128i packed=_mm_packs_epi32(_mm256_castsi256_si128(sum),_mm256_extracti128_si256(sum,1));
        _mm_storeu_si128((__m128i*)buffer,packed);
    }
    chip->amsCnt=am;chip->vibCnt=vib;
    if (length) YM3812UpdateOne(chip,buffer,length);
}
#endif

static void writeReg(FM_OPL* chip,int reg,int value)
{
    OPLWrite(chip,0,reg);OPLWrite(chip,1,value);
}

static void patch(FM_OPL* chip,int voices,unsigned seed)
{
    static const int slots[9]={0,1,2,8,9,10,16,17,18};
    writeReg(chip,1,0x20);
    writeReg(chip,0xbd,(seed&3)<<6);
    for(int c=0;c<9;++c) {
        const int slot=slots[c];
        for (int i=0;i<2;++i) {
            const int s=slot+3*i;
            writeReg(chip,0x20+s,seed>=16 && seed<48?0x21:0x21|((seed+c+i)&3)*0x40);
            writeReg(chip,0x40+s,(seed+c*3+i*2)&15);
            writeReg(chip,0x60+s,seed>=32?0x84+((seed+c)&3):seed>=16?0xff:0xf2+((seed+c)&3));
            writeReg(chip,0x80+s,seed>=32?0x48+((seed+c)&3):seed>=16?0x17:0x37+((seed+c)&3));
            writeReg(chip,0xe0+s,(seed+c+i)&3);
        }
        writeReg(chip,0xc0+c,seed>=16 && (seed<64 || seed==88)?(seed+c)&1:(seed+c*3)&15);
        writeReg(chip,0xa0+c,0xa0+c*9);
        writeReg(chip,0xb0+c,(c<voices?0x20:0)|0x0e);
    }
}

static void sustainBass(FM_OPL *chip, unsigned silent)
{
    for (int i = 0; i < 2; ++i) {
        OPL_SLOT *slot = &chip->P_CH[6].SLOT[i];
        slot->evc = (silent & (1u << i)) ? EG_OFF : EG_DST;
        slot->eve = EG_OFF + 1;
        slot->evs = 0;
        slot->Cnt = 0xfffffff1u;
    }
}

static int sameState(const FM_OPL* a,const FM_OPL* b)
{
    if(a->amsCnt!=b->amsCnt || a->vibCnt!=b->vibCnt ||
        ((const OPLState*)a)->noise!=((const OPLState*)b)->noise ||
        ((const OPLState*)a)->noise_phase!=((const OPLState*)b)->noise_phase)return 0;
    for(int c=0;c<9;++c) {
        if(memcmp(a->P_CH[c].op1_out,b->P_CH[c].op1_out,sizeof(a->P_CH[c].op1_out)))return 0;
        for(int i=0;i<2;++i) {
            const OPL_SLOT *x=&a->P_CH[c].SLOT[i],*y=&b->P_CH[c].SLOT[i];
            if(x->Cnt!=y->Cnt || x->evc!=y->evc || x->eve!=y->eve || x->evs!=y->evs || x->evm!=y->evm)return 0;
        }
    }
    return 1;
}

static int parity(Render fn)
{
    static const int rates[]={8000,16000,44100,48000,96000};
    static const int sizes[]={1,2,7,8,9,15,16,17,31,32,33,63,64,65,79,127,128,129,511,512,513};
    INT16 a[515],b[515];
    for(unsigned r=0;r<sizeof rates/sizeof rates[0];++r)
        for(unsigned seed=0;seed<80;++seed) {
            FM_OPL *x=OPLCreate(OPL_TYPE_YM3812,3579545,rates[r]),*y=OPLCreate(OPL_TYPE_YM3812,3579545,rates[r]);
            if(!x||!y)return 0;
            patch(x,seed%10,seed);patch(y,seed%10,seed);
#ifdef OPL_EXPERIMENT_AVX2
            initWaveOffsets();
#endif
            /* All-silent block, including wraparound in both counters. */
            if(seed==0) {
                referenceRender(x,a,32);fn(y,b,32);
                if(memcmp(a,b,32*sizeof(*a))||!sameState(x,y))return 0;
                for(int c=0;c<9;++c)
                    if(!finished_melodic_slot(&x->P_CH[c].SLOT[0]) ||
                       !finished_melodic_slot(&x->P_CH[c].SLOT[1]))return 0;
                x->amsCnt=y->amsCnt=(INT32)0xfffffff1u;
                x->vibCnt=y->vibCnt=(INT32)0xffffffe1u;
                x->P_CH[8].op1_out[0]=y->P_CH[8].op1_out[0]=123;
                x->P_CH[8].op1_out[1]=y->P_CH[8].op1_out[1]=-456;
                referenceRender(x,a,513);fn(y,b,513);
                if(memcmp(a,b,513*sizeof(*a))||!sameState(x,y))return 0;
            }
            for(unsigned k=0;k<90;++k) {
                int n=sizes[(k+seed)%(sizeof sizes/sizeof sizes[0])];
                if(k==30 || k==60) {
                    unsigned value=k==30?(0x20 | (seed&31) | ((seed&3)<<6)):0;
                    writeReg(x,0xbd,value);writeReg(y,0xbd,value);
                }
                if(k%13==0) {
                    unsigned reg=0xb0+k%9,value=0x0e|((k&1)?0x20:0);
                    writeReg(x,reg,value);writeReg(y,reg,value);
                }
                memset(a,0x5a,sizeof a);memset(b,0x5a,sizeof b);
                referenceRender(x,a+1,n);fn(y,b+1,n);
                if(memcmp(a,b,sizeof a)||!sameState(x,y)) {
                    fprintf(stderr,"OPL mismatch rate=%d seed=%u chunk=%u len=%d\n",rates[r],seed,k,n);return 0;
                }
            }
            OPLDestroy(x);OPLDestroy(y);
        }
    return 1;
}

#ifdef EASTWOOD_OPL_AVX2
static void renderAvx2Only(FM_OPL *chip,INT16 *buffer,int length)
{
    opl_backend_limit_test=1;
    YM3812UpdateOne(chip,buffer,length);
    opl_backend_limit_test=2;
}

/* Cover all low-byte noise table entries, phase boundaries, and
 * feedback changes across a vector block followed by a scalar tail. */
static int drumParity(void)
{
    const int rates[] = { 44100, 48000, 96000, 8000 };
    for (unsigned r = 0; r < sizeof rates / sizeof rates[0]; ++r) {
        FM_OPL *x = OPLCreate(OPL_TYPE_YM3812,3579545,rates[r]);
        FM_OPL *y = OPLCreate(OPL_TYPE_YM3812,3579545,rates[r]);
        if (!x || !y) return 0;
        patch(x,0,87);
        patch(y,0,87);
        int ok = 1;
        for (unsigned k = 0; k < 512 && ok; ++k) {
            FM_OPL *chips[] = {x,y};
            for (int j = 0; j < 2; ++j) {
                FM_OPL *chip = chips[j];
                OPLState *state = (OPLState *)chip;
                writeReg(chip,0xbd,0xe0);
                writeReg(chip,0xbd,0xff);
                writeReg(chip,0xc6,k & 15);
                if (k & 256) {
                    if (k & 128) sustainBass(chip,(k >> 4) & 3);
                    else {
                        OPL_SLOT *m = &chip->P_CH[6].SLOT[0];
                        m->evc = EG_OFF; m->eve = EG_OFF + 1; m->evs = 0;
                    }
                }
                state->noise = 0x512300u | (k & 255u);
                state->noise_phase = (k & 1) ? (unsigned)rates[r] * 72u - 1u : 0u;
                chip->P_CH[6].op1_out[0] = 1234;
                chip->P_CH[6].op1_out[1] = -321;
            }
            INT16 a[79], b[79];
            const int n = 64 + (k & 15);
            referenceRender(x,a,n);
            YM3812UpdateOne(y,b,n);
            ok = !memcmp(a,b,n*sizeof(*a)) && sameState(x,y);
            if (!ok) fprintf(stderr,"drum mismatch rate=%d seed=%u\n",rates[r],k);
        }
        OPLDestroy(x);
        OPLDestroy(y);
        if (!ok) return 0;
    }
    return 1;
}

static void renderWithoutRhythmSimd(FM_OPL *chip,INT16 *buffer,int length)
{
    opl_rhythm_test=0;
    YM3812UpdateOne(chip,buffer,length);
    opl_rhythm_test=1;
}

static void renderScalarOnly(FM_OPL *chip,INT16 *buffer,int length)
{
    opl_backend_limit_test=0;
    YM3812UpdateOne(chip,buffer,length);
    opl_backend_limit_test=2;
}

/* The last modulator sample becomes silent, so exactly one zero is
 * shifted into history, even though the rest of the 64-sample block is
 * audible. The phase counter must advance 63 times, not 64. */
static int maskEdgeParity(void)
{
    FM_OPL *x=OPLCreate(OPL_TYPE_YM3812,3579545,48000);
    FM_OPL *y=OPLCreate(OPL_TYPE_YM3812,3579545,48000);
    if(!x||!y)return 0;
    INT16 a[66],b[66];
    int ok=1;
    for(int tail=0;tail<=1;++tail) {
        patch(x,1,32);patch(y,1,32);
        FM_OPL *chips[]={x,y};
        for(int j=0;j<2;++j) {
            OPL_CH *ch=&chips[j]->P_CH[0];
            OPL_SLOT *slot=&ch->SLOT[0];
            slot->TLL=100;
            slot->evc=EG_DST+((EG_ENT-1-slot->TLL-64)<<ENV_BITS);
            slot->eve=EG_OFF;slot->evs=1<<ENV_BITS;slot->evm=ENV_MOD_RR;
            slot->Cnt=0xfffffff1u;
            ch->op1_out[0]=123;ch->op1_out[1]=-456;
        }
        memset(a,0x5a,sizeof a);memset(b,0x5a,sizeof b);
        referenceRender(x,a,64+tail);YM3812UpdateOne(y,b,64+tail);
        if(memcmp(a,b,sizeof a)||!sameState(x,y)||
           y->P_CH[0].op1_out[0]!=0||y->P_CH[0].op1_out[1]!=(tail?0:123))ok=0;
    }
    OPLDestroy(x);OPLDestroy(y);
    return ok;
}
/* Exercise wraparound and non-uniform LFO values inside a SIMD block,
 * with unsigned vibrato multiplication overflow and partially silent
 * envelopes. Feedback and additive/FM routing are tested independently. */
static int mixedEdgeParity(void)
{
    FM_OPL *x=OPLCreate(OPL_TYPE_YM3812,3579545,48000);
    FM_OPL *y=OPLCreate(OPL_TYPE_YM3812,3579545,48000);
    if(!x||!y)return 0;
    INT16 a[131],b[131];
    int ok=1;
    for(int fb=0;fb<=1;++fb)
        for(int con=0;con<=1;++con)
            for(int depth=0;depth<=3;++depth) {
                patch(x,1,48);patch(y,1,48);
                FM_OPL *chips[]={x,y};
                for(int j=0;j<2;++j) {
                    FM_OPL *chip=chips[j];
                    writeReg(chip,0xbd,depth<<6);
                    writeReg(chip,0xc0,(fb?14:0)|con);
                    chip->amsCnt=(INT32)0xfffffff1u;
                    chip->vibCnt=(INT32)0xffffffe1u;
                    chip->amsIncr=0x12345678;
                    chip->vibIncr=0x23456789;
                    OPL_CH *ch=&chip->P_CH[0];
                    ch->op1_out[0]=123;ch->op1_out[1]=-456;
                    for(int i=0;i<2;++i) {
                        OPL_SLOT *slot=&ch->SLOT[i];
                        slot->ams=0x80;slot->vib=0x40;
                        slot->TLL=100;
                        slot->evc=EG_DST+((EG_ENT-1-slot->TLL-64)<<ENV_BITS);
                        slot->eve=EG_OFF;slot->evs=1<<ENV_BITS;slot->evm=ENV_MOD_RR;
                        slot->Cnt=0xfffffff1u;
                        slot->Incr=0x7fffff01u;
                    }
                }
                memset(a,0x5a,sizeof a);memset(b,0x5a,sizeof b);
                referenceRender(x,a+1,129);YM3812UpdateOne(y,b+1,129);
                if(memcmp(a,b,sizeof a)||!sameState(x,y)) {
                    fprintf(stderr,"mixed edge mismatch feedback=%d connection=%d depth=%d\n",fb,con,depth);
                    ok=0;
                }
            }
    OPLDestroy(x);OPLDestroy(y);
    return ok;
}

#endif

#ifdef EASTWOOD_OPL_AVX2
static void channelPatch(FM_OPL *chip, int voices)
{
    patch(chip,voices,23);
    for (int k = 0; k < 9; ++k) {
        writeReg(chip,0xc0+k,2*(1+k%7)+(k&1));
        if (k >= voices) {
            for (int op = 0; op < 2; ++op) {
                OPL_SLOT *s = &chip->P_CH[k].SLOT[op];
                s->evc = EG_OFF;
                s->eve = EG_OFF + 1;
                s->evs = 0;
            }
            continue;
        }
        OPL_CH *ch = &chip->P_CH[k];
        ch->op1_out[0] = 12345+k;
        ch->op1_out[1] = -54321+k;
        for (int op = 0; op < 2; ++op) {
            OPL_SLOT *s = &ch->SLOT[op];
            s->evc = EG_DST + ((k*31+op) << ENV_BITS);
            s->eve = EG_OFF;
            s->evs = 0;
            s->Cnt = 0xfffffff1u - 1234567u*k;
        }
    }
}

static void dynamicPatch(FM_OPL *chip, int voices, unsigned mode)
{
    patch(chip,voices,mode == 96 ? 39 : 71);
    for (int k = 0; k < 9; ++k)
        writeReg(chip,0xc0+k,2*(1+k%7)+(k&1));
    if (mode != 98) {
        for (int k=voices; k<9; ++k)
            for (int op=0; op<2; ++op) {
                OPL_SLOT *slot=&chip->P_CH[k].SLOT[op];
                slot->evc=EG_OFF;
                slot->eve=EG_OFF+1;
                slot->evs=0;
            }
    }
    if (mode == 98) {
        writeReg(chip,0xc6,15);
        writeReg(chip,0xbd,0xff);
    }
}

static int dynamicParity(void)
{
    const int rates[] = {8000,44100,48000,96000};
    const int sizes[] = {64,65,127,256,513};
    for (unsigned mode=96; mode<=98; ++mode)
        for (int r=0; r<4; ++r) {
            FM_OPL *x=OPLCreate(OPL_TYPE_YM3812,3579545,rates[r]);
            FM_OPL *y=OPLCreate(OPL_TYPE_YM3812,3579545,rates[r]);
            if (!x || !y) return 0;
            dynamicPatch(x,9,mode);
            dynamicPatch(y,9,mode);
            x->amsCnt=y->amsCnt=-17;
            x->vibCnt=y->vibCnt=-31;
            INT16 a[513],b[513];
            unsigned before=dynamicChannelBlocks;
            for (int j=0; j<60; ++j) {
                int n=sizes[j%5];
                if (j==20 || j==40) {
                    writeReg(x,0xb2,j==20?14:46);
                    writeReg(y,0xb2,j==20?14:46);
                }
                referenceRender(x,a,n);
                YM3812UpdateOne(y,b,n);
                if (!sameState(x,y) || memcmp(a,b,n*sizeof(*a))) {
                    fprintf(stderr,"dynamic mismatch mode=%u rate=%d block=%d\n",mode,rates[r],j);
                    return 0;
                }
            }
            OPLDestroy(x);
            OPLDestroy(y);
            if (before==dynamicChannelBlocks) return 0;
        }
    return 1;
}

static int channelParity(int threshold)
{
    const int sizes[] = {64,65,127,256,513};
    for (int n = 1; n <= 9; ++n) {
        FM_OPL *x = OPLCreate(OPL_TYPE_YM3812,3579545,48000);
        FM_OPL *y = OPLCreate(OPL_TYPE_YM3812,3579545,48000);
        if (!x || !y) return 0;
        channelPatch(x,n);
        channelPatch(y,n);
        INT16 a[513], b[513];
        for (unsigned j = 0; j < sizeof sizes/sizeof sizes[0]; ++j) {
            unsigned before = channelBlocks;
            referenceRender(x,a,sizes[j]);
            YM3812UpdateOne(y,b,sizes[j]);
            if (channelBlocks != before + (n >= threshold) || !sameState(x,y) || memcmp(a,b,sizes[j]*sizeof(*a))) {
                fprintf(stderr,"channel parity failed voices=%d length=%d blocks=%u\n",n,sizes[j],channelBlocks);
                return 0;
            }
        }
        OPLDestroy(x);
        OPLDestroy(y);
    }
    return 1;
}
#endif

static double measure(Render fn,int voices,int size,unsigned seed)
{
    INT16 buffer[512];
    FM_OPL* chip=OPLCreate(OPL_TYPE_YM3812,3579545,48000);
    if(!chip)exit(1);
#ifdef EASTWOOD_OPL_AVX2
    if (seed >= 96) dynamicPatch(chip,voices,seed);
    else if (seed == 15) channelPatch(chip, voices);
    else
#endif
        patch(chip,voices,seed>=89?87:seed);
    if(seed>=80 && seed<96) writeReg(chip,0xbd,0xff);
    if(seed>=89 && seed<96) sustainBass(chip,seed==91);
#ifdef OPL_EXPERIMENT_AVX2
    initWaveOffsets();
#endif
    OPL_CH initial[9];
    memcpy(initial,chip->P_CH,sizeof initial);
    const INT32 initial_am=chip->amsCnt,initial_vib=chip->vibCnt;
    fn(chip,buffer,size);
    struct timespec a,b;
    const int iterations=200000/size;
    timespec_get(&a,TIME_UTC);
    for(int i=0;i<iterations;++i) {
        /* Dynamic benchmark restores the initial note-on state every
         * block, so it measures evolving envelopes rather than sustain.
         * Restore overhead is identical for all implementations. */
        if(seed>=32) {
            memcpy(chip->P_CH,initial,sizeof initial);
            chip->amsCnt=initial_am;chip->vibCnt=initial_vib;
        }
        fn(chip,buffer,size);
#if defined(__GNUC__) || defined(__clang__)
        __asm__ volatile("" ::: "memory");
#endif
    }
    timespec_get(&b,TIME_UTC);
    const double ns=((b.tv_sec-a.tv_sec)*1e9+(b.tv_nsec-a.tv_nsec))/(size*iterations);
    OPLDestroy(chip);
    return ns;
}
static double median(Render fn,int voices,int size,unsigned seed) {
    double x[5];
    for(int i=0;i<5;++i)x[i]=measure(fn,voices,size,seed);
    for(int i=0;i<5;++i)for(int j=i+1;j<5;++j)if(x[j]<x[i]){double t=x[i];x[i]=x[j];x[j]=t;}
    return x[2];
}
int main(int argc,char** argv)
{
#ifdef EASTWOOD_OPL_AVX2
    if (eastwood_opl_avx512_available()) {
        dynamicThreshold=7;
        if (!dynamicParity()) return 1;
        dynamicThreshold=0;
        printf("Dynamic feedback parity passed (%u blocks)\n",dynamicChannelBlocks);
        if (argc==2 && !strcmp(argv[1],"--bench-dynamic")) {
            for (unsigned mode=96; mode<=98; ++mode)
                for (int n=7; n<=(mode==98?7:9); ++n) {
                    dynamicThreshold=10;
                    double a=median(YM3812UpdateOne,n,256,mode);
                    dynamicThreshold=7;
                    double b=median(YM3812UpdateOne,n,256,mode);
                    printf("%s channels=%d old/new %.2f/%.2f ns %.3fx\n",
                           mode==96?"dynamic":mode==97?"dynamic+LFO":"rhythm+LFO",n,a,b,a/b);
                }
            return 0;
        }
        if (!channelParity(channelThreshold)) return 1;
        channelThreshold = 1;
        if (!channelParity(channelThreshold)) return 1;
        channelThreshold = 7;
        printf("OPL channel parity passed (%u blocks)\n",channelBlocks);
        if (argc == 2 && !strcmp(argv[1],"--bench-channels")) {
            for (int n = 3; n <= 9; ++n) {
                channelThreshold = 10;
                double a = median(YM3812UpdateOne,n,256,15);
                channelThreshold = 1;
                double b = median(YM3812UpdateOne,n,256,15);
                printf("channels=%d current/parallel %.2f/%.2f ns %.3fx\n",n,a,b,a/b);
            }
            return 0;
        }
    }
#endif

#if defined(EASTWOOD_OPL_AVX2) && !defined(EASTWOOD_OPL_EXPERIMENTAL_BASS_FEEDBACK)
    if(argc==2 && !strcmp(argv[1],"--bench-bass")) {
        opl_pair_bass_test=1;
        if(!eastwood_opl_avx512_available() || !drumParity()) return 1;
        if(!opl_silent_bass_test || !opl_audible_bass_test)return 1;
        for(unsigned seed=87;seed<=91;seed+=2)
        for(int voices=0;voices<=6;voices+=3)
            for(int n=64;n<=256;n*=4) {
                double ratio[9];
                for(int i=0;i<9;++i) {
                    double times[2];
                    for(int j=0;j<2;++j) {
                        const int baseline=(i+j)&1;
                        opl_serial_bass_test=baseline && seed==91;
                        opl_pair_bass_test=!baseline;
                        times[baseline]=measure(YM3812UpdateOne,voices,n,seed);
                    }
                    ratio[i]=times[1]/times[0];
                    for(int j=i;j>0 && ratio[j]<ratio[j-1];--j) {
                        double tmp=ratio[j];ratio[j]=ratio[j-1];ratio[j-1]=tmp;
                    }
                }
                printf("Bass %s voices=%d n=%d baseline/candidate median %.3fx (quartiles %.3f %.3f)\n",
                       seed==91?"silent-mod":seed==89?"sustain":"attack",voices,n,ratio[4],ratio[2],ratio[6]);
                fflush(stdout);
            }
        return 0;
    }
#endif
    if(!parity(YM3812UpdateOne))return 1;
    puts("OPL selected-renderer parity passed");
#ifdef EASTWOOD_OPL_AVX2
    if(eastwood_opl_avx512_available()) {
#ifndef EASTWOOD_OPL_EXPERIMENTAL_BASS_FEEDBACK
        opl_pair_bass_test=1;
        if(!drumParity() || !opl_audible_bass_test)return 1;
        opl_pair_bass_test=0;
#endif
        if(!drumParity() || !maskEdgeParity() || !mixedEdgeParity() || !opl_extended_calls_test || !opl_rhythm_calls_test ||
           !opl_feedback_blocks_test || !opl_lfo_blocks_test || !opl_avx512_calls_test || !opl_dynamic_blocks_test ||
           !opl_transition_blocks_test || !opl_partial_masks_test) {
            fprintf(stderr,"AVX512 coverage failure: calls=%u dynamic=%u transition=%u partial=%u\n",
                opl_avx512_calls_test,opl_dynamic_blocks_test,opl_transition_blocks_test,opl_partial_masks_test);
            return 1;
        }
        printf("OPL AVX512 calls=%u dynamic=%u transition=%u partial=%u\n",
            opl_avx512_calls_test,opl_dynamic_blocks_test,opl_transition_blocks_test,opl_partial_masks_test);
        printf("OPL extended calls=%u feedback blocks=%u LFO blocks=%u\n",
            opl_extended_calls_test,opl_feedback_blocks_test,opl_lfo_blocks_test);
    }
    if(eastwood_opl_avx2_available()) {
        opl_simd_calls_test=0;
        if(!parity(renderAvx2Only) || !opl_simd_calls_test)return 1;
        printf("OPL forced AVX2 dispatch exercised (%u calls)\n",opl_simd_calls_test);
    }
    if(!parity(renderScalarOnly))return 1;
    puts("OPL forced scalar parity passed");
#endif
#ifdef OPL_EXPERIMENT_AVX2
    __builtin_cpu_init();
    const int avx2=__builtin_cpu_supports("avx2")!=0;
    if(avx2) {
        stableBlocks=0;
        if(!parity(renderBlock) || !stableBlocks)return 1;
        printf("OPL experimental SIMD parity passed (%u vector operator-pair blocks)\n",stableBlocks);
    }
#endif
    if(argc>1 && !strcmp(argv[1],"--bench")) {
        const unsigned seeds[]={7,23,39,55,71,87,88};
        for(unsigned j=0;j<sizeof seeds/sizeof seeds[0];++j)
            for(int voices=seeds[j]>=80?0:3;voices<=(seeds[j]>=80?6:9);voices+=3)
                for(int n=64;n<=512;n*=4) {
                    unsigned seed=seeds[j];
                    double a=median(referenceRender,voices,n,seed),b=median(YM3812UpdateOne,voices,n,seed);
                    printf("OPL %s %d voices n=%d scalar/selected %.2f/%.2f ns (%.2fx)",
                        seed==7?"mixed":seed==23?"stable":seed==39?"dynamic":seed==55?"LFO":seed==71?"feedback/LFO":seed==87?"drums+FB":"drums",voices,n,a,b,a/b);
#ifdef EASTWOOD_OPL_AVX2
                    double v=median(renderWithoutRhythmSimd,voices,n,seed);
                    printf(" without rhythm SIMD %.2f ns (%.2fx)",v,v/b);
#endif
                    putchar('\n');
                }
    }
    return 0;
}
