#include "EngineSynthWave.h"

namespace
{
	constexpr int32 SynthRate = 48000;
}

UEngineSynthWave::UEngineSynthWave(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SetSampleRate(SynthRate);
	NumChannels = 1;
	Duration = INDEFINITELY_LOOPING_DURATION;
	bLooping = false;
}

void UEngineSynthWave::SetVoice(const FEngineVoice& InVoice)
{
	FScopeLock Lock(&VoiceLock);
	Voice = InVoice;
	bVoiceDirty = true;
}

void UEngineSynthWave::SetState(float InRpm, float InLoad, float InThrottle)
{
	TargetRpm = FMath::Max(InRpm, 0.0f);
	TargetLoad = FMath::Clamp(InLoad, 0.0f, 1.0f);
	TargetThrottle = FMath::Clamp(FMath::Abs(InThrottle), 0.0f, 1.0f);
}

void UEngineSynthWave::RebuildVoice()
{
	{
		FScopeLock Lock(&VoiceLock);
		V = Voice;
	}
	Rng = 2654435761u * (V.Seed | 1u);
	const int32 N = FMath::Clamp(V.Cylinders, 1, MaxCyl);
	CylGain.SetNum(N);
	CylOffset.SetNum(N);
	for (int32 c = 0; c < N; ++c)
	{
		CylGain[c] = 1.0f + 0.12f * Frand();
		// cross-plane V8 style: pairs on one bank fire close together, giving the lumpy burble
		CylOffset[c] = V.bVee && V.Stroke == 4 && N >= 6 && V.Character != 4 ? 0.18f * ((c % 4 == 1 || c % 4 == 2) ? 1.0f : -1.0f) + 0.03f * Frand() : 0.02f * Frand();
		if (V.Character == 4) CylOffset[c] *= 0.4f;   // modern four-stroke outboard: even, refined firing
	}
	for (int32 e = 0; e < MaxEngines; ++e)
	{
		Eng[e] = FEngineState();
		Eng[e].Detune = e == 0 ? 0.0f : 0.006f * Frand();     // +-0.6 %: the slow "wah-wah" beat of twins
		Eng[e].CyclePhase = 0.5 * (Frand() + 1.0f);
		for (int32 c = 0; c < MaxCyl; ++c)
		{
			Eng[e].CylAmp[c] = 1.0f;
		}
	}
	// exhaust length: outboard midsection ~0.6 m, sterndrive / inboard risers and pipes 1.5-2.4 m (bigger = longer);
	// round trip of a pressure wave at ~500 m/s in hot exhaust gas
	const float SizeK = FMath::Clamp(FMath::Sqrt(V.Hp / 150.0f), 0.3f, 2.5f);
	const float LenM = (V.Kind == 0 ? 0.55f : (V.Kind == 3 ? 1.2f : 1.6f)) * FMath::Sqrt(SizeK);
	PipeDelay = FMath::Clamp(FMath::RoundToInt(2.0f * LenM / 500.0f * 48000.0f), 16, PipeLen - 1);
}

int32 UEngineSynthWave::OnGeneratePCMAudio(TArray<uint8>& OutAudio, int32 NumSamples)
{
	if (bVoiceDirty.exchange(false))
	{
		RebuildVoice();
	}
	OutAudio.Reset();
	OutAudio.AddZeroed(NumSamples * sizeof(int16));
	int16* Out = reinterpret_cast<int16*>(OutAudio.GetData());

	const float Dt = 1.0f / SynthRate;
	const float TRpm = TargetRpm.load(), TLoad = TargetLoad.load(), TThr = TargetThrottle.load();
	const int32 NCyl = FMath::Clamp(CylGain.Num(), 1, MaxCyl);
	const int32 NEng = FMath::Clamp(V.EngineCount, 1, MaxEngines);
	const float CyclesPerRev = V.Stroke == 2 ? 1.0f : 0.5f;
	// bigger engines: lower, heavier exhaust resonance
	const float SizeK = FMath::Clamp(FMath::Sqrt(V.Hp / 150.0f), 0.3f, 2.5f);
	// family voicing: resonance pitch, ring, brightness, roughness, exhaust level, bass
	const int32 Ch = V.Character;
	const int32 Hs = V.House;
	// house sound:            neutral raspy  smooth throaty quiet
	static const float HRes[]    = { 1.0f, 1.08f, 1.0f,  0.82f, 1.05f };
	static const float HBright[] = { 0.0f, 0.03f, -0.02f, -0.01f, -0.03f };
	static const float HExh[]    = { 1.0f, 1.08f, 0.92f, 1.12f, 0.8f };
	static const float HBass[]   = { 1.0f, 1.0f,  0.95f, 1.35f, 0.85f };
	static const float HRes2[]   = { 1.0f, 1.25f, 0.8f,  1.1f, 0.9f };
	const int32 Hi = FMath::Clamp(Hs, 0, 4);
	const float ResMul = (Ch == 1 ? 1.35f : (Ch == 2 ? 0.75f : (Ch == 3 ? 1.6f : (Ch == 4 ? 0.9f : 1.0f)))) * HRes[Hi];
	const float BrightAdd = (Ch == 1 ? 0.06f : (Ch == 2 ? 0.01f : (Ch == 3 ? 0.10f : (Ch == 4 ? -0.04f : 0.0f)))) + HBright[Hi];
	const float ExhLevel = (Ch == 4 ? 0.7f : (Ch == 2 ? 1.15f : 1.0f)) * HExh[Hi];
	const float BassMul = (Ch == 2 ? 1.8f : (Ch == 3 ? 0.5f : (Ch == 1 ? 0.8f : 1.0f))) * HBass[Hi];
	const float Res2Mul = (Ch == 3 ? 2.4f : (Ch == 1 ? 1.6f : 1.0f)) * HRes2[Hi];
	const float ResF1 = (V.Kind == 0 ? 420.0f : (V.Kind == 3 ? 300.0f : 180.0f)) / FMath::Sqrt(SizeK) * ResMul;
	const float ResF2 = ResF1 * (V.Stroke == 2 ? 3.1f : 2.3f);
	const float ResQ1 = V.Kind == 0 ? 0.05f : 0.025f, ResQ2 = Ch == 3 ? 0.025f : 0.06f;   // ring-ding: a narrow metallic ring
	const float W1 = 2.0f * PI * ResF1 * Dt, W2 = 2.0f * PI * ResF2 * Dt;
	const float EngNorm = 1.0f / FMath::Sqrt((float)NEng);     // several engines add up in power, not amplitude
	const float Gain = 0.18f * FMath::Clamp(0.8f + 0.2f * NEng, 1.0f, 1.6f);
	const float Decay = V.Stroke == 2 ? 380.0f : 260.0f;
	const float IdleR = FMath::Max(V.IdleRpm, 300.0f);
	const float MaxR = FMath::Max(V.MaxRpm, IdleR * 2.0f);

	for (int32 n = 0; n < NumSamples; ++n)
	{
		// rpm/load glide (inertia of the engine)
		Rpm += (TRpm - Rpm) * 0.0006f;
		Load += (TLoad - Load) * 0.0008f;
		ThrPrev = Thr;
		Thr += (TThr - Thr) * 0.002f;
		const float Rev = Rpm / 60.0f;
		const float IdleK = FMath::Clamp(1.0f - (Rpm - IdleR) / (IdleR * 1.5f), 0.0f, 1.0f);   // 1 at idle
		// off throttle at high rpm (coasting down, or a wave lifting the prop): overrun - unburnt mixture pops
		const bool bOverrun = Thr < 0.08f && Rpm > IdleR * 1.6f;
		// rev limiter: ignition cut in bursts near the top (prop out of the water, tilted up)
		LimiterCut = Rpm > MaxR * 0.985f ? FMath::Min(LimiterCut + Dt * 25.0f, 1.0f) : FMath::Max(LimiterCut - Dt * 10.0f, 0.0f);
		float S = 0.0f;
		if (V.bElectric)
		{
			// electric: motor whine harmonics + inverter tone, no combustion
			const float F = Rev * 6.0f;
			WhinePhase = FMath::Fmod(WhinePhase + F * Dt, 1.0);
			const float P = 2.0f * PI * (float)WhinePhase;
			S = (0.25f * FMath::Sin(P) + 0.12f * FMath::Sin(2.0f * P) + 0.05f * FMath::Sin(3.37f * P)) * (0.3f + 0.7f * Load);
			S += 0.04f * Frand() * (Rev / 60.0f);
		}
		else if (Rpm > 30.0f)
		{
			const float Combust = (0.35f + 0.65f * Load) * (0.6f + 0.4f * Thr);
			// cycle-to-cycle combustion variation: rough at idle, steady under load
			const float Cov = (0.06f + 0.22f * IdleK + (V.bCarbTwoStroke ? 0.15f * IdleK : 0.0f)) * (Ch == 4 ? 0.35f : (Ch == 1 ? 0.5f : (Ch == 2 ? 1.3f : 1.0f)));
			const float MissP = (Ch == 1 || Ch == 4 ? 0.0f : (Ch == 2 ? 0.34f : (Ch == 3 ? 0.30f : (V.bCarbTwoStroke ? 0.28f : 0.02f)))) * IdleK + (bOverrun ? (V.Stroke == 2 ? 0.45f : 0.25f) : 0.0f) + 0.6f * LimiterCut;
			float Mix = 0.0f;
			for (int32 e = 0; e < NEng; ++e)
			{
				FEngineState& G = Eng[e];
				G.Drift += (Frand() * 0.004f - G.Drift) * 0.0002f;
				const double CycleHz = Rev * (1.0f + G.Detune + G.Drift) * CyclesPerRev;
				G.CyclePhase += CycleHz * Dt;
				if (G.CyclePhase >= 1.0) G.CyclePhase -= 1.0;
				float Pulse = 0.0f;
				for (int32 c = 0; c < NCyl; ++c)
				{
					double Fire = (double)c / NCyl + CylOffset[c] / NCyl;
					Fire -= FMath::FloorToDouble(Fire);
					double Age = G.CyclePhase - Fire;
					if (Age < 0.0) Age += 1.0;
					if ((float)Age < G.CylAgePrev[c])
					{
						// this cylinder just fired: how well did it burn?
						const bool bMiss = (Frand() * 0.5f + 0.5f) < MissP;
						G.CylFired[c] = !bMiss;
						G.CylAmp[c] = bMiss ? 0.0f : FMath::Max(1.0f + Cov * Frand(), 0.2f);
						// overrun: the next cylinder lights the unburnt charge in the pipe - a sharp pop
						if (bMiss && bOverrun && Frand() > 0.7f)
						{
							G.CylAmp[c] = -1.6f;
						}
					}
					G.CylAgePrev[c] = (float)Age;
					const float Tsec = (float)(Age / FMath::Max(CycleHz, 1.0));
					// exhaust blow-down: sharp attack, decay; stronger with load; 2-strokes crack harder
					if (Tsec < 0.03f && G.CylAmp[c] != 0.0f)
					{
						const float A = G.CylAmp[c] < 0.0f ? 1.6f * (1.0f - Load) : G.CylAmp[c] * Combust;
						Pulse += CylGain[c] * A * FMath::Exp(-Tsec * (G.CylAmp[c] < 0.0f ? 900.0f : Decay)) * (1.0f - FMath::Exp(-Tsec * 9000.0f));
					}
				}
				float X = Pulse + 0.08f * Frand() * Load; // some combustion noise
				// exhaust pipe (waveguide): the pulse travels down the pipe and part of it reflects back from the open
				// end, giving the pipe's own resonance that sweeps through the engine's harmonics as the rpm changes
				const int32 Rd = (G.PipePos - PipeDelay + PipeLen) % PipeLen;
				G.PipeLp += (G.Pipe[Rd] - G.PipeLp) * 0.35f;          // the wall and the water damp the highs
				const float InPipe = X - 0.55f * G.PipeLp;           // open end: reflection inverts the wave
				G.Pipe[G.PipePos] = InPipe;
				G.PipePos = (G.PipePos + 1) % PipeLen;
				X = 0.6f * X + 0.6f * InPipe;
				// exhaust resonances (two-pole resonators)
				G.Res1v += (X - G.Res1) * W1 * W1 - G.Res1v * ResQ1 * 2.0f * W1; G.Res1 += G.Res1v;
				G.Res2v += (X - G.Res2) * W2 * W2 - G.Res2v * ResQ2 * 2.0f * W2; G.Res2 += G.Res2v;
				// muffling: outboards exhaust through the prop hub (underwater at speed: duller, but at idle the
				// idle-relief port above the water is heard - brighter); inboard/sterndrive wet exhaust: deep; jet: muffled
				const float Cut = FMath::Clamp((V.Kind == 0 ? 0.08f + 0.06f * Thr + 0.08f * IdleK : (V.Kind == 3 ? 0.05f : 0.06f + 0.06f * Thr)) + BrightAdd * (0.4f + 0.6f * Thr), 0.02f, 0.6f);
				G.Lp1 += (X - G.Lp1) * Cut;
				G.Lp2 += (G.Lp1 - G.Lp2) * Cut;
				float EngS = (0.9f * G.Lp2 + 0.35f * G.Res1 + (V.Stroke == 2 ? 0.25f : 0.12f) * Res2Mul * G.Res2) * ExhLevel;
				// the low rumble an engine body makes (firing fundamental, soft)
				G.Rumble += (Pulse - G.Rumble) * 0.02f;
				EngS += 0.3f * G.Rumble * (V.Kind == 0 ? 0.6f : 1.0f) * BassMul;
				Mix += EngS;
			}
			S += Mix * EngNorm;
			// wet exhaust: gas bubbling out under water - a gurgle that comes and goes, strongest at low speed
			BubbleEnv += ((Frand() > 0.9996f ? 1.0f : 0.0f) - BubbleEnv) * 0.0015f;
			Bubble += (Frand() - Bubble) * 0.05f;
			S += (V.Kind <= 1 ? 0.10f : 0.05f) * Bubble * (0.3f + BubbleEnv * 3.0f) * (0.4f + 0.6f * IdleK) * (V.Kind == 3 ? 0.3f : 1.0f);
			// valve train (four-strokes): a light tick at cam speed, heard mostly at idle
			if (V.Stroke == 4)
			{
				const double TickHz = Rev * 0.5 * NCyl * 2.0;
				const double PrevTick = TickPhase;
				TickPhase = FMath::Fmod(TickPhase + TickHz * Dt, 1.0);
				if (TickPhase < PrevTick) TickEnv = 1.0f;
				TickEnv *= 0.985f;
				S += 0.02f * TickEnv * Frand() * (0.3f + IdleK);
			}
			if (Ch == 1)
			{
				// direct injection: belt-driven air compressor whine (~2.5x crank) and the injectors' clatter,
				// both loudest at idle and low speed where the exhaust is quiet - the signature of these engines
				CompPhase = FMath::Fmod(CompPhase + Rev * 2.47f * Dt, 1.0);
				const float Cp = 2.0f * PI * (float)CompPhase;
				S += (0.035f * FMath::Sin(Cp) + 0.018f * FMath::Sin(2.0f * Cp + 0.4f) + 0.01f * FMath::Sin(3.0f * Cp)) * (0.5f + 0.8f * IdleK) * FMath::Min(Rev / 10.0f, 1.0f);
				const double PrevInj = InjPhase;
				InjPhase = FMath::Fmod(InjPhase + Rev * NCyl * Dt, 1.0);
				if (InjPhase < PrevInj) InjEnv = 1.0f;
				InjEnv *= 0.93f;
				RingLp += (Frand() - RingLp) * 0.7f;
				S += 0.07f * InjEnv * RingLp * (0.35f + IdleK);
				// the compressor "chirp": the reed valves squeak once per compressor stroke - a short, bright,
				// falling chirp, clear at idle and low speed, buried under the exhaust at speed
				const double PrevChirp = ChirpPhase;
				ChirpPhase = FMath::Fmod(ChirpPhase + Rev * 1.25 * Dt, 1.0);
				if (ChirpPhase < PrevChirp)
				{
					ChirpEnv = 1.0f;
					ChirpTone = 0.0;
				}
				if (ChirpEnv > 0.001f)
				{
					const float Age = 1.0f - ChirpEnv;
					const float F = 3400.0f - 1400.0f * FMath::Min(Age * 3.0f, 1.0f);
					ChirpTone = FMath::Fmod(ChirpTone + F * Dt, 1.0);
					S += 0.09f * ChirpEnv * FMath::Sin(2.0f * PI * (float)ChirpTone) * (0.25f + 1.1f * IdleK) * (1.0f - 0.6f * Thr);
					ChirpEnv *= 0.9965f;
				}
			}
			if ((Ch == 1 || Ch == 2) && V.Hp >= 150.0f)
			{
				// big two-stroke at full throttle: the through-hub exhaust roar - a broad, low, raspy growl that
				// follows the firing pulses and grows with load
				const float LoadK = FMath::Clamp((Load - 0.35f) / 0.65f, 0.0f, 1.0f) * FMath::Clamp(Thr * 1.4f, 0.0f, 1.0f);
				const float Firing = FMath::Clamp(Eng[0].Rumble * 2.0f, 0.0f, 2.0f);
				RoarLp += (Frand() - RoarLp) * 0.08f;
				RoarLp2 += (RoarLp - RoarLp2) * 0.08f;
				RaspLp += (Frand() * Firing - RaspLp) * 0.25f;
				const float Big = FMath::Clamp(V.Hp / 225.0f, 0.6f, 1.4f);
				S += (0.55f * RoarLp2 + 0.12f * RaspLp) * LoadK * Big * (Ch == 2 ? 0.7f : 1.0f);
			}
			if (Ch == 4)
			{
				// refined four-stroke: induction hum through the intake silencer, under the cowl
				SuperPhase = FMath::Fmod(SuperPhase + Rev * NCyl * 0.5f * Dt, 1.0);
				S += 0.03f * FMath::Sin(2.0f * PI * (float)SuperPhase) * (0.3f + 0.7f * Thr);
			}
			// intake hiss rises with throttle and rpm; a throttle stab gives an induction gulp
			NoiseLp += (Frand() - NoiseLp) * 0.35f;
			const float Stab = FMath::Clamp((Thr - ThrPrev) * 4000.0f, 0.0f, 1.0f);
			S += (0.05f * Thr + 0.08f * Stab) * NoiseLp * (Rev / 100.0f);
			// gear whine (lower unit / drive): tied to prop shaft speed
			WhinePhase = FMath::Fmod(WhinePhase + Rev * 13.0f / 2.0f * Dt, 1.0);
			S += (V.Kind <= 1 ? 0.018f : 0.006f) * (Ch == 4 ? 1.8f : 1.0f) * FMath::Sin(2.0f * PI * (float)WhinePhase) * FMath::Min(Rev / 40.0f, 1.0f);
			if (V.bSupercharged)
			{
				SuperPhase = FMath::Fmod(SuperPhase + Rev * 3.6f * Dt, 1.0);
				S += 0.03f * FMath::Sin(2.0f * PI * (float)SuperPhase) * Load * FMath::Min(Rev / 50.0f, 1.0f);
			}
			if (V.Kind == 3)
			{
				// jet pump: impeller whine + water roar
				TurbinePhase = FMath::Fmod(TurbinePhase + Rev * 9.0f * Dt, 1.0);
				S += 0.05f * FMath::Sin(2.0f * PI * (float)TurbinePhase) * Thr;
				Lp3 += (Frand() - Lp3) * 0.12f;
				S += 0.12f * Lp3 * Thr * FMath::Min(Rev / 60.0f, 1.0f);
			}
		}
		// DC blocker
		const float Y = S - HpPrev + 0.995f * Hp1;
		HpPrev = S;
		Hp1 = Y;
		// soft saturation instead of hard clipping (no digital crackle when it gets loud)
		const float Z = Y * Gain * 3.0f;
		Out[n] = (int16)(FMath::Clamp(Z / FMath::Sqrt(1.0f + Z * Z), -1.0f, 1.0f) * 32000.0f);   // bounded: never clips
	}
	return NumSamples;
}
