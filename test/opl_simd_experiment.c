/* Standalone reference, sparse-render regression and experimental AVX2
 * stable-envelope synthesis. Not linked into the library.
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
            writeReg(chip,0x20+s,seed>=16?0x21:0x21|((seed+c+i)&3)*0x40);
            writeReg(chip,0x40+s,(seed+c*3+i*2)&15);
            writeReg(chip,0x60+s,seed>=16?0xff:0xf2+((seed+c)&3));
            writeReg(chip,0x80+s,seed>=16?0x17:0x37+((seed+c)&3));
            writeReg(chip,0xe0+s,(seed+c+i)&3);
        }
        writeReg(chip,0xc0+c,seed>=16?(seed+c)&1:(seed+c*3)&15);
        writeReg(chip,0xa0+c,0xa0+c*9);
        writeReg(chip,0xb0+c,(c<voices?0x20:0)|0x0e);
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
    static const int sizes[]={1,2,7,8,9,15,16,17,63,64,65,128,511,512,513};
    INT16 a[515],b[515];
    for(unsigned r=0;r<sizeof rates/sizeof rates[0];++r)
        for(unsigned seed=0;seed<32;++seed) {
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
                int n=sizes[(k+seed)%15];
                if(k==30 || k==60) {
                    unsigned value=k==30?0x3f:0;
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

static double measure(Render fn,int voices,int size,unsigned seed)
{
    INT16 buffer[512];
    FM_OPL* chip=OPLCreate(OPL_TYPE_YM3812,3579545,48000);
    if(!chip)exit(1);
    patch(chip,voices,seed);
#ifdef OPL_EXPERIMENT_AVX2
    initWaveOffsets();
#endif
    fn(chip,buffer,size);
    struct timespec a,b;
    const int iterations=200000/size;
    timespec_get(&a,TIME_UTC);
    for(int i=0;i<iterations;++i) {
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
    if(!parity(YM3812UpdateOne))return 1;
    puts("OPL selected-renderer parity passed");
#ifdef EASTWOOD_OPL_AVX2
    if(eastwood_opl_avx2_available()) {
        if(!opl_simd_calls_test) {
            fputs("Production AVX2 dispatch was not exercised\n",stderr);
            return 1;
        }
        printf("OPL production AVX2 dispatch exercised (%u calls)\n",opl_simd_calls_test);
    } else {
        puts("OPL production AVX2 unavailable; scalar path verified");
    }
#endif
#ifdef OPL_EXPERIMENT_AVX2
    __builtin_cpu_init();
    const int avx2=__builtin_cpu_supports("avx2")!=0;
    if(avx2) {
        stableBlocks=0;
        if(!parity(renderBlock) || !stableBlocks)return 1;
        printf("OPL stable SIMD parity passed (%u vector operator-pair blocks)\n",stableBlocks);
    }
#endif
    if(argc>1 && !strcmp(argv[1],"--bench")) {
        for(unsigned seed=7;seed<=23;seed+=16)
            for(int voices=0;voices<=9;voices+=3)
                for(int n=64;n<=512;n*=4) {
                    double a=median(referenceRender,voices,n,seed),b=median(YM3812UpdateOne,voices,n,seed);
                    printf("OPL %s %d voices n=%d scalar/selected %.2f/%.2f ns (%.2fx)",seed==7?"mixed":"stable",voices,n,a,b,a/b);
#ifdef OPL_EXPERIMENT_AVX2
                    if(avx2) {
                        double v=median(renderBlock,voices,n,seed);
                        printf(" experimental %.2f ns vs selected %.2fx",v,b/v);
                    }
#endif
                    putchar('\n');
                }
    }
    return 0;
}
