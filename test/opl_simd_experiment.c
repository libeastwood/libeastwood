/* Experimental standalone benchmark; not linked into libeastwood.
 * gcc -O3 -std=gnu23 -Iinclude test/opl_simd_experiment.c -lm -o opl-simd-experiment
 * Uses the existing implementation verbatim as the reference and keeps
 * feedback, envelopes, waveform lookup and phase updates in scalar order
 * within each voice. Only the sum and clipping span eight samples.
 * Surface / GCC 16: 0.82-0.93x scalar throughput (0-9 voices, 64/256
 * samples). Keep this experiment out of production dispatch.
 */
#if (defined(__GNUC__) || defined(__clang__)) && (defined(__i386__) || defined(__x86_64__)) && !defined(_MSC_VER)
#include "../src/adl/fmopl.c"
#include <immintrin.h>
#include <time.h>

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
            INT32 contribution[8];
            for (int j=0;j<8;++j) {
                outd[0]=0;
                OPL_CALC_CH(&chip->P_CH[c],lfo[j]);
                contribution[j]=outd[0];
            }
            sum=_mm256_add_epi32(sum,_mm256_loadu_si256((const __m256i*)contribution));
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
            writeReg(chip,0x20+s,0x21|((seed+c+i)&3)*0x40);
            writeReg(chip,0x40+s,(seed+c*3+i*2)&15);
            writeReg(chip,0x60+s,0xf2+((seed+c)&3));
            writeReg(chip,0x80+s,0x37+((seed+c)&3));
            writeReg(chip,0xe0+s,(seed+c+i)&3);
        }
        writeReg(chip,0xc0+c,(seed+c*3)&15);
        writeReg(chip,0xa0+c,0xa0+c*9);
        writeReg(chip,0xb0+c,(c<voices?0x20:0)|0x0e);
    }
}

static int sameState(const FM_OPL* a,const FM_OPL* b)
{
    if(a->amsCnt!=b->amsCnt || a->vibCnt!=b->vibCnt)return 0;
    for(int c=0;c<9;++c) {
        if(memcmp(a->P_CH[c].op1_out,b->P_CH[c].op1_out,sizeof(a->P_CH[c].op1_out)))return 0;
        for(int i=0;i<2;++i) {
            const OPL_SLOT *x=&a->P_CH[c].SLOT[i],*y=&b->P_CH[c].SLOT[i];
            if(x->Cnt!=y->Cnt || x->evc!=y->evc || x->eve!=y->eve || x->evs!=y->evs || x->evm!=y->evm)return 0;
        }
    }
    return 1;
}

static int parity(void)
{
    static const int rates[]={8000,16000,44100,48000,96000};
    static const int sizes[]={1,2,7,8,9,15,16,17,63,64,65,128,511,512,513};
    INT16 a[515],b[515];
    for(unsigned r=0;r<sizeof rates/sizeof rates[0];++r)
        for(unsigned seed=0;seed<16;++seed) {
            FM_OPL *x=OPLCreate(OPL_TYPE_YM3812,3579545,rates[r]),*y=OPLCreate(OPL_TYPE_YM3812,3579545,rates[r]);
            if(!x||!y)return 0;
            patch(x,seed%10,seed);patch(y,seed%10,seed);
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
                YM3812UpdateOne(x,a+1,n);renderBlock(y,b+1,n);
                if(memcmp(a,b,sizeof a)||!sameState(x,y)) {
                    fprintf(stderr,"OPL mismatch rate=%d seed=%u chunk=%u len=%d\n",rates[r],seed,k,n);return 0;
                }
            }
            OPLDestroy(x);OPLDestroy(y);
        }
    return 1;
}

typedef void (*Render)(FM_OPL*,INT16*,int);
static double measure(Render fn,int voices,int size)
{
    INT16 buffer[512];
    FM_OPL* chip=OPLCreate(OPL_TYPE_YM3812,3579545,48000);
    if(!chip)exit(1);
    patch(chip,voices,7);
    fn(chip,buffer,size);
    struct timespec a,b;
    const int iterations=200000/size;
    timespec_get(&a,TIME_UTC);
    for(int i=0;i<iterations;++i) {
        fn(chip,buffer,size);
        __asm__ volatile("" ::: "memory");
    }
    timespec_get(&b,TIME_UTC);
    const double ns=((b.tv_sec-a.tv_sec)*1e9+(b.tv_nsec-a.tv_nsec))/(size*iterations);
    OPLDestroy(chip);
    return ns;
}
static double median(Render fn,int voices,int size) {
    double x[5];
    for(int i=0;i<5;++i)x[i]=measure(fn,voices,size);
    for(int i=0;i<5;++i)for(int j=i+1;j<5;++j)if(x[j]<x[i]){double t=x[i];x[i]=x[j];x[j]=t;}
    return x[2];
}
int main(int argc,char** argv)
{
    __builtin_cpu_init();
    if(!__builtin_cpu_supports("avx2")){puts("AVX2 unavailable; experiment skipped");return 0;}
    if(!parity())return 1;
    puts("OPL channel-major parity passed");
    if(argc>1 && !strcmp(argv[1],"--bench")) {
        for(int voices=0;voices<=9;voices+=3)
            for(int n=64;n<=512;n*=4) {
                double a=median(YM3812UpdateOne,voices,n),b=median(renderBlock,voices,n);
                printf("OPL %d voices n=%d %.2f/%.2f ns (%.2fx)\n",voices,n,a,b,a/b);
            }
    }
    return 0;
}
#else
#include <stdio.h>
int main(void){puts("OPL experiment needs x86 GCC/Clang");return 0;}
#endif
