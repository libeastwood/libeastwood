/*
**
** File: fmopl.c -- software implementation of FM sound generator
**
** Copyright (C) 1999,2000 Tatsuyuki Satoh , MultiArcadeMachineEmurator development
**
** Version 0.37a
**
*/

/*
	preliminary :
	Problem :
	note:
*/

/* This version of fmopl.c is a fork of the MAME one, relicensed under the LGPL.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
 */

/* These helpers do not need external definitions under C99 inline rules. */
#define INLINE		static __inline
#define HAS_YM3812	1

#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <math.h>

#include "eastwood/adl/fmopl.h"

#if defined(EASTWOOD_OPL_ENABLE_SIMD) && (defined(__GNUC__) || defined(__clang__)) && \
    !defined(_MSC_VER) && !defined(_WIN32) && (defined(__i386__) || defined(__x86_64__))
#define EASTWOOD_OPL_AVX2 1
#include <immintrin.h>
__attribute__((visibility("hidden"))) int eastwood_opl_avx2_available(void);
__attribute__((visibility("hidden"))) int eastwood_opl_avx512_available(void);
#endif

#ifndef PI
#define PI 3.14159265358979323846
#endif

/* -------------------- for debug --------------------- */
/* #define OPL_OUTPUT_LOG */
#ifdef OPL_OUTPUT_LOG
static FILE *opl_dbg_fp = NULL;
static FM_OPL *opl_dbg_opl[16];
static int opl_dbg_maxchip,opl_dbg_chip;
#endif

/* -------------------- preliminary define section --------------------- */
/* attack/decay rate time rate */
#define OPL_ARRATE     141280  /* RATE 4 =  2826.24ms @ 3.6MHz */
#define OPL_DRRATE    1956000  /* RATE 4 = 39280.64ms @ 3.6MHz */

#define DELTAT_MIXING_LEVEL (1) /* DELTA-T ADPCM MIXING LEVEL */

#define FREQ_BITS 24			/* frequency turn          */

/* counter bits = 20 , octerve 7 */
#define FREQ_RATE   (1<<(FREQ_BITS-20))
#define TL_BITS    (FREQ_BITS+2)

/* final output shift , limit minimum and maximum */
#define OPL_OUTSB   (TL_BITS+3-16)		/* OPL output final shift 16bit */
#define OPL_MAXOUT (0x7fff<<OPL_OUTSB)
#define OPL_MINOUT (-(0x8000 << OPL_OUTSB))

/* -------------------- quality selection --------------------- */

/* sinwave entries */
/* used static memory = SIN_ENT * 4 (byte) */
#define SIN_ENT 2048

/* output level entries (envelope,sinwave) */
/* envelope counter lower bits */
#define ENV_BITS 16
/* envelope output entries */
#define EG_ENT   4096
/* used dynamic memory = EG_ENT*4*4(byte)or EG_ENT*6*4(byte) */
/* used static  memory = EG_ENT*4 (byte)                     */

#define EG_OFF   ((2*EG_ENT)<<ENV_BITS)  /* OFF          */
#define EG_DED   EG_OFF
#define EG_DST   (EG_ENT<<ENV_BITS)      /* DECAY  START */
#define EG_AED   EG_DST
#define EG_AST   0                       /* ATTACK START */

#define EG_STEP (96.0/EG_ENT) /* OPL is 0.1875 dB step  */

/* LFO table entries */
#define VIB_ENT 512
#define VIB_SHIFT (32-9)
#define AMS_ENT 512
#define AMS_SHIFT (32-9)

#define VIB_RATE 256

/* -------------------- local defines , macros --------------------- */

/* register number to channel number , slot offset */
#define SLOT1 0
#define SLOT2 1

/* envelope phase */
#define ENV_MOD_RR  0x00
#define ENV_MOD_DR  0x01
#define ENV_MOD_AR  0x02

/* -------------------- tables --------------------- */
static const int slot_array[32]=
{
	 0, 2, 4, 1, 3, 5,-1,-1,
	 6, 8,10, 7, 9,11,-1,-1,
	12,14,16,13,15,17,-1,-1,
	-1,-1,-1,-1,-1,-1,-1,-1
};

/* key scale level */
/* table is 3dB/OCT , DV converts this in TL step at 6dB/OCT */
#define DV (EG_STEP/2)
static const UINT32 KSL_TABLE[8*16]=
{
	/* OCT 0 */
	 0.000/DV, 0.000/DV, 0.000/DV, 0.000/DV,
	 0.000/DV, 0.000/DV, 0.000/DV, 0.000/DV,
	 0.000/DV, 0.000/DV, 0.000/DV, 0.000/DV,
	 0.000/DV, 0.000/DV, 0.000/DV, 0.000/DV,
	/* OCT 1 */
	 0.000/DV, 0.000/DV, 0.000/DV, 0.000/DV,
	 0.000/DV, 0.000/DV, 0.000/DV, 0.000/DV,
	 0.000/DV, 0.750/DV, 1.125/DV, 1.500/DV,
	 1.875/DV, 2.250/DV, 2.625/DV, 3.000/DV,
	/* OCT 2 */
	 0.000/DV, 0.000/DV, 0.000/DV, 0.000/DV,
	 0.000/DV, 1.125/DV, 1.875/DV, 2.625/DV,
	 3.000/DV, 3.750/DV, 4.125/DV, 4.500/DV,
	 4.875/DV, 5.250/DV, 5.625/DV, 6.000/DV,
	/* OCT 3 */
	 0.000/DV, 0.000/DV, 0.000/DV, 1.875/DV,
	 3.000/DV, 4.125/DV, 4.875/DV, 5.625/DV,
	 6.000/DV, 6.750/DV, 7.125/DV, 7.500/DV,
	 7.875/DV, 8.250/DV, 8.625/DV, 9.000/DV,
	/* OCT 4 */
	 0.000/DV, 0.000/DV, 3.000/DV, 4.875/DV,
	 6.000/DV, 7.125/DV, 7.875/DV, 8.625/DV,
	 9.000/DV, 9.750/DV,10.125/DV,10.500/DV,
	10.875/DV,11.250/DV,11.625/DV,12.000/DV,
	/* OCT 5 */
	 0.000/DV, 3.000/DV, 6.000/DV, 7.875/DV,
	 9.000/DV,10.125/DV,10.875/DV,11.625/DV,
	12.000/DV,12.750/DV,13.125/DV,13.500/DV,
	13.875/DV,14.250/DV,14.625/DV,15.000/DV,
	/* OCT 6 */
	 0.000/DV, 6.000/DV, 9.000/DV,10.875/DV,
	12.000/DV,13.125/DV,13.875/DV,14.625/DV,
	15.000/DV,15.750/DV,16.125/DV,16.500/DV,
	16.875/DV,17.250/DV,17.625/DV,18.000/DV,
	/* OCT 7 */
	 0.000/DV, 9.000/DV,12.000/DV,13.875/DV,
	15.000/DV,16.125/DV,16.875/DV,17.625/DV,
	18.000/DV,18.750/DV,19.125/DV,19.500/DV,
	19.875/DV,20.250/DV,20.625/DV,21.000/DV
};
#undef DV

/* sustain lebel table (3db per step) */
/* 0 - 15: 0, 3, 6, 9,12,15,18,21,24,27,30,33,36,39,42,93 (dB)*/
#define SC(db) (db*((3/EG_STEP)*(1<<ENV_BITS)))+EG_DST
static const INT32 SL_TABLE[16]={
 SC( 0),SC( 1),SC( 2),SC(3 ),SC(4 ),SC(5 ),SC(6 ),SC( 7),
 SC( 8),SC( 9),SC(10),SC(11),SC(12),SC(13),SC(14),SC(31)
};
#undef SC

#define TL_MAX (EG_ENT*2) /* limit(tl + ksr + envelope) + sinwave */
/* One owner for the immutable tables shared by all live chips. Waveform
 * entries point into the positive and negative halves of total_level. */
typedef struct {
    INT32 total_level[2 * TL_MAX];
    INT32 *waveforms[4 * SIN_ENT];
#ifdef EASTWOOD_OPL_AVX2
    UINT32 noise_octet[256];
    INT32 wave_offsets[4 * SIN_ENT];
#endif
    INT32 amplitude[2 * AMS_ENT];
    INT32 vibrato[2 * VIB_ENT];
} OPLSharedTables;

static OPLSharedTables *shared_tables;

/* envelope output curve table */
/* attack + decay + OFF */
static INT32 ENV_CURVE[2*EG_ENT+1];

/* multiple table */
#define ML 2
static const UINT32 MUL_TABLE[16]= {
/* 1/2, 1, 2, 3, 4, 5, 6, 7, 8, 9,10,11,12,13,14,15 */
   0.50*ML, 1.00*ML, 2.00*ML, 3.00*ML, 4.00*ML, 5.00*ML, 6.00*ML, 7.00*ML,
   8.00*ML, 9.00*ML,10.00*ML,10.00*ML,12.00*ML,12.00*ML,15.00*ML,15.00*ML
};
#undef ML

/* dummy attack / decay rate ( when rate == 0 ) */
static INT32 RATE_0[16]=
{0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0};

/* -------------------- static state --------------------- */

/* Number of chips retaining the common tables, not a concurrency lock. */
static int table_users;

/* Legacy render cache. Keep these externally linked slot symbols for ABI
 * compatibility, but do not use them as rendering inputs. */
static FM_OPL *cur_chip = NULL;
OPL_SLOT *SLOT7_1,*SLOT7_2,*SLOT8_1,*SLOT8_2;

static INT32 outd[1];
INT32  *ams_table;
INT32  *vib_table;
static INT32 amsIncr;
static INT32 vibIncr;
static INT32 feedback2;		/* connect for SLOT 2 */

typedef struct {
    INT32 amplitude;
    INT32 vibrato;
} OPLModulation;

/* log output level */
#define LOG_ERR  3      /* ERROR       */
#define LOG_WAR  2      /* WARNING     */
#define LOG_INF  1      /* INFORMATION */

/*#define LOG_LEVEL LOG_INF*/
#define LOG_LEVEL	LOG_ERR

/*#define LOG(n,x) if( (n)>=LOG_LEVEL ) logerror x*/
#define LOG(n,x)

/* --------------------- subroutines  --------------------- */

INLINE int Limit( int val, int max, int min ) {
	if ( val > max )
		val = max;
	else if ( val < min )
		val = min;

	return val;
}

/* status set and IRQ handling */
INLINE void OPL_STATUS_SET(FM_OPL *OPL,int flag)
{
	/* set status flag */
	OPL->status |= flag;
	if(!(OPL->status & 0x80))
	{
		if(OPL->status & OPL->statusmask)
		{	/* IRQ on */
			OPL->status |= 0x80;
			/* callback user interrupt handler (IRQ is OFF to ON) */
			if(OPL->IRQHandler) (OPL->IRQHandler)(OPL->IRQParam,1);
		}
	}
}

/* status reset and IRQ handling */
INLINE void OPL_STATUS_RESET(FM_OPL *OPL,int flag)
{
	/* reset status flag */
	OPL->status &=~flag;
	if((OPL->status & 0x80))
	{
		if (!(OPL->status & OPL->statusmask) )
		{
			OPL->status &= 0x7f;
			/* callback user interrupt handler (IRQ is ON to OFF) */
			if(OPL->IRQHandler) (OPL->IRQHandler)(OPL->IRQParam,0);
		}
	}
}

/* IRQ mask set */
INLINE void OPL_STATUSMASK_SET(FM_OPL *OPL,int flag)
{
	OPL->statusmask = flag;
	/* IRQ handling check */
	OPL_STATUS_SET(OPL,0);
	OPL_STATUS_RESET(OPL,0);
}

/* ----- key on  ----- */
INLINE void OPL_KEYON(OPL_SLOT *SLOT)
{
	/* sin wave restart */
	SLOT->Cnt = 0;
	/* set attack */
	SLOT->evm = ENV_MOD_AR;
	SLOT->evs = SLOT->evsa;
	SLOT->evc = EG_AST;
	SLOT->eve = EG_AED;
}
/* ----- key off ----- */
INLINE void OPL_KEYOFF(OPL_SLOT *SLOT)
{
	if( SLOT->evm > ENV_MOD_RR)
	{
		/* set envelope counter from envleope output */
		SLOT->evm = ENV_MOD_RR;
		if( !(SLOT->evc&EG_DST) )
			/* SLOT->evc = (ENV_CURVE[SLOT->evc>>ENV_BITS]<<ENV_BITS) + EG_DST; */
			SLOT->evc = EG_DST;
		SLOT->eve = EG_DED;
		SLOT->evs = SLOT->evsr;
	}
}

/* ---------- calcrate Envelope Generator & Phase Generator ---------- */
/* return : envelope output */
INLINE UINT32 OPL_CALC_SLOT(OPL_SLOT *SLOT, INT32 amplitude)
{
	/* calcrate envelope generator */
	if( (SLOT->evc+=SLOT->evs) >= SLOT->eve )
	{
		switch( SLOT->evm ){
		case ENV_MOD_AR: /* ATTACK -> DECAY1 */
			/* next DR */
			SLOT->evm = ENV_MOD_DR;
			SLOT->evc = EG_DST;
			SLOT->eve = SLOT->SL;
			SLOT->evs = SLOT->evsd;
			break;
		case ENV_MOD_DR: /* DECAY -> SL or RR */
			SLOT->evc = SLOT->SL;
			SLOT->eve = EG_DED;
			if(SLOT->eg_typ)
			{
				SLOT->evs = 0;
			}
			else
			{
				SLOT->evm = ENV_MOD_RR;
				SLOT->evs = SLOT->evsr;
			}
			break;
		case ENV_MOD_RR: /* RR -> OFF */
			SLOT->evc = EG_OFF;
			SLOT->eve = EG_OFF+1;
			SLOT->evs = 0;
			break;
		}
	}
	/* calcrate envelope */
	return SLOT->TLL+ENV_CURVE[SLOT->evc>>ENV_BITS]+(SLOT->ams ? amplitude : 0);
}

/* set algorythm connection */
static void update_channel_routing( OPL_CH *CH)
{
	INT32 *carrier = &outd[0];
	CH->connect1 = CH->CON ? carrier : &feedback2;
	CH->connect2 = carrier;
}

enum { LAST_RATE_BASE = 15 * 4, MAX_KEY_SCALE_RATE = 15 };

INLINE INT32 envelope_rate(const INT32 *table, const INT32 *rates, int ksr)
{
	/* The highest effective rate is already saturated at the preceding entry.
	 * Reuse it without changing the public FM_OPL layout. */
	if (rates == table + LAST_RATE_BASE && ksr == MAX_KEY_SCALE_RATE)
		--ksr;
	return rates[ksr];
}

/* ---------- frequency counter for operater update ---------- */
INLINE void CALC_FCSLOT(FM_OPL *OPL,OPL_CH *CH,OPL_SLOT *SLOT)
{
	int ksr;

	/* frequency step counter */
	SLOT->Incr = CH->fc * SLOT->mul;
	ksr = CH->kcode >> SLOT->KSR;

	if( SLOT->ksr != ksr )
	{
		SLOT->ksr = ksr;
		/* attack , decay rate recalcration */
		SLOT->evsa = envelope_rate(OPL->AR_TABLE, SLOT->AR, ksr);
		SLOT->evsd = envelope_rate(OPL->DR_TABLE, SLOT->DR, ksr);
		SLOT->evsr = envelope_rate(OPL->DR_TABLE, SLOT->RR, ksr);
	}
	SLOT->TLL = SLOT->TL + (CH->ksl_base>>SLOT->ksl);
}

/* set multi,am,vib,EG-TYP,KSR,mul */
INLINE void set_mul(FM_OPL *OPL,int slot,int v)
{
	OPL_CH   *CH   = &OPL->P_CH[slot/2];
	OPL_SLOT *SLOT = &CH->SLOT[slot&1];

	SLOT->mul    = MUL_TABLE[v&0x0f];
	SLOT->KSR    = (v&0x10) ? 0 : 2;
	SLOT->eg_typ = (v&0x20)>>5;
	SLOT->vib    = (v&0x40);
	SLOT->ams    = (v&0x80);
	CALC_FCSLOT(OPL,CH,SLOT);
}

/* set ksl & tl */
INLINE void set_ksl_tl(FM_OPL *OPL,int slot,int v)
{
	OPL_CH   *CH   = &OPL->P_CH[slot/2];
	OPL_SLOT *SLOT = &CH->SLOT[slot&1];
	int ksl = v>>6; /* 0 / 1.5 / 3 / 6 db/OCT */

	SLOT->ksl = ksl ? 3-ksl : 31;
	SLOT->TL  = (v&0x3f)*(0.75/EG_STEP); /* 0.75db step */

	if( !(OPL->mode&0x80) )
	{	/* not CSM latch total level */
		SLOT->TLL = SLOT->TL + (CH->ksl_base>>SLOT->ksl);
	}
}

/* set attack rate & decay rate  */
INLINE void set_ar_dr(FM_OPL *OPL,int slot,int v)
{
	OPL_CH   *CH   = &OPL->P_CH[slot/2];
	OPL_SLOT *SLOT = &CH->SLOT[slot&1];
	int ar = v>>4;
	int dr = v&0x0f;

	SLOT->AR = ar ? &OPL->AR_TABLE[ar<<2] : RATE_0;
	SLOT->evsa = envelope_rate(OPL->AR_TABLE, SLOT->AR, SLOT->ksr);
	if( SLOT->evm == ENV_MOD_AR ) SLOT->evs = SLOT->evsa;

	SLOT->DR = dr ? &OPL->DR_TABLE[dr<<2] : RATE_0;
	SLOT->evsd = envelope_rate(OPL->DR_TABLE, SLOT->DR, SLOT->ksr);
	if( SLOT->evm == ENV_MOD_DR ) SLOT->evs = SLOT->evsd;
}

/* set sustain level & release rate */
INLINE void set_sl_rr(FM_OPL *OPL,int slot,int v)
{
	OPL_CH   *CH   = &OPL->P_CH[slot/2];
	OPL_SLOT *SLOT = &CH->SLOT[slot&1];
	int sl = v>>4;
	int rr = v & 0x0f;

	SLOT->SL = SL_TABLE[sl];
	if( SLOT->evm == ENV_MOD_DR ) SLOT->eve = SLOT->SL;
	SLOT->RR = &OPL->DR_TABLE[rr<<2];
	SLOT->evsr = envelope_rate(OPL->DR_TABLE, SLOT->RR, SLOT->ksr);
	if( SLOT->evm == ENV_MOD_RR ) SLOT->evs = SLOT->evsr;
}

/* operator output calcrator */
#define OP_OUT(slot,env,con)   slot->wavetable[((slot->Cnt+con)/(0x1000000/SIN_ENT))&(SIN_ENT-1)][env]
INLINE void advance_operator_phase(OPL_SLOT *slot, UINT32 step, INT32 vibrato)
{
    slot->Cnt += slot->vib ? step * vibrato / VIB_RATE : step;
}

/* The first operator has its own two-sample feedback history. Its
 * caller decides whether to route the result to output or to operator 2. */
INLINE int render_modulator(OPL_CH *channel, OPLModulation lfo, INT32 *sample)
{
    OPL_SLOT *slot = &channel->SLOT[SLOT1];
    const UINT32 envelope = OPL_CALC_SLOT(slot, lfo.amplitude);
    if (envelope >= EG_ENT - 1) {
        channel->op1_out[1] = channel->op1_out[0];
        channel->op1_out[0] = 0;
        *sample = 0;
        return 0;
    }

    advance_operator_phase(slot, slot->Incr, lfo.vibrato);

    if (channel->FB) {
        const int feedback = (channel->op1_out[0] + channel->op1_out[1]) >> channel->FB;
        channel->op1_out[1] = channel->op1_out[0];
        *sample = channel->op1_out[0] = OP_OUT(slot, envelope, feedback);
    } else {
        *sample = OP_OUT(slot, envelope, 0);
    }
    return 1;
}

INLINE INT32 render_carrier(OPL_CH *channel, OPLModulation lfo, INT32 modulation)
{
    OPL_SLOT *slot = &channel->SLOT[SLOT2];
    const UINT32 envelope = OPL_CALC_SLOT(slot, lfo.amplitude);
    if (envelope >= EG_ENT - 1)
        return 0;

    advance_operator_phase(slot, slot->Incr, lfo.vibrato);
    return OP_OUT(slot, envelope, modulation);
}

INLINE void OPL_CALC_CH(OPL_CH *channel, OPLModulation lfo)
{
    INT32 modulation;
    feedback2 = 0;
    if (render_modulator(channel, lfo, &modulation))
        *channel->connect1 += modulation;
    outd[0] += render_carrier(channel, lfo, feedback2);
}

/* Keep the noise state private to this allocation without changing the
 * published FM_OPL structure. The chip is always the first member. */
typedef struct {
    FM_OPL chip;
    UINT32 noise;
    uint64_t noise_phase;
} OPLState;

/* OPL2 percussion uses a 23-bit noise generator clocked at clock / 72.
 * Keep the fractional tick across buffers, including at 96 kHz. */
INLINE unsigned rhythm_noise(FM_OPL *chip)
{
    OPLState *state = (OPLState *)chip;
    const unsigned bit = state->noise & 1u;
    if (chip->rate > 0 && chip->clock > 0) {
        const uint64_t period = (uint64_t)chip->rate * 72u;
        state->noise_phase += (unsigned)chip->clock;
        while (state->noise_phase >= period) {
            state->noise_phase -= period;
            state->noise = (state->noise >> 1) ^ ((state->noise & 1u) ? 0x400181u : 0u);
        }
    }
    return bit;
}

/* ---------- calculate rhythm block ---------- */
#define WHITE_NOISE_db 6.0
INLINE void OPL_CALC_RH(FM_OPL *chip, OPLModulation lfo)
{
	OPL_CH *CH = chip->P_CH;
	UINT32 env_tam,env_sd,env_top,env_hh;
	int whitenoise = rhythm_noise(chip)*(WHITE_NOISE_db/EG_STEP);
	INT32 tone8;

	OPL_SLOT *hi_hat = &CH[7].SLOT[SLOT1];
	OPL_SLOT *snare = &CH[7].SLOT[SLOT2];
	OPL_SLOT *tom = &CH[8].SLOT[SLOT1];
	OPL_SLOT *cymbal = &CH[8].SLOT[SLOT2];

	/* Bass drum uses serial routing and doubles the carrier output. */
	render_modulator(&CH[6], lfo, &feedback2);
	outd[0] += render_carrier(&CH[6], lfo, feedback2) * 2;

	/* SD  (17) = mul14[fnum7] + white noise
	 TAM (15) = mul15[fnum8]
	 TOP (18) = fnum6(mul18[fnum8]+whitenoise)
	 HH  (14) = fnum7(mul18[fnum8]+whitenoise) + white noise */
	env_sd =OPL_CALC_SLOT(snare, lfo.amplitude) + whitenoise;
	env_tam=OPL_CALC_SLOT(tom, lfo.amplitude);
	env_top=OPL_CALC_SLOT(cymbal, lfo.amplitude);
	env_hh =OPL_CALC_SLOT(hi_hat, lfo.amplitude) + whitenoise;

	advance_operator_phase(hi_hat, 2 * hi_hat->Incr, lfo.vibrato);
	advance_operator_phase(snare, CH[7].fc * 8, lfo.vibrato);
	advance_operator_phase(tom, tom->Incr, lfo.vibrato);
	advance_operator_phase(cymbal, CH[8].fc * 48, lfo.vibrato);

	tone8 = OP_OUT(cymbal,whitenoise,0 );

	/* SD */
	if( env_sd < EG_ENT-1 )
		outd[0] += OP_OUT(hi_hat,env_sd, 0)*8;
	/* TAM */
	if( env_tam < EG_ENT-1 )
		outd[0] += OP_OUT(tom,env_tam, 0)*2;
	/* TOP-CY */
	if( env_top < EG_ENT-1 )
		outd[0] += OP_OUT(snare,env_top,tone8)*2;
	/* HH */
	if( env_hh  < EG_ENT-1 )
		outd[0] += OP_OUT(snare,env_hh,tone8)*2;
}

/* ----------- initialize time tabls ----------- */
static void init_timetables( FM_OPL *OPL , int ARRATE , int DRRATE )
{
	int i;
	double rate;

	/* make attack rate & decay rate tables */
	for (i = 0;i < 4;i++) OPL->AR_TABLE[i] = OPL->DR_TABLE[i] = 0;
	for (i = 4;i <= 60;i++){
		rate  = OPL->freqbase;						/* frequency rate */
		if( i < 60 ) rate *= 1.0+(i&3)*0.25;		/* b0-1 : x1 , x1.25 , x1.5 , x1.75 */
		rate *= 1<<((i>>2)-1);						/* b2-5 : shift bit */
		rate *= (double)(EG_ENT<<ENV_BITS);
		OPL->AR_TABLE[i] = rate / ARRATE;
		OPL->DR_TABLE[i] = rate / DRRATE;
	}
	for (i = LAST_RATE_BASE; i < (int)(sizeof(OPL->AR_TABLE) / sizeof(OPL->AR_TABLE[0])); ++i)
	{
		OPL->AR_TABLE[i] = EG_AED-1;
		OPL->DR_TABLE[i] = OPL->DR_TABLE[60];
	}
#if 0
	for (i = 0;i < 64 ;i++){	/* make for overflow area */
		LOG(LOG_WAR,("rate %2d , ar %f ms , dr %f ms \n",i,
			((double)(EG_ENT<<ENV_BITS) / OPL->AR_TABLE[i]) * (1000.0 / OPL->rate),
			((double)(EG_ENT<<ENV_BITS) / OPL->DR_TABLE[i]) * (1000.0 / OPL->rate) ));
	}
#endif
}

static void build_total_level_table(INT32 *levels)
{
    int t;
    for (t = 0; t < EG_ENT - 1; ++t) {
        const double rate = ((1 << TL_BITS) - 1) / pow(10, EG_STEP * t / 20);
        levels[t] = (int)rate;
        levels[TL_MAX + t] = -levels[t];
    }
    for (; t < TL_MAX; ++t)
        levels[t] = levels[TL_MAX + t] = 0;
}

static void build_waveform_table(OPLSharedTables *tables)
{
    INT32 **waveforms = tables->waveforms;
    INT32 *levels = tables->total_level;
    /* Silence at 0 and 180 degrees, then fill the four quadrants. */
    waveforms[0] = waveforms[SIN_ENT / 2] = &levels[EG_ENT - 1];
    for (int s = 1; s <= SIN_ENT / 4; ++s) {
        const double sine = sin(2 * PI * s / SIN_ENT);
        const double decibels = 20 * log10(1 / sine);
        const int level = decibels / EG_STEP;
        waveforms[s] = waveforms[SIN_ENT / 2 - s] = &levels[level];
        waveforms[SIN_ENT / 2 + s] = waveforms[SIN_ENT - s] = &levels[TL_MAX + level];
    }
    for (int s = 0; s < SIN_ENT; ++s) {
        waveforms[SIN_ENT + s] = s < SIN_ENT / 2 ? waveforms[s] : &levels[EG_ENT];
        waveforms[2 * SIN_ENT + s] = waveforms[s % (SIN_ENT / 2)];
        waveforms[3 * SIN_ENT + s] =
            (s / (SIN_ENT / 4)) & 1 ? &levels[EG_ENT] : waveforms[2 * SIN_ENT + s];
    }
}

static void build_envelope_curve(void)
{
    for (int i = 0; i < EG_ENT; ++i) {
        const double attack = pow((double)(EG_ENT - 1 - i) / EG_ENT, 8) * EG_ENT;
        ENV_CURVE[i] = (int)attack;
        ENV_CURVE[(EG_DST >> ENV_BITS) + i] = i;
    }
    ENV_CURVE[EG_OFF >> ENV_BITS] = EG_ENT - 1;
}

static void build_modulation_tables(OPLSharedTables *tables)
{
    for (int i = 0; i < AMS_ENT; ++i) {
        const double amplitude = (1.0 + sin(2 * PI * i / AMS_ENT)) / 2;
        tables->amplitude[i] = (1.0 / EG_STEP) * amplitude;
        tables->amplitude[AMS_ENT + i] = (4.8 / EG_STEP) * amplitude;
    }
    for (int i = 0; i < VIB_ENT; ++i) {
        const double vibrato = (double)VIB_RATE * 0.06 * sin(2 * PI * i / VIB_ENT);
        tables->vibrato[i] = VIB_RATE + (vibrato * 0.07);
        tables->vibrato[VIB_ENT + i] = VIB_RATE + (vibrato * 0.14);
    }
}

static int open_shared_tables(void)
{
    OPLSharedTables *tables = malloc(sizeof(*tables));
    if (!tables)
        return 0;

    build_total_level_table(tables->total_level);
    build_waveform_table(tables);
#ifdef EASTWOOD_OPL_AVX2
    /* Eight consecutive noise outputs depend only on the low byte.
     * Pack them below the remaining state contribution of that byte. */
    for (unsigned i = 0; i < 256; ++i) {
        UINT32 n = i, bits = 0;
        for (unsigned j = 0; j < 8; ++j) {
            bits |= (n & 1u) << j;
            n = (n >> 1) ^ ((n & 1u) ? 0x400181u : 0u);
        }
        tables->noise_octet[i] = (n << 8) | bits;
    }
    for (int i = 0; i < 4 * SIN_ENT; ++i)
        tables->wave_offsets[i] = (INT32)(tables->waveforms[i] - tables->total_level);
#endif
    build_envelope_curve();
    build_modulation_tables(tables);
    shared_tables = tables;
    return 1;
}

/* CSM Key Controll */
INLINE void CSMKeyControll(OPL_CH *CH)
{
	OPL_SLOT *slot1 = &CH->SLOT[SLOT1];
	OPL_SLOT *slot2 = &CH->SLOT[SLOT2];
	/* all key off */
	OPL_KEYOFF(slot1);
	OPL_KEYOFF(slot2);
	/* total level latch */
	slot1->TLL = slot1->TL + (CH->ksl_base>>slot1->ksl);
	slot1->TLL = slot1->TL + (CH->ksl_base>>slot1->ksl);
	/* key on */
	CH->op1_out[0] = CH->op1_out[1] = 0;
	OPL_KEYON(slot1);
	OPL_KEYON(slot2);
}

/* ---------- opl initialize ---------- */
static void OPL_initalize(FM_OPL *OPL)
{
	int fn;

	/* frequency base */
	OPL->freqbase = (OPL->rate) ? ((double)OPL->clock / OPL->rate) / 72  : 0;
	/* Timer base time */
	OPL->TimerBase = 1.0/((double)OPL->clock / 72.0 );
	/* make time tables */
	init_timetables( OPL , OPL_ARRATE , OPL_DRRATE );
	/* make fnumber -> increment counter table */
	for( fn=0 ; fn < 1024 ; fn++ )
	{
		OPL->FN_TABLE[fn] = OPL->freqbase * fn * FREQ_RATE * (1<<7) / 2;
	}
	/* LFO freq.table */
	OPL->amsIncr = OPL->rate ? (double)AMS_ENT*(1<<AMS_SHIFT) / OPL->rate * 3.7 * ((double)OPL->clock/3600000) : 0;
	OPL->vibIncr = OPL->rate ? (double)VIB_ENT*(1<<VIB_SHIFT) / OPL->rate * 6.4 * ((double)OPL->clock/3600000) : 0;
}

/* Melodic keys and the bass drum both gate a pair of operators. */
static void set_channel_gate(OPL_CH *channel, int on)
{
    if (on) {
        channel->op1_out[0] = channel->op1_out[1] = 0;
        OPL_KEYON(&channel->SLOT[SLOT1]);
        OPL_KEYON(&channel->SLOT[SLOT2]);
    } else {
        OPL_KEYOFF(&channel->SLOT[SLOT1]);
        OPL_KEYOFF(&channel->SLOT[SLOT2]);
    }
}

static void write_rhythm_register(FM_OPL *opl, int value)
{
    static const struct {
        UINT8 mask;
        UINT8 channel;
        UINT8 slot;
    } percussion[] = {
        {0x08, 7, SLOT2}, /* snare drum */
        {0x04, 8, SLOT1}, /* tom-tom */
        {0x02, 8, SLOT2}, /* top cymbal */
        {0x01, 7, SLOT1}, /* hi-hat */
    };
    const UINT8 changed = opl->rythm ^ value;
    opl->ams_table = &shared_tables->amplitude[value & 0x80 ? AMS_ENT : 0];
    opl->vib_table = &shared_tables->vibrato[value & 0x40 ? VIB_ENT : 0];
    opl->rythm = value & 0x3f;
    if (!(opl->rythm & 0x20))
        return;

    if (changed & 0x10)
        set_channel_gate(&opl->P_CH[6], value & 0x10);

    for (size_t i = 0; i < sizeof(percussion) / sizeof(percussion[0]); ++i) {
        const UINT8 mask = percussion[i].mask;
        if (changed & mask) {
            OPL_SLOT *slot = &opl->P_CH[percussion[i].channel].SLOT[percussion[i].slot];
            if (value & mask)
                OPL_KEYON(slot);
            else
                OPL_KEYOFF(slot);
        }
    }
}

static void write_frequency_register(FM_OPL *opl, int reg, int value)
{
    const int channel_index = reg & 0x0f;
    UINT32 block_fnum;
    OPL_CH *channel;
    if (channel_index > 8)
        return;

    channel = &opl->P_CH[channel_index];
    if (!(reg & 0x10)) {
        /* A0-A8: low frequency byte. */
        block_fnum = (channel->block_fnum & 0x1f00) | value;
    } else {
        /* B0-B8: upper frequency bits, octave, and key-on edge. */
        const int keyon = (value >> 5) & 1;
        block_fnum = ((value & 0x1f) << 8) | (channel->block_fnum & 0xff);
        if (channel->keyon != keyon) {
            channel->keyon = keyon;
            set_channel_gate(channel, keyon);
        }
    }

    if (channel->block_fnum != block_fnum) {
        const int block_shift = 7 - (block_fnum >> 10);
        const int fnum = block_fnum & 0x3ff;
        channel->block_fnum = block_fnum;
        channel->ksl_base = KSL_TABLE[block_fnum >> 6];
        channel->fc = opl->FN_TABLE[fnum] >> block_shift;
        channel->kcode = block_fnum >> 9;
        if ((opl->mode & 0x40) && (block_fnum & 0x100))
            channel->kcode |= 1;
        CALC_FCSLOT(opl, channel, &channel->SLOT[SLOT1]);
        CALC_FCSLOT(opl, channel, &channel->SLOT[SLOT2]);
    }
}

static void notify_timer(FM_OPL *opl, int timer, int running)
{
    if (opl->TimerHandler) {
        const double interval = running ? (double)opl->T[timer] * opl->TimerBase : 0.0;
        opl->TimerHandler(opl->TimerParam + timer, interval);
    }
}

static void set_timer_enabled(FM_OPL *opl, int timer, UINT8 enabled)
{
    if (opl->st[timer] == enabled)
        return;
    opl->st[timer] = enabled;
    notify_timer(opl, timer, enabled);
}

static void write_timer_control(FM_OPL *opl, int value)
{
    if (value & 0x80) {
        /* Reset IRQ flags without changing timer enables or the mask. */
        OPL_STATUS_RESET(opl, 0x7f);
        return;
    }

    OPL_STATUS_RESET(opl, value & 0x78);
    OPL_STATUSMASK_SET(opl, ((~value) & 0x78) | 0x01);

    /* Preserve callback order: timer 2 transitions before timer 1. */
    set_timer_enabled(opl, 1, (value >> 1) & 1);
    set_timer_enabled(opl, 0, value & 1);
}

static void write_waveform_enable(FM_OPL *opl, int value)
{
    if (!(opl->type & OPL_TYPE_WAVESEL))
        return;

    opl->wavesel = value & 0x20;
    if (opl->wavesel)
        return;

    /* Compatibility mode restores the default sine wave on every slot. */
    for (int c = 0; c < opl->max_ch; ++c) {
        opl->P_CH[c].SLOT[SLOT1].wavetable = shared_tables->waveforms;
        opl->P_CH[c].SLOT[SLOT2].wavetable = shared_tables->waveforms;
    }
}

static void write_operator_register(FM_OPL *opl, int reg, int value)
{
    const int slot = slot_array[reg & 0x1f];
    if (slot == -1)
        return;

    switch (reg & 0xe0) {
    case 0x20: set_mul(opl, slot, value); break;
    case 0x40: set_ksl_tl(opl, slot, value); break;
    case 0x60: set_ar_dr(opl, slot, value); break;
    case 0x80: set_sl_rr(opl, slot, value); break;
    case 0xe0:
        if (opl->wavesel)
            opl->P_CH[slot / 2].SLOT[slot & 1].wavetable =
                &shared_tables->waveforms[(value & 3) * SIN_ENT];
        break;
    }
}

static void write_channel_routing(FM_OPL *opl, int reg, int value)
{
    const int index = reg & 0x0f;
    if (index > 8)
        return;

    OPL_CH *channel = &opl->P_CH[index];
    const int feedback = (value >> 1) & 7;
    channel->FB = feedback ? 9 - feedback : 0;
    channel->CON = value & 1;
    update_channel_routing(channel);
}

/* Write an OPL register. */
static void OPLWriteReg(FM_OPL *OPL, int r, int v)
{
	switch(r&0xe0)
	{
	case 0x00: /* 00-1f:controll */
		switch(r&0x1f)
		{
		case 0x01:
			write_waveform_enable(OPL, v);
			return;
		case 0x02:	/* Timer 1 */
			OPL->T[0] = (256-v)*4;
			break;
		case 0x03:	/* Timer 2 */
			OPL->T[1] = (256-v)*16;
			return;
		case 0x04: /* IRQ clear/mask and timer enables */
			write_timer_control(OPL, v);
			return;
#if BUILD_Y8950
		case 0x06:		/* Key Board OUT */
			if(OPL->type&OPL_TYPE_KEYBOARD)
			{
				if(OPL->keyboardhandler_w)
					OPL->keyboardhandler_w(OPL->keyboard_param,v);
				else
					LOG(LOG_WAR,("OPL:write unmapped KEYBOARD port\n"));
			}
			return;
		case 0x07:	/* DELTA-T controll : START,REC,MEMDATA,REPT,SPOFF,x,x,RST */
			if(OPL->type&OPL_TYPE_ADPCM)
				YM_DELTAT_ADPCM_Write(OPL->deltat,r-0x07,v);
			return;
		case 0x08:	/* MODE,DELTA-T : CSM,NOTESEL,x,x,smpl,da/ad,64k,rom */
			OPL->mode = v;
			v&=0x1f;	/* for DELTA-T unit */
		case 0x09:		/* START ADD */
		case 0x0a:
		case 0x0b:		/* STOP ADD  */
		case 0x0c:
		case 0x0d:		/* PRESCALE   */
		case 0x0e:
		case 0x0f:		/* ADPCM data */
		case 0x10: 		/* DELTA-N    */
		case 0x11: 		/* DELTA-N    */
		case 0x12: 		/* EG-CTRL    */
			if(OPL->type&OPL_TYPE_ADPCM)
				YM_DELTAT_ADPCM_Write(OPL->deltat,r-0x07,v);
			return;
#if 0
		case 0x15:		/* DAC data    */
		case 0x16:
		case 0x17:		/* SHIFT    */
			return;
		case 0x18:		/* I/O CTRL (Direction) */
			if(OPL->type&OPL_TYPE_IO)
				OPL->portDirection = v&0x0f;
			return;
		case 0x19:		/* I/O DATA */
			if(OPL->type&OPL_TYPE_IO)
			{
				OPL->portLatch = v;
				if(OPL->porthandler_w)
					OPL->porthandler_w(OPL->port_param,v&OPL->portDirection);
			}
			return;
		case 0x1a:		/* PCM data */
			return;
#endif
#endif
		}
		break;
	case 0x20:
	case 0x40:
	case 0x60:
	case 0x80:
	case 0xe0:
		write_operator_register(OPL, r, v);
		return;
	case 0xa0: /* frequency/key-on, or rhythm control */
		if (r == 0xbd)
			write_rhythm_register(OPL, v);
		else
			write_frequency_register(OPL, r, v);
		return;
	case 0xc0:
		write_channel_routing(OPL, r, v);
		return;
	}
}

static int retain_shared_tables(void)
{
    if (table_users == 0) {
        cur_chip = NULL;
        if (!open_shared_tables())
            return 0;
    }
    ++table_users;
    return 1;
}

static void release_shared_tables(void)
{
    if (table_users == 0 || --table_users != 0)
        return;
    cur_chip = NULL;
    free(shared_tables);
    shared_tables = NULL;
}

#if BUILD_YM3812 || BUILD_YM3526 || BUILD_Y8950
static void select_legacy_render_cache(FM_OPL *opl)
{
    if (opl == cur_chip)
        return;

    cur_chip = opl;
    SLOT7_1 = &opl->P_CH[7].SLOT[SLOT1];
    SLOT7_2 = &opl->P_CH[7].SLOT[SLOT2];
    SLOT8_1 = &opl->P_CH[8].SLOT[SLOT1];
    SLOT8_2 = &opl->P_CH[8].SLOT[SLOT2];
    amsIncr = opl->amsIncr;
    vibIncr = opl->vibIncr;
    ams_table = opl->ams_table;
    vib_table = opl->vib_table;
}

INLINE OPLModulation sample_modulation(UINT32 *am_count, UINT32 *vib_count)
{
    *am_count += amsIncr;
    *vib_count += vibIncr;
    const OPLModulation lfo = {
        ams_table[*am_count >> AMS_SHIFT],
        vib_table[*vib_count >> VIB_SHIFT],
    };
    return lfo;
}

INLINE void render_fm_channels(FM_OPL *chip, int rhythm, OPLModulation lfo)
{
    OPL_CH *channels = chip->P_CH;
    OPL_CH *end = channels + (rhythm ? 6 : 9);
    for (OPL_CH *channel = channels; channel < end; ++channel)
        OPL_CALC_CH(channel, lfo);
    if (rhythm)
        OPL_CALC_RH(chip, lfo);
}
#endif

#if (BUILD_YM3812 || BUILD_YM3526)
/*******************************************************************************/
/*		YM3812 local section                                                   */
/*******************************************************************************/

/* A finished melodic operator has neither an envelope transition nor
 * a phase update: render_modulator/render_carrier return zero before
 * touching Cnt. The legacy amplitude table is nonnegative. Do not apply
 * this to the percussion operators, which advance even at zero output. */
static int finished_melodic_slot(const OPL_SLOT *slot)
{
    return slot->evc == EG_OFF && slot->eve == EG_OFF+1 &&
           slot->evs == 0 && slot->TLL >= 0 && slot->TLL <= TL_MAX;
}

#ifdef EASTWOOD_OPL_AVX2
#ifdef EASTWOOD_OPL_TEST_HOOK
static unsigned opl_simd_calls_test;
static unsigned opl_avx512_calls_test, opl_dynamic_blocks_test, opl_transition_blocks_test, opl_partial_masks_test;
static unsigned opl_extended_calls_test, opl_feedback_blocks_test, opl_lfo_blocks_test;
static unsigned opl_rhythm_calls_test;
static int opl_rhythm_test = 1;
static int opl_serial_bass_test;
static unsigned opl_silent_bass_test;
#ifndef EASTWOOD_OPL_EXPERIMENTAL_BASS_FEEDBACK
static unsigned opl_audible_bass_test;
static int opl_pair_bass_test;
#endif
static int opl_backend_limit_test = 2; /* 0 scalar, 1 AVX2, 2 best available */
#endif

static int stable_melodic_slot(const OPL_SLOT *slot)
{
    return !slot->ams && !slot->vib && slot->evs == 0 &&
           slot->evc >= 0 && slot->evc <= EG_OFF && slot->evc < slot->eve &&
           slot->TLL >= 0 && slot->TLL <= TL_MAX;
}

/* Eight independent phase samples. No envelope transition, LFO, or
 * inter-sample feedback is permitted by the caller. Use the exact
 * legacy waveform/level tables, including silent waveform quadrants. */
__attribute__((target("avx2"),always_inline))
static inline __m256i stable_operator_avx2(OPL_SLOT *slot, __m256i modulation)
{
    const int env = slot->TLL + ENV_CURVE[slot->evc >> ENV_BITS];
    if (env >= EG_ENT - 1)
        return _mm256_setzero_si256();
    const __m256i phase = _mm256_add_epi32(_mm256_set1_epi32((INT32)slot->Cnt),
        _mm256_mullo_epi32(_mm256_set1_epi32((INT32)slot->Incr),
                           _mm256_setr_epi32(1,2,3,4,5,6,7,8)));
    slot->Cnt += 8u * slot->Incr;
    const __m256i index = _mm256_and_si256(
        _mm256_srli_epi32(_mm256_add_epi32(phase, modulation), FREQ_BITS - 11),
        _mm256_set1_epi32(SIN_ENT - 1));
    const INT32 *offsets = shared_tables->wave_offsets +
        (slot->wavetable - shared_tables->waveforms);
    const __m256i level = _mm256_i32gather_epi32(offsets, index, sizeof(INT32));
    return _mm256_i32gather_epi32(shared_tables->total_level + env, level, sizeof(INT32));
}

__attribute__((target("avx2"),noinline))
static void render_stable_channels_avx2(OPL_CH *const *active, int count, OPLSAMPLE *buf, int length)
{
    const __m256i zero = _mm256_setzero_si256();
    for (int i = 0; i < length; i += 8) {
        __m256i sum = zero;
        for (int c = 0; c < count; ++c) {
            OPL_CH *ch = active[c];
            const int env = ch->SLOT[0].TLL + ENV_CURVE[ch->SLOT[0].evc >> ENV_BITS];
            /* With no feedback, audible modulators leave history alone.
             * Silent modulators shift zeros into both history entries. */
            if (env >= EG_ENT - 1)
                ch->op1_out[0] = ch->op1_out[1] = 0;
            const __m256i mod = stable_operator_avx2(&ch->SLOT[0], zero);
            const __m256i car = stable_operator_avx2(&ch->SLOT[1], ch->CON ? zero : mod);
            sum = _mm256_add_epi32(sum, ch->CON ? _mm256_add_epi32(mod, car) : car);
            feedback2 = ch->CON ? 0 : _mm256_extract_epi32(mod, 7);
        }
        outd[0] = _mm256_extract_epi32(sum, 7);
        sum = _mm256_max_epi32(_mm256_set1_epi32(OPL_MINOUT),
                              _mm256_min_epi32(sum, _mm256_set1_epi32(OPL_MAXOUT)));
        sum = _mm256_srai_epi32(sum, OPL_OUTSB);
        const __m128i pcm = _mm_packs_epi32(_mm256_castsi256_si128(sum), _mm256_extracti128_si256(sum, 1));
        _mm_storeu_si128((__m128i *)(buf + i), pcm);
    }
}
/* Envelope transitions reuse the scalar state machine. Only valid
 * melodic envelope states are eligible for the vector path. */
static int dynamic_melodic_slot(const OPL_SLOT *slot)
{
    return slot->evs >= 0 &&
           slot->evc >= 0 && slot->evc <= EG_OFF &&
           slot->TLL >= 0 && slot->TLL <= TL_MAX;
}

__attribute__((target("avx512f,avx512bw"),always_inline))
static inline __m512i envelope_avx512(OPL_SLOT *slot, __m512i steps)
{
    const int64_t end = (int64_t)slot->evc + 16 * (int64_t)slot->evs;
    if (end < slot->eve && end <= EG_OFF) {
#ifdef EASTWOOD_OPL_TEST_HOOK
        ++opl_dynamic_blocks_test;
#endif
        const __m512i evc = _mm512_add_epi32(_mm512_set1_epi32(slot->evc),
            _mm512_mullo_epi32(_mm512_set1_epi32(slot->evs), steps));
        slot->evc = (INT32)end;
        return _mm512_add_epi32(_mm512_set1_epi32(slot->TLL),
            _mm512_i32gather_epi32(_mm512_srli_epi32(evc, ENV_BITS), ENV_CURVE, sizeof(INT32)));
    }
    /* Envelope transitions can change both the step and counter. Reuse
     * the scalar state machine for these uncommon blocks, in sample order. */
#ifdef EASTWOOD_OPL_TEST_HOOK
    ++opl_transition_blocks_test;
#endif
    UINT32 env[16];
    for (int j = 0; j < 16; ++j)
        env[j] = OPL_CALC_SLOT(slot, 0);
    return _mm512_loadu_si512(env);
}

/* Inclusive scan of modular unsigned per-sample phase advances. */
__attribute__((target("avx512f,avx512bw"),always_inline))
static inline __m512i prefix_avx512(__m512i x, __m512i steps)
{
    const __m512i lanes = _mm512_sub_epi32(steps, _mm512_set1_epi32(1));
    x = _mm512_add_epi32(x, _mm512_maskz_permutexvar_epi32(0xfffe,
        _mm512_sub_epi32(lanes, _mm512_set1_epi32(1)), x));
    x = _mm512_add_epi32(x, _mm512_maskz_permutexvar_epi32(0xfffc,
        _mm512_sub_epi32(lanes, _mm512_set1_epi32(2)), x));
    x = _mm512_add_epi32(x, _mm512_maskz_permutexvar_epi32(0xfff0,
        _mm512_sub_epi32(lanes, _mm512_set1_epi32(4)), x));
    return _mm512_add_epi32(x, _mm512_maskz_permutexvar_epi32(0xff00,
        _mm512_sub_epi32(lanes, _mm512_set1_epi32(8)), x));
}

__attribute__((target("avx512f,avx512bw"),always_inline))
static inline __m512i operator_avx512(OPL_SLOT *slot, __m512i modulation,
                                      __m512i steps, __mmask16 *audible_out,
                                      int extended, __m512i amps, __m512i vibes,
                                      int uniform_amp, int uniform_vib)
{
    const __m512i zero = _mm512_setzero_si512();
    /* Constant envelope: avoid the mask/prefix scan and indexed
     * per-lane envelope addition. Use the scalar envelope as the base
     * address, just as in the original AVX2 stable kernel. */
    const int am = extended && slot->ams;
    const int vib = extended && slot->vib;
    const int constant_am = !am || uniform_amp >= 0;
    const int constant_vib = !vib || uniform_vib >= 0;
    const UINT32 step = vib && constant_vib ? slot->Incr * (UINT32)uniform_vib / VIB_RATE : slot->Incr;
    if (slot->evs == 0 && slot->evc < slot->eve && constant_am && constant_vib) {
        const int env = slot->TLL + ENV_CURVE[slot->evc >> ENV_BITS] + (am ? uniform_amp : 0);
        if (env >= EG_ENT - 1) {
            *audible_out = 0;
            return zero;
        }
        *audible_out = 0xffffu;
        const __m512i phase = _mm512_add_epi32(_mm512_set1_epi32((INT32)slot->Cnt),
            _mm512_mullo_epi32(_mm512_set1_epi32((INT32)step), steps));
        slot->Cnt += 16u * step;
        const __m512i index = _mm512_and_si512(
            _mm512_srli_epi32(_mm512_add_epi32(phase, modulation), FREQ_BITS - 11),
            _mm512_set1_epi32(SIN_ENT - 1));
        const INT32 *offsets = shared_tables->wave_offsets +
            (slot->wavetable - shared_tables->waveforms);
        const __m512i level = _mm512_i32gather_epi32(index, offsets, sizeof(INT32));
        return _mm512_i32gather_epi32(level, shared_tables->total_level + env, sizeof(INT32));
    }
    __m512i env;
    if (extended && slot->evs == 0 && slot->evc < slot->eve)
        env = _mm512_set1_epi32(slot->TLL + ENV_CURVE[slot->evc >> ENV_BITS]);
    else
        env = envelope_avx512(slot, steps);
    if (am)
        env = _mm512_add_epi32(env, amps);
    const __mmask16 audible = _mm512_cmplt_epu32_mask(env, _mm512_set1_epi32(EG_ENT - 1));
    *audible_out = audible;
    if (!audible)
        return zero;
    const UINT32 initial_phase = slot->Cnt;
    __m512i increments;
    if (!constant_vib) {
        /* The legacy unsigned product wraps before division by 256. */
        increments = _mm512_srli_epi32(_mm512_mullo_epi32(
            _mm512_set1_epi32((INT32)slot->Incr), vibes), 8);
        increments = _mm512_maskz_mov_epi32(audible, increments);
        increments = prefix_avx512(increments, steps);
        slot->Cnt += (UINT32)_mm_extract_epi32(_mm512_extracti32x4_epi32(increments, 3), 3);
    } else {
        __m512i counts = steps;
        unsigned advance = 16;
        if (audible != 0xffffu) {
#ifdef EASTWOOD_OPL_TEST_HOOK
            ++opl_partial_masks_test;
#endif
            counts = prefix_avx512(_mm512_maskz_mov_epi32(audible, _mm512_set1_epi32(1)), steps);
            advance = (unsigned)__builtin_popcount((unsigned)audible);
        }
        increments = _mm512_mullo_epi32(_mm512_set1_epi32((INT32)step), counts);
        slot->Cnt += advance * step;
    }
    const __m512i phase = _mm512_add_epi32(_mm512_set1_epi32((INT32)initial_phase), increments);
    const __m512i index = _mm512_and_si512(
        _mm512_srli_epi32(_mm512_add_epi32(phase, modulation), FREQ_BITS - 11),
        _mm512_set1_epi32(SIN_ENT - 1));
    const INT32 *offsets = shared_tables->wave_offsets +
        (slot->wavetable - shared_tables->waveforms);
    const __m512i level = _mm512_mask_i32gather_epi32(zero, audible, index, offsets, sizeof(INT32));
    return _mm512_mask_i32gather_epi32(zero, audible,
        _mm512_add_epi32(level, env), shared_tables->total_level, sizeof(INT32));
}

__attribute__((target("avx512f,avx512bw"),always_inline))
static inline INT32 last_avx512(__m512i v)
{
    return _mm_extract_epi32(_mm512_extracti32x4_epi32(v, 3), 3);
}

__attribute__((target("avx512f,avx512bw"),noinline))
static void render_channels_avx512(OPL_CH *const *active, int count, OPLSAMPLE *buf, int length)
{
    const __m512i zero = _mm512_setzero_si512();
    const __m512i steps = _mm512_setr_epi32(1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16);
    for (int i = 0; i < length; i += 16) {
        __m512i sum = zero;
        for (int c = 0; c < count; ++c) {
            OPL_CH *ch = active[c];
            __mmask16 audible, car_audible;
            const __m512i mod = operator_avx512(&ch->SLOT[0], zero, steps, &audible, 0, zero, zero, 0, 0);
            /* FB=0: audible samples leave history unchanged; each silent
             * sample shifts in one zero, regardless of its position. */
            const unsigned silent = (unsigned)(~audible) & 0xffffu;
            if (silent) {
                ch->op1_out[1] = (silent & (silent - 1)) ? 0 : ch->op1_out[0];
                ch->op1_out[0] = 0;
            }
            const __m512i car = operator_avx512(&ch->SLOT[1], ch->CON ? zero : mod, steps, &car_audible, 0, zero, zero, 0, 0);
            sum = _mm512_add_epi32(sum, ch->CON ? _mm512_add_epi32(mod, car) : car);
            feedback2 = ch->CON ? 0 : last_avx512(mod);
        }
        outd[0] = last_avx512(sum);
        sum = _mm512_max_epi32(_mm512_set1_epi32(OPL_MINOUT),
                              _mm512_min_epi32(sum, _mm512_set1_epi32(OPL_MAXOUT)));
        sum = _mm512_srai_epi32(sum, OPL_OUTSB);
        _mm256_storeu_si256((__m256i *)(buf + i), _mm512_cvtsepi32_epi16(sum));
    }
}

/* Percussion phases advance even when their output is silent. */
__attribute__((target("avx512f,avx512bw"),always_inline))
static inline __m512i drum_phase(OPL_SLOT *slot, UINT32 step, __m512i vibes, __m512i steps)
{
    const __m512i delta = _mm512_set1_epi32((INT32)step);
    const __m512i offsets = slot->vib
        ? prefix_avx512(_mm512_srli_epi32(_mm512_mullo_epi32(delta, vibes), 8), steps)
        : _mm512_mullo_epi32(delta, steps);
    const __m512i phase = _mm512_add_epi32(_mm512_set1_epi32((INT32)slot->Cnt), offsets);
    slot->Cnt = (UINT32)last_avx512(phase);
    return phase;
}

__attribute__((target("avx512f,avx512bw"),always_inline))
static inline __m512i drum_sample(OPL_SLOT *slot, __m512i phase, __m512i env)
{
    const __mmask16 audible = _mm512_cmplt_epu32_mask(env, _mm512_set1_epi32(EG_ENT - 1));
    if (!audible) return _mm512_setzero_si512();
    const INT32 *offsets = shared_tables->wave_offsets + (slot->wavetable - shared_tables->waveforms);
    const __m512i index = _mm512_and_si512(_mm512_srli_epi32(phase, FREQ_BITS - 11),
                                           _mm512_set1_epi32(SIN_ENT - 1));
    const __m512i level = _mm512_i32gather_epi32(index, offsets, sizeof(INT32));
    return _mm512_mask_i32gather_epi32(_mm512_setzero_si512(), audible,
        _mm512_add_epi32(level, env), shared_tables->total_level, sizeof(INT32));
}

/* For common OPL rates (including 44.1 and 48 kHz), each sample
 * consumes one tick plus at most three extra ticks over the block.
 * Select the bit BEFORE each clock update, as in rhythm_noise. */
__attribute__((target("avx512f,avx512bw"),always_inline))
static inline __m512i noise_avx512(FM_OPL *chip, __m512i steps)
{
    OPLState *state = (OPLState *)chip;
    const uint64_t period = (uint64_t)chip->rate * 72u;
    const UINT32 gain = (UINT32)(WHITE_NOISE_db / EG_STEP);
    if (chip->rate <= 0 || chip->clock <= 0 || period > (unsigned)chip->clock ||
        period > 0x1fffffffu || state->noise_phase >= period ||
        16u * ((unsigned)chip->clock - period) > 3u * period) {
        _Alignas(64) UINT32 samples[16];
        for (int j = 0; j < 16; ++j) samples[j] = rhythm_noise(chip) * gain;
        return _mm512_loadu_si512(samples);
    }
    UINT32 n = state->noise, bits = 0;
    for (unsigned j = 0; j < 16; j += 8) {
        const UINT32 entry = shared_tables->noise_octet[n & 255u];
        bits |= (entry & 255u) << j;
        n = (n ^ entry) >> 8;
    }
    const UINT32 extra = (unsigned)chip->clock - (UINT32)period;
    const __m512i lanes = _mm512_sub_epi32(steps, _mm512_set1_epi32(1));
    const __m512i phase = _mm512_add_epi32(_mm512_set1_epi32((INT32)state->noise_phase),
        _mm512_mullo_epi32(lanes, _mm512_set1_epi32(extra)));
    __m512i ticks = lanes;
    state->noise_phase += 16u * extra;
    for (unsigned j = 1; state->noise_phase >= period; ++j) {
        state->noise_phase -= period;
        bits |= (n & 1u) << (15 + j);
        n = (n >> 1) ^ ((n & 1u) ? 0x400181u : 0u);
        const __mmask16 carry = _mm512_cmpge_epu32_mask(phase, _mm512_set1_epi32((INT32)(j * period)));
        ticks = _mm512_mask_add_epi32(ticks, carry, ticks, _mm512_set1_epi32(1));
    }
    state->noise = n;
    return _mm512_and_si512(_mm512_set1_epi32(gain),
        _mm512_sub_epi32(_mm512_setzero_si512(), _mm512_and_si512(
            _mm512_srlv_epi32(_mm512_set1_epi32(bits), ticks), _mm512_set1_epi32(1))));
}

__attribute__((target("avx512f,avx512bw"),always_inline))
static inline __m512i other_drums_avx512(OPL_CH *ch, __m512i amps, __m512i vibes, __m512i steps,
                                         __m512i bass, __m512i white)
{
    OPL_SLOT *hat = &ch[7].SLOT[0], *snare = &ch[7].SLOT[1];
    OPL_SLOT *tom = &ch[8].SLOT[0], *cymbal = &ch[8].SLOT[1];
    OPL_SLOT *slots[] = {hat, snare, tom, cymbal};
    __m512i env[4];
    for (int k = 0; k < 4; ++k) {
        env[k] = envelope_avx512(slots[k], steps);
        if (slots[k]->ams) env[k] = _mm512_add_epi32(env[k], amps);
    }
    const __m512i hp = drum_phase(hat, 2u * hat->Incr, vibes, steps);
    const __m512i sp = drum_phase(snare, ch[7].fc * 8u, vibes, steps);
    const __m512i tp = drum_phase(tom, tom->Incr, vibes, steps);
    const __m512i cp = drum_phase(cymbal, ch[8].fc * 48u, vibes, steps);
    /* Match the cross-wired phase and envelope sources in OPL_CALC_RH. */
    const __m512i tone = _mm512_add_epi32(sp, drum_sample(cymbal, cp, white));
    const __m512i sd = drum_sample(hat, hp, _mm512_add_epi32(env[1], white));
    const __m512i hh = drum_sample(snare, tone, _mm512_add_epi32(env[0], white));
    const __m512i top = drum_sample(snare, tone, env[3]);
    const __m512i tam = drum_sample(tom, tp, env[2]);
    return _mm512_add_epi32(_mm512_add_epi32(bass, _mm512_slli_epi32(sd, 3)),
        _mm512_slli_epi32(_mm512_add_epi32(tam, _mm512_add_epi32(hh, top)), 1));
}

__attribute__((target("avx512f,avx512bw"),noinline))
static __m512i render_drums_avx512(FM_OPL *chip, __m512i amps, __m512i vibes, __m512i steps,
                                  int uniform_amp, int uniform_vib)
{
    OPL_CH *ch = chip->P_CH;
    const __m512i white = noise_avx512(chip, steps);
    OPL_CH *bd = &ch[6];
    __m512i bass;
#ifndef EASTWOOD_OPL_EXPERIMENTAL_BASS_FEEDBACK
    if (bd->FB) {
        const OPL_SLOT *m = &bd->SLOT[0];
        /* Tremolo only adds attenuation. A stationary modulator already
         * below the cutoff cannot become audible inside this block.
         * Sixteen zero samples flush both taps without advancing phase. */
        if (!m->evs && m->evc < m->eve &&
#ifdef EASTWOOD_OPL_TEST_HOOK
            !opl_serial_bass_test &&
#endif
            m->TLL + ENV_CURVE[m->evc >> ENV_BITS] >= EG_ENT - 1) {
#ifdef EASTWOOD_OPL_TEST_HOOK
            ++opl_silent_bass_test;
#endif
            bd->op1_out[0] = bd->op1_out[1] = feedback2 = 0;
            __mmask16 audible;
            const __m512i car = operator_avx512(&bd->SLOT[1], _mm512_setzero_si512(),
                steps, &audible, 1, amps, vibes, uniform_amp, uniform_vib);
            bass = _mm512_slli_epi32(car, 1);
#ifdef EASTWOOD_OPL_TEST_HOOK
        /* Benchmark candidate only: pair scheduling can regress on
         * sparse mixes. Keep production feedback on the scalar path. */
        } else if (opl_pair_bass_test && !m->evs && m->evc < m->eve &&
                   !bd->SLOT[1].evs && bd->SLOT[1].evc < bd->SLOT[1].eve &&
                   uniform_amp >= 0 && uniform_vib >= 0 &&
                   m->TLL + ENV_CURVE[m->evc >> ENV_BITS] + (m->ams ? uniform_amp : 0) < EG_ENT - 1 &&
                   bd->SLOT[1].TLL + ENV_CURVE[bd->SLOT[1].evc >> ENV_BITS] +
                       (bd->SLOT[1].ams ? uniform_amp : 0) < EG_ENT - 1) {
            ++opl_audible_bass_test;
            /* Both operators stay audible. Process pairs so the first
             * carrier lookup can overlap the next feedback lookup. */
            OPL_SLOT *c = &bd->SLOT[1];
            const int em = m->TLL + ENV_CURVE[m->evc >> ENV_BITS] + (m->ams ? uniform_amp : 0);
            const int ec = c->TLL + ENV_CURVE[c->evc >> ENV_BITS] + (c->ams ? uniform_amp : 0);
            const UINT32 dm = m->vib ? m->Incr * uniform_vib / VIB_RATE : m->Incr;
            const UINT32 dc = c->vib ? c->Incr * uniform_vib / VIB_RATE : c->Incr;
            UINT32 pm = m->Cnt, pc = c->Cnt;
            INT32 x = bd->op1_out[0], y = bd->op1_out[1];
            const unsigned shift = bd->FB;
            _Alignas(64) INT32 samples[16];
            for (int j = 0; j < 16; j += 2) {
                pm += dm;
                y = m->wavetable[((pm + ((x + y) >> shift)) >> (FREQ_BITS - 11)) & (SIN_ENT - 1)][em];
                pm += dm;
                x = m->wavetable[((pm + ((x + y) >> shift)) >> (FREQ_BITS - 11)) & (SIN_ENT - 1)][em];
                pc += dc;
                samples[j] = 2 * c->wavetable[((pc + y) >> (FREQ_BITS - 11)) & (SIN_ENT - 1)][ec];
                pc += dc;
                samples[j+1] = 2 * c->wavetable[((pc + x) >> (FREQ_BITS - 11)) & (SIN_ENT - 1)][ec];
            }
            bd->SLOT[0].Cnt = pm;
            c->Cnt = pc;
            bd->op1_out[0] = feedback2 = x;
            bd->op1_out[1] = y;
            bass = _mm512_loadu_si512(samples);
#endif
        } else {
            _Alignas(64) INT32 samples[16];
            _Alignas(64) INT32 a[16], v[16];
            _mm512_storeu_si512(a, amps);
            _mm512_storeu_si512(v, vibes);
            for (int j = 0; j < 16; ++j) {
                const OPLModulation lfo = {a[j], v[j]};
                render_modulator(bd, lfo, &feedback2);
                samples[j] = render_carrier(bd, lfo, feedback2) * 2;
            }
            bass = _mm512_loadu_si512(samples);
        }
    } else
#endif
    {
        __mmask16 audible;
        __m512i mod;
#ifdef EASTWOOD_OPL_EXPERIMENTAL_BASS_FEEDBACK
        if (bd->FB) {
            /* Feedback depends on the two preceding outputs. Compute phase
             * and envelope in parallel, then resolve the waveform in order. */
            OPL_SLOT *slot = &bd->SLOT[0];
            __m512i levels = envelope_avx512(slot, steps);
            if (slot->ams) levels = _mm512_add_epi32(levels, amps);
            audible = _mm512_cmplt_epu32_mask(levels, _mm512_set1_epi32(EG_ENT - 1));
            __m512i offsets;
            if (audible == 0xffffu && (!slot->vib || uniform_vib >= 0)) {
                const UINT32 step = slot->vib ? slot->Incr * (UINT32)uniform_vib / VIB_RATE : slot->Incr;
                offsets = _mm512_mullo_epi32(steps, _mm512_set1_epi32((INT32)step));
            } else {
                __m512i delta = _mm512_set1_epi32((INT32)slot->Incr);
                if (slot->vib) delta = _mm512_srli_epi32(_mm512_mullo_epi32(delta, vibes), 8);
                offsets = prefix_avx512(_mm512_maskz_mov_epi32(audible, delta), steps);
            }
            const __m512i phases = _mm512_add_epi32(_mm512_set1_epi32((INT32)slot->Cnt), offsets);
            slot->Cnt = (UINT32)last_avx512(phases);
            _Alignas(64) UINT32 phase[16], level[16];
            _Alignas(64) INT32 samples[16];
            _mm512_storeu_si512(phase, phases);
            _mm512_storeu_si512(level, levels);
            INT32 prev = bd->op1_out[0], older = bd->op1_out[1];
            for (int j = 0; j < 16; ++j) {
                INT32 sample = 0;
                if (level[j] < EG_ENT - 1) {
                    const UINT32 angle = phase[j] + ((prev + older) >> bd->FB);
                    sample = slot->wavetable[(angle >> (FREQ_BITS - 11)) & (SIN_ENT - 1)][level[j]];
                }
                older = prev;
                samples[j] = prev = sample;
            }
            bd->op1_out[0] = prev;
            bd->op1_out[1] = older;
            mod = _mm512_loadu_si512(samples);
        } else
#endif
        {
            mod = operator_avx512(&bd->SLOT[0], _mm512_setzero_si512(), steps, &audible,
                                  1, amps, vibes, uniform_amp, uniform_vib);
            const unsigned silent = (unsigned)(~audible) & 0xffffu;
            if (silent) {
                bd->op1_out[1] = (silent & (silent - 1)) ? 0 : bd->op1_out[0];
                bd->op1_out[0] = 0;
            }
        }
        feedback2 = last_avx512(mod);
        bass = _mm512_slli_epi32(operator_avx512(&bd->SLOT[1], mod, steps,
            &audible, 1, amps, vibes, uniform_amp, uniform_vib), 1);
    }
    return other_drums_avx512(ch, amps, vibes, steps, bass, white);
}

/* One chip sample per iteration, one independent channel per lane.
 * Restrict this kernel to steady, audible operators without LFO. */
#ifdef EASTWOOD_OPL_TEST_HOOK
static unsigned channelBlocks, dynamicChannelBlocks;
static int dynamicThreshold;
static int channelThreshold = 7;
#endif

__attribute__((target("avx512f,avx512bw"),always_inline))
static inline __m512i channel_lookup_avx512(__m512i phase, __m512i wave, __m512i level, __mmask16 mask)
{
    const __m512i index = _mm512_add_epi32(wave, _mm512_and_si512(
        _mm512_srli_epi32(phase, FREQ_BITS - 11), _mm512_set1_epi32(SIN_ENT - 1)));
    const __m512i offset = _mm512_mask_i32gather_epi32(_mm512_setzero_si512(),
        mask, index, shared_tables->wave_offsets, 4);
    return _mm512_mask_i32gather_epi32(_mm512_setzero_si512(), mask,
        _mm512_add_epi32(offset, level), shared_tables->total_level, 4);
}

__attribute__((target("avx512f,avx512bw"),noinline))
static void render_feedback_avx512(OPL_CH *const *active, int count, INT16 *buf, int length)
{
#ifdef EASTWOOD_OPL_TEST_HOOK
    ++channelBlocks;
#endif
    _Alignas(64) UINT32 phase[2][16] = {0}, step[2][16] = {0};
    _Alignas(64) INT32 wave[2][16] = {0}, env[2][16] = {0};
    _Alignas(64) INT32 prev[16] = {0}, old[16] = {0}, shift[16] = {0};
    __mmask16 additive = 0;
    const __mmask16 mask = (1u << count) - 1;
    for (int k = 0; k < count; ++k) {
        OPL_CH *ch = active[k];
        for (int op = 0; op < 2; ++op) {
            OPL_SLOT *s = &ch->SLOT[op];
            phase[op][k] = s->Cnt;
            step[op][k] = s->Incr;
            wave[op][k] = (INT32)(s->wavetable - shared_tables->waveforms);
            env[op][k] = s->TLL + ENV_CURVE[s->evc >> ENV_BITS];
        }
        prev[k] = ch->op1_out[0];
        old[k] = ch->op1_out[1];
        shift[k] = ch->FB;
        if (ch->CON) additive |= 1u << k;
    }
    __m512i m = _mm512_load_si512(phase[0]), c = _mm512_load_si512(phase[1]);
    __m512i x = _mm512_load_si512(prev), y = _mm512_load_si512(old);
    const __m512i dm = _mm512_load_si512(step[0]), dc = _mm512_load_si512(step[1]);
    const __m512i wm = _mm512_load_si512(wave[0]), wc = _mm512_load_si512(wave[1]);
    const __m512i em = _mm512_load_si512(env[0]), ec = _mm512_load_si512(env[1]);
    const __m512i shifts = _mm512_load_si512(shift);
    for (int j = 0; j < length; ++j) {
        m = _mm512_add_epi32(m, dm);
        c = _mm512_add_epi32(c, dc);
        const __m512i fb = _mm512_srav_epi32(_mm512_add_epi32(x, y), shifts);
        y = x;
        x = channel_lookup_avx512(_mm512_add_epi32(m, fb), wm, em, mask);
        const __m512i angle = _mm512_mask_add_epi32(c, mask & ~additive, c, x);
        const __m512i car = channel_lookup_avx512(angle, wc, ec, mask);
        outd[0] = _mm512_reduce_add_epi32(_mm512_mask_add_epi32(car, additive, car, x));
        buf[j] = Limit(outd[0], OPL_MAXOUT, OPL_MINOUT) >> OPL_OUTSB;
    }
    _mm512_store_si512(phase[0], m);
    _mm512_store_si512(phase[1], c);
    _mm512_store_si512(prev, x);
    _mm512_store_si512(old, y);
    for (int k = 0; k < count; ++k) {
        active[k]->SLOT[0].Cnt = phase[0][k];
        active[k]->SLOT[1].Cnt = phase[1][k];
        active[k]->op1_out[0] = prev[k];
        active[k]->op1_out[1] = old[k];
    }
    feedback2 = active[count-1]->CON ? 0 : prev[count-1];
}

__attribute__((target("avx512f,avx512bw"),noinline))
static void render_dynamic_channels(FM_OPL *chip, OPL_CH *const *active, int count, INT16 *buf, int length, int rhythm)
{
#ifdef EASTWOOD_OPL_TEST_HOOK
    ++dynamicChannelBlocks;
#endif
    _Alignas(64) UINT32 phase[2][16] = {0}, step[2][16] = {0};
    _Alignas(64) INT32 wave[2][16] = {0}, env[2][16] = {0};
    _Alignas(64) INT32 prev[16] = {0}, old[16] = {0}, shift[16] = {0};
    _Alignas(64) INT32 counter[2][16] = {0}, rate[2][16] = {0}, limit[2][16] = {0};
    __mmask16 am[2] = {0}, vib[2] = {0}, additive = 0;
    /* The final rhythm lane always uses serial routing and double gain. */
    const __mmask16 bass = rhythm ? 1u << (count-1) : 0;
    const __mmask16 mask = (1u << count) - 1;
    for (int k = 0; k < count; ++k) {
        OPL_CH *ch = active[k];
        for (int op = 0; op < 2; ++op) {
            OPL_SLOT *s = &ch->SLOT[op];
            phase[op][k] = s->Cnt;
            step[op][k] = s->Incr;
            wave[op][k] = (INT32)(s->wavetable - shared_tables->waveforms);
            env[op][k] = s->TLL;
            counter[op][k] = s->evc;
            rate[op][k] = s->evs;
            limit[op][k] = s->eve;
            if (s->ams) am[op] |= 1u << k;
            if (s->vib) vib[op] |= 1u << k;
        }
        prev[k] = ch->op1_out[0];
        old[k] = ch->op1_out[1];
        shift[k] = ch->FB;
        if (ch->CON) additive |= 1u << k;
    }
    __m512i m = _mm512_load_si512(phase[0]), c = _mm512_load_si512(phase[1]);
    __m512i x = _mm512_load_si512(prev), y = _mm512_load_si512(old);
    const __m512i dm = _mm512_load_si512(step[0]), dc = _mm512_load_si512(step[1]);
    const __m512i wm = _mm512_load_si512(wave[0]), wc = _mm512_load_si512(wave[1]);
    const __m512i em = _mm512_load_si512(env[0]), ec = _mm512_load_si512(env[1]);
    const __m512i shifts = _mm512_load_si512(shift);
    additive &= ~bass;
    UINT32 ac = chip->amsCnt, vc = chip->vibCnt;
    const __m512i steps = _mm512_setr_epi32(1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16);
    _Alignas(64) INT32 drums[16] = {0};
    for (int j = 0; j < length; ++j) {
        if (rhythm && !(j & 15)) {
            const __m512i av = _mm512_add_epi32(_mm512_set1_epi32(ac),
                _mm512_mullo_epi32(steps, _mm512_set1_epi32(amsIncr)));
            const __m512i vv = _mm512_add_epi32(_mm512_set1_epi32(vc),
                _mm512_mullo_epi32(steps, _mm512_set1_epi32(vibIncr)));
            _mm512_store_si512(drums, other_drums_avx512(chip->P_CH,
                _mm512_i32gather_epi32(_mm512_srli_epi32(av, AMS_SHIFT), ams_table, 4),
                _mm512_i32gather_epi32(_mm512_srli_epi32(vv, VIB_SHIFT), vib_table, 4),
                steps, _mm512_setzero_si512(), noise_avx512(chip, steps)));
        }
        const OPLModulation lfo = sample_modulation(&ac, &vc);
        __m512i levels[2], delta[2];
        __mmask16 audible[2];
        for (int op = 0; op < 2; ++op) {
            __m512i pos = _mm512_add_epi32(_mm512_load_si512(counter[op]), _mm512_load_si512(rate[op]));
            unsigned changed = mask & _mm512_cmpge_epi32_mask(pos, _mm512_load_si512(limit[op]));
            /* Only boundary lanes need the original envelope state machine. */
            while (changed) {
                const unsigned k = __builtin_ctz(changed);
                OPL_SLOT *slot = &active[k]->SLOT[op];
                slot->evc = counter[op][k];
                OPL_CALC_SLOT(slot, 0);
                rate[op][k] = slot->evs;
                limit[op][k] = slot->eve;
                pos = _mm512_mask_set1_epi32(pos, 1u << k, slot->evc);
                changed &= changed - 1;
            }
            _mm512_store_si512(counter[op], pos);
            const __m512i curve = _mm512_i32gather_epi32(_mm512_srli_epi32(pos, ENV_BITS), ENV_CURVE, 4);
            levels[op] = _mm512_add_epi32(curve, op ? ec : em);
            levels[op] = _mm512_mask_add_epi32(levels[op], am[op], levels[op],
                                                _mm512_set1_epi32(lfo.amplitude));
            audible[op] = mask & _mm512_cmplt_epu32_mask(levels[op], _mm512_set1_epi32(EG_ENT-1));
            const __m512i inc = op ? dc : dm;
            delta[op] = _mm512_mask_mov_epi32(inc, vib[op], _mm512_srli_epi32(
                _mm512_mullo_epi32(inc, _mm512_set1_epi32(lfo.vibrato)), 8));
        }
        m = _mm512_mask_add_epi32(m, audible[0], m, delta[0]);
        c = _mm512_mask_add_epi32(c, audible[1], c, delta[1]);
        const __m512i fb = _mm512_srav_epi32(_mm512_add_epi32(x, y), shifts);
        y = x;
        x = channel_lookup_avx512(_mm512_add_epi32(m, fb), wm, levels[0], audible[0]);
        const __m512i angle = _mm512_mask_add_epi32(c, mask & ~additive, c, x);
        const __m512i car = channel_lookup_avx512(angle, wc, levels[1], audible[1]);
        const __m512i mix = _mm512_mask_add_epi32(car, additive, car, x);
        outd[0] = drums[j & 15] + _mm512_reduce_add_epi32(_mm512_mask_add_epi32(mix, bass, mix, car));
        buf[j] = Limit(outd[0], OPL_MAXOUT, OPL_MINOUT) >> OPL_OUTSB;
    }
    _mm512_store_si512(phase[0], m);
    _mm512_store_si512(phase[1], c);
    _mm512_store_si512(prev, x);
    _mm512_store_si512(old, y);
    for (int k = 0; k < count; ++k) {
        active[k]->SLOT[0].evc = counter[0][k];
        active[k]->SLOT[1].evc = counter[1][k];
        active[k]->SLOT[0].Cnt = phase[0][k];
        active[k]->SLOT[1].Cnt = phase[1][k];
        active[k]->op1_out[0] = prev[k];
        active[k]->op1_out[1] = old[k];
    }
    feedback2 = !rhythm && active[count-1]->CON ? 0 : prev[count-1];
}

static int parallel_feedback_ready(OPL_CH *const *active, int count)
{
#ifdef EASTWOOD_OPL_TEST_HOOK
    if (count < channelThreshold) return 0;
#else
    if (count < 7) return 0;
#endif
    for (int k = 0; k < count; ++k) {
        if (!active[k]->FB) return 0;
        for (int op = 0; op < 2; ++op) {
            const OPL_SLOT *slot = &active[k]->SLOT[op];
            if (!stable_melodic_slot(slot) ||
                slot->TLL + ENV_CURVE[slot->evc >> ENV_BITS] >= EG_ENT - 1)
                return 0;
        }
    }
    return 1;
}

static int dynamic_channels_ready(OPL_CH *const *active, int count)
{
    /* Gather cost varies by microarchitecture. The dynamic path lost
     * on EPYC, so keep the previous renderer outside the Intel path.
     * Feature and OS-state checks have already passed at dispatch. */
#ifdef EASTWOOD_OPL_TEST_HOOK
    if (dynamicThreshold) {
        if (count < dynamicThreshold) return 0;
    } else
#endif
    if (count < 7 || !__builtin_cpu_is("intel")) return 0;
    for (int k = 0; k < count; ++k)
        if (!active[k]->FB) return 0;
    return 1;
}

/* Across-time synthesis for mixed melodic channels. The first operator
 * with feedback is a recurrence, so only that operator runs in sample
 * order; the carrier and independent modulators can still use SIMD. */
__attribute__((target("avx512f,avx512bw"),noinline))
static void render_mixed_channels_avx512(OPL_CH *const *active, int count, OPLSAMPLE *buf, int length,
                                         UINT32 am, UINT32 vib, FM_OPL *rhythm)
{
    const __m512i zero = _mm512_setzero_si512();
    const __m512i steps = _mm512_setr_epi32(1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16);
    int any_feedback = 0, any_am = !!rhythm, any_vib = !!rhythm;
    for (int c = 0; c < count; ++c) {
        const OPL_CH *ch = active[c];
        any_feedback |= !!ch->FB;
        any_am |= !!(ch->SLOT[0].ams || ch->SLOT[1].ams);
        any_vib |= !!(ch->SLOT[0].vib || ch->SLOT[1].vib);
    }
    for (int i = 0; i < length; i += 16) {
        const __m512i amps = any_am ? _mm512_i32gather_epi32(_mm512_srli_epi32(
            _mm512_add_epi32(_mm512_set1_epi32((INT32)am),
                _mm512_mullo_epi32(_mm512_set1_epi32(amsIncr), steps)), AMS_SHIFT), ams_table, sizeof(INT32)) : zero;
        const __m512i vibes = any_vib ? _mm512_i32gather_epi32(_mm512_srli_epi32(
            _mm512_add_epi32(_mm512_set1_epi32((INT32)vib),
                _mm512_mullo_epi32(_mm512_set1_epi32(vibIncr), steps)), VIB_SHIFT), vib_table, sizeof(INT32)) : zero;
        am += 16u * (UINT32)amsIncr;
        vib += 16u * (UINT32)vibIncr;
        int uniform_amp = _mm_cvtsi128_si32(_mm512_castsi512_si128(amps));
        int uniform_vib = _mm_cvtsi128_si32(_mm512_castsi512_si128(vibes));
        if (_mm512_cmpneq_epi32_mask(amps, _mm512_set1_epi32(uniform_amp))) uniform_amp = -1;
        if (_mm512_cmpneq_epi32_mask(vibes, _mm512_set1_epi32(uniform_vib))) uniform_vib = -1;
        _Alignas(64) INT32 am_values[16], vib_values[16];
        if (any_feedback) {
            _mm512_storeu_si512(am_values, amps);
            _mm512_storeu_si512(vib_values, vibes);
        }
#ifdef EASTWOOD_OPL_TEST_HOOK
        if (any_am || any_vib) ++opl_lfo_blocks_test;
#endif
        __m512i sum = zero;
        for (int c = 0; c < count; ++c) {
            OPL_CH *ch = active[c];
            __mmask16 audible, car_audible;
            __m512i mod;
            if (ch->FB) {
#ifdef EASTWOOD_OPL_TEST_HOOK
                ++opl_feedback_blocks_test;
#endif
                _Alignas(64) INT32 samples[16];
                for (int j = 0; j < 16; ++j) {
                    const OPLModulation lfo = {am_values[j], vib_values[j]};
                    render_modulator(ch, lfo, &samples[j]);
                }
                mod = _mm512_loadu_si512(samples);
            } else {
                mod = operator_avx512(&ch->SLOT[0], zero, steps, &audible,
                    1, amps, vibes, uniform_amp, uniform_vib);
                const unsigned silent = (unsigned)(~audible) & 0xffffu;
                if (silent) {
                    ch->op1_out[1] = (silent & (silent - 1)) ? 0 : ch->op1_out[0];
                    ch->op1_out[0] = 0;
                }
            }
            const __m512i car = operator_avx512(&ch->SLOT[1], ch->CON ? zero : mod, steps,
                &car_audible, 1, amps, vibes, uniform_amp, uniform_vib);
            sum = _mm512_add_epi32(sum, ch->CON ? _mm512_add_epi32(mod, car) : car);
            feedback2 = ch->CON ? 0 : last_avx512(mod);
        }
        if (rhythm)
            sum = _mm512_add_epi32(sum, render_drums_avx512(rhythm, amps, vibes, steps, uniform_amp, uniform_vib));
        outd[0] = last_avx512(sum);
        sum = _mm512_max_epi32(_mm512_set1_epi32(OPL_MINOUT),
                              _mm512_min_epi32(sum, _mm512_set1_epi32(OPL_MAXOUT)));
        sum = _mm512_srai_epi32(sum, OPL_OUTSB);
        _mm256_storeu_si256((__m256i *)(buf + i), _mm512_cvtsepi32_epi16(sum));
    }
}

#endif

/* ---------- update one of chip ----------- */
void YM3812UpdateOne(FM_OPL *OPL, INT16 *buffer, int length)
{
    int i;
	int data;
	OPLSAMPLE *buf = buffer;
	UINT32 amsCnt  = OPL->amsCnt;
	UINT32 vibCnt  = OPL->vibCnt;
	UINT8 rythm = OPL->rythm&0x20;

	select_legacy_render_cache(OPL);
    const int channel_count = rythm ? 6 : 9;
    OPL_CH *active[9];
    int active_count = channel_count;
    /* Small updates retain the original loop. For a larger block, no
     * register writes can occur between samples, so a terminal envelope
     * stays terminal throughout the block. */
    if (length >= 16) {
        active_count = 0;
        for (int c = 0; c < channel_count; ++c) {
            OPL_CH *ch = &OPL->P_CH[c];
            if (finished_melodic_slot(&ch->SLOT[0]) &&
                finished_melodic_slot(&ch->SLOT[1])) {
                /* The silent modulator shifts in zero every sample.
                 * After at least two samples both history entries are 0. */
                ch->op1_out[0] = ch->op1_out[1] = 0;
            } else {
                active[active_count++] = ch;
            }
        }
    }
    int first = 0;
#ifdef EASTWOOD_OPL_AVX2
    /* AVX-512 handles evolving envelopes and mixed melodic channels,
     * including LFO and a scalar recurrence for feedback modulators.
     * AVX2 retains its stable-only kernel. Mix drums before clipping. */
    if (length >= 64 && (active_count > 0 || rythm)) {
        int eligible = 1, stable = !rythm, mixed = !!rythm;
        for (int c = 0; c < active_count; ++c) {
            const OPL_CH *ch = active[c];
            if (!dynamic_melodic_slot(&ch->SLOT[0]) ||
                          !dynamic_melodic_slot(&ch->SLOT[1])) {
                eligible = stable = 0;
                break;
            }
            if (ch->FB || ch->SLOT[0].ams || ch->SLOT[0].vib || ch->SLOT[1].ams || ch->SLOT[1].vib)
                mixed = 1;
            if (mixed || !stable_melodic_slot(&ch->SLOT[0]) || !stable_melodic_slot(&ch->SLOT[1]))
                stable = 0;
        }
        if (rythm) {
            for (int c = 6; c < 9; ++c)
                for (int k = 0; k < 2; ++k)
                    if (!dynamic_melodic_slot(&OPL->P_CH[c].SLOT[k])) eligible = 0;
        }
        if (eligible &&
#ifdef EASTWOOD_OPL_TEST_HOOK
            opl_backend_limit_test >= 2 && (!rythm || opl_rhythm_test) &&
#endif
            eastwood_opl_avx512_available()) {
            first = length & ~15;
#ifdef EASTWOOD_OPL_TEST_HOOK
            ++opl_avx512_calls_test;
#endif
            if (rythm) active[active_count] = &OPL->P_CH[6];
            if (mixed && !rythm && parallel_feedback_ready(active, active_count)) {
                first = length;
                render_feedback_avx512(active, active_count, buf, first);
            } else if (mixed && dynamic_channels_ready(active, active_count + !!rythm)) {
                render_dynamic_channels(OPL, active, active_count + !!rythm, buf, first, rythm);
            } else if (mixed) {
#ifdef EASTWOOD_OPL_TEST_HOOK
                ++opl_extended_calls_test;
                if (rythm) ++opl_rhythm_calls_test;
#endif
                render_mixed_channels_avx512(active, active_count, buf, first, amsCnt, vibCnt, rythm ? OPL : NULL);
            } else {
                render_channels_avx512(active, active_count, buf, first);
            }
        } else if (stable &&
#ifdef EASTWOOD_OPL_TEST_HOOK
                   opl_backend_limit_test >= 1 &&
#endif
                   eastwood_opl_avx2_available()) {
            first = length & ~7;
#ifdef EASTWOOD_OPL_TEST_HOOK
            ++opl_simd_calls_test;
#endif
            render_stable_channels_avx2(active, active_count, buf, first);
        }
        if (first) {
            amsCnt += (UINT32)first * (UINT32)amsIncr;
            vibCnt += (UINT32)first * (UINT32)vibIncr;
            if (!rythm && active[active_count-1] != &OPL->P_CH[8])
                feedback2 = 0;
        }
    }
#endif
    if (active_count == channel_count) {
        for (i = first; i < length; ++i) {
            const OPLModulation lfo = sample_modulation(&amsCnt, &vibCnt);
            outd[0] = 0;
            render_fm_channels(OPL, rythm, lfo);
            data = Limit(outd[0], OPL_MAXOUT, OPL_MINOUT);
            buf[i] = data >> OPL_OUTSB;
        }
    } else if (active_count == 0 && !rythm) {
        /* Unsigned counter arithmetic is modulo 2^32, exactly as in
         * sample_modulation. No operator or percussion state changes. */
        amsCnt += (UINT32)length * (UINT32)amsIncr;
        vibCnt += (UINT32)length * (UINT32)vibIncr;
        outd[0] = feedback2 = 0;
        memset(buf, 0, (size_t)length * sizeof(*buf));
    } else {
        for (i = first; i < length; ++i) {
            const OPLModulation lfo = sample_modulation(&amsCnt, &vibCnt);
            outd[0] = 0;
            for (int c = 0; c < active_count; ++c)
                OPL_CALC_CH(active[c], lfo);
            if (rythm)
                OPL_CALC_RH(OPL, lfo);
            data = Limit(outd[0], OPL_MAXOUT, OPL_MINOUT);
            buf[i] = data >> OPL_OUTSB;
        }
        /* Preserve the legacy scratch value when the final melodic
         * channel was silent; it is not an input to the next sample. */
        if (!rythm && active[active_count-1] != &OPL->P_CH[8])
            feedback2 = 0;
    }

	OPL->amsCnt = amsCnt;
	OPL->vibCnt = vibCnt;
#ifdef OPL_OUTPUT_LOG
	if(opl_dbg_fp)
	{
		for(opl_dbg_chip=0;opl_dbg_chip<opl_dbg_maxchip;opl_dbg_chip++)
			if( opl_dbg_opl[opl_dbg_chip] == OPL) break;
		fprintf(opl_dbg_fp,"%c%c%c",0x20+opl_dbg_chip,length&0xff,length/256);
	}
#endif
}
#endif /* (BUILD_YM3812 || BUILD_YM3526) */

#if BUILD_Y8950

void Y8950UpdateOne(FM_OPL *OPL, INT16 *buffer, int length)
{
    int i;
	int data;
	OPLSAMPLE *buf = buffer;
	UINT32 amsCnt  = OPL->amsCnt;
	UINT32 vibCnt  = OPL->vibCnt;
	UINT8 rythm = OPL->rythm&0x20;
	YM_DELTAT *DELTAT = OPL->deltat;

	/* setup DELTA-T unit */
	YM_DELTAT_DECODE_PRESET(DELTAT);

	select_legacy_render_cache(OPL);
    for( i=0; i < length ; i++ )
	{
		/*            channel A         channel B         channel C      */
		/* LFO */
		const OPLModulation lfo = sample_modulation(&amsCnt, &vibCnt);
		outd[0] = 0;
		/* deltaT ADPCM */
		if( DELTAT->portstate )
			YM_DELTAT_ADPCM_CALC(DELTAT);
		render_fm_channels(OPL, rythm, lfo);
		/* limit check */
		data = Limit( outd[0] , OPL_MAXOUT, OPL_MINOUT );
		/* store to sound buffer */
		buf[i] = data >> OPL_OUTSB;
	}
	OPL->amsCnt = amsCnt;
	OPL->vibCnt = vibCnt;
	/* deltaT START flag */
	if( !DELTAT->portstate )
		OPL->status &= 0xfe;
}
#endif

/* ---------- reset one of chip ---------- */
void OPLResetChip(FM_OPL *OPL)
{
	int c,s;
	int i;

	/* reset chip */
	((OPLState *)OPL)->noise = 1;
	((OPLState *)OPL)->noise_phase = 0;
	OPL->mode   = 0;	/* normal mode */
	OPL_STATUS_RESET(OPL,0x7f);
	/* reset with register write */
	OPLWriteReg(OPL,0x01,0); /* wabesel disable */
	OPLWriteReg(OPL,0x02,0); /* Timer1 */
	OPLWriteReg(OPL,0x03,0); /* Timer2 */
	OPLWriteReg(OPL,0x04,0); /* IRQ mask clear */
	for(i = 0xff ; i >= 0x20 ; i-- ) OPLWriteReg(OPL,i,0);
	/* reset OPerator paramater */
	for( c = 0 ; c < OPL->max_ch ; c++ )
	{
		OPL_CH *CH = &OPL->P_CH[c];
		/* OPL->P_CH[c].PAN = OPN_CENTER; */
		for(s = 0 ; s < 2 ; s++ )
		{
			/* wave table */
			CH->SLOT[s].wavetable = &shared_tables->waveforms[0];
			/* CH->SLOT[s].evm = ENV_MOD_RR; */
			CH->SLOT[s].evc = EG_OFF;
			CH->SLOT[s].eve = EG_OFF+1;
			CH->SLOT[s].evs = 0;
		}
	}
#if BUILD_Y8950
	if(OPL->type&OPL_TYPE_ADPCM)
	{
		YM_DELTAT *DELTAT = OPL->deltat;

		DELTAT->freqbase = OPL->freqbase;
		DELTAT->output_pointer = outd;
		DELTAT->portshift = 5;
		DELTAT->output_range = DELTAT_MIXING_LEVEL<<TL_BITS;
		YM_DELTAT_ADPCM_Reset(DELTAT,0);
	}
#endif
}

/* ----------  Create one of vietual YM3812 ----------       */
/* 'rate'  is sampling rate and 'bufsiz' is the size of the  */
FM_OPL *OPLCreate(int type, int clock, int rate)
{
	char *ptr;
	FM_OPL *OPL;
	int state_size;
	int max_ch = 9; /* normaly 9 channels */

	if (!retain_shared_tables()) return NULL;
	/* allocate OPL state space */
	state_size  = sizeof(OPLState);
	state_size += sizeof(OPL_CH)*max_ch;
#if BUILD_Y8950
	if(type&OPL_TYPE_ADPCM) state_size+= sizeof(YM_DELTAT);
#endif
	/* allocate memory block */
	ptr = malloc(state_size);
	if (ptr == NULL) {
		release_shared_tables();
		return NULL;
	}
	/* clear */
	memset(ptr,0,state_size);
	OPL        = &((OPLState *)ptr)->chip; ptr+=sizeof(OPLState);
	OPL->P_CH  = (OPL_CH *)ptr; ptr+=sizeof(OPL_CH)*max_ch;
#if BUILD_Y8950
	if(type&OPL_TYPE_ADPCM) OPL->deltat = (YM_DELTAT *)ptr; ptr+=sizeof(YM_DELTAT);
#endif
	/* set channel state pointer */
	OPL->type  = type;
	OPL->clock = clock;
	OPL->rate  = rate;
	OPL->max_ch = max_ch;
	/* init grobal tables */
	OPL_initalize(OPL);
	/* reset chip */
	OPLResetChip(OPL);
#ifdef OPL_OUTPUT_LOG
	if(!opl_dbg_fp)
	{
		opl_dbg_fp = fopen("opllog.opl","wb");
		opl_dbg_maxchip = 0;
	}
	if(opl_dbg_fp)
	{
		opl_dbg_opl[opl_dbg_maxchip] = OPL;
		fprintf(opl_dbg_fp,"%c%c%c%c%c%c",0x00+opl_dbg_maxchip,
			type,
			clock&0xff,
			(clock/0x100)&0xff,
			(clock/0x10000)&0xff,
			(clock/0x1000000)&0xff);
		opl_dbg_maxchip++;
	}
#endif
	return OPL;
}

/* ----------  Destroy one of vietual YM3812 ----------       */
void OPLDestroy(FM_OPL *OPL)
{
    if (!OPL)
        return;
#ifdef OPL_OUTPUT_LOG
	if(opl_dbg_fp)
	{
		fclose(opl_dbg_fp);
		opl_dbg_fp = NULL;
	}
#endif
    /* A new chip can reuse this address at a different sample rate. */
    if (cur_chip == OPL)
        cur_chip = NULL;
    release_shared_tables();
    free(OPL);
}

/* ----------  Option handlers ----------       */

void OPLSetTimerHandler(FM_OPL *OPL,OPL_TIMERHANDLER TimerHandler,int channelOffset)
{
	OPL->TimerHandler   = TimerHandler;
	OPL->TimerParam = channelOffset;
}
void OPLSetIRQHandler(FM_OPL *OPL,OPL_IRQHANDLER IRQHandler,int param)
{
	OPL->IRQHandler     = IRQHandler;
	OPL->IRQParam = param;
}
void OPLSetUpdateHandler(FM_OPL *OPL,OPL_UPDATEHANDLER UpdateHandler,int param)
{
	OPL->UpdateHandler = UpdateHandler;
	OPL->UpdateParam = param;
}
#if BUILD_Y8950
void OPLSetPortHandler(FM_OPL *OPL,OPL_PORTHANDLER_W PortHandler_w,OPL_PORTHANDLER_R PortHandler_r,int param)
{
	OPL->porthandler_w = PortHandler_w;
	OPL->porthandler_r = PortHandler_r;
	OPL->port_param = param;
}

void OPLSetKeyboardHandler(FM_OPL *OPL,OPL_PORTHANDLER_W KeyboardHandler_w,OPL_PORTHANDLER_R KeyboardHandler_r,int param)
{
	OPL->keyboardhandler_w = KeyboardHandler_w;
	OPL->keyboardhandler_r = KeyboardHandler_r;
	OPL->keyboard_param = param;
}
#endif
/* ---------- YM3812 I/O interface ---------- */
int OPLWrite(FM_OPL *OPL,int a,int v)
{
	if( !(a&1) )
	{	/* address port */
		OPL->address = v & 0xff;
	}
	else
	{	/* data port */
		if(OPL->UpdateHandler) OPL->UpdateHandler(OPL->UpdateParam,0);
#ifdef OPL_OUTPUT_LOG
	if(opl_dbg_fp)
	{
		for(opl_dbg_chip=0;opl_dbg_chip<opl_dbg_maxchip;opl_dbg_chip++)
			if( opl_dbg_opl[opl_dbg_chip] == OPL) break;
		fprintf(opl_dbg_fp,"%c%c%c",0x10+opl_dbg_chip,OPL->address,v);
	}
#endif
		OPLWriteReg(OPL,OPL->address,v);
	}
	return OPL->status>>7;
}

unsigned char OPLRead(FM_OPL *OPL,int a)
{
	if( !(a&1) )
	{	/* status port */
		return OPL->status & (OPL->statusmask|0x80);
	}
	/* data port */
	switch(OPL->address)
	{
	case 0x05: /* KeyBoard IN */
		if(OPL->type&OPL_TYPE_KEYBOARD)
		{
			if(OPL->keyboardhandler_r)
				return OPL->keyboardhandler_r(OPL->keyboard_param);
			else {
				LOG(LOG_WAR,("OPL:read unmapped KEYBOARD port\n"));
			}
		}
		return 0;
#if 0
	case 0x0f: /* ADPCM-DATA  */
		return 0;
#endif
	case 0x19: /* I/O DATA    */
		if(OPL->type&OPL_TYPE_IO)
		{
			if(OPL->porthandler_r)
				return OPL->porthandler_r(OPL->port_param);
			else {
				LOG(LOG_WAR,("OPL:read unmapped I/O port\n"));
			}
		}
		return 0;
	case 0x1a: /* PCM-DATA    */
		return 0;
	}
	return 0;
}

int OPLTimerOver(FM_OPL *OPL,int c)
{
	if( c )
	{	/* Timer B */
		OPL_STATUS_SET(OPL,0x20);
	}
	else
	{	/* Timer A */
		OPL_STATUS_SET(OPL,0x40);
		/* CSM mode key,TL controll */
		if( OPL->mode & 0x80 )
		{	/* CSM mode total level latch and auto key on */
			int ch;
			if(OPL->UpdateHandler) OPL->UpdateHandler(OPL->UpdateParam,0);
			for(ch=0;ch<9;ch++)
				CSMKeyControll( &OPL->P_CH[ch] );
		}
	}
	/* reload timer */
	notify_timer(OPL, c, 1);
	return OPL->status>>7;
}
