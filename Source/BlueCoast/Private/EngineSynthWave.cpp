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
	const int32 N = FMath::Clamp(V.Cylinders, 1, 12);
	CylGain.SetNum(N);
	CylOffset.SetNum(N);
	for (int32 c = 0; c < N; ++c)
	{
		CylGain[c] = 1.0f + 0.12f * Frand();
		// cross-plane V8 style: pairs on one bank fire close together, giving the lumpy burble
		CylOffset[c] = V.bVee && V.Stroke == 4 && N >= 6 ? 0.18f * ((c % 4 == 1 || c % 4 == 2) ? 1.0f : -1.0f) + 0.03f * Frand() : 0.02f * Frand();
	}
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
	const int32 NCyl = FMath::Max(CylGain.Num(), 1);
	const float CyclesPerRev = V.Stroke == 2 ? 1.0f : 0.5f;
	// bigger engines: lower, heavier exhaust resonance
	const float SizeK = FMath::Clamp(FMath::Sqrt(V.Hp / 150.0f), 0.3f, 2.5f);
	const float ResF1 = (V.Kind == 0 ? 420.0f : (V.Kind == 3 ? 300.0f : 180.0f)) / FMath::Sqrt(SizeK);
	const float ResF2 = ResF1 * (V.Stroke == 2 ? 3.1f : 2.3f);
	const float ResQ1 = V.Kind == 0 ? 0.05f : 0.025f, ResQ2 = 0.06f;
	const float W1 = 2.0f * PI * ResF1 * Dt, W2 = 2.0f * PI * ResF2 * Dt;
	const float Gain = 0.18f * FMath::Clamp(0.8f + 0.2f * V.EngineCount, 1.0f, 1.6f);

	for (int32 n = 0; n < NumSamples; ++n)
	{
		// rpm/load glide (inertia of the engine)
		Rpm += (TRpm - Rpm) * 0.0006f;
		Load += (TLoad - Load) * 0.0008f;
		Thr += (TThr - Thr) * 0.002f;
		const float Rev = Rpm / 60.0f;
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
			// firing pulses: each cylinder fires once per engine cycle
			const double CycleHz = Rev * CyclesPerRev;
					CyclePhase += CycleHz * Dt;
			if (CyclePhase >= 1.0) CyclePhase -= 1.0;
			float Pulse = 0.0f;
			for (int32 c = 0; c < NCyl; ++c)
			{
				double Fire = (double)c / NCyl + CylOffset[c] / NCyl;
				Fire -= FMath::FloorToDouble(Fire);
				double Age = CyclePhase - Fire;
				if (Age < 0.0) Age += 1.0;
				const float Tsec = (float)(Age / FMath::Max(CycleHz, 1.0));
				// exhaust blow-down: sharp attack, decay; stronger with load; 2-strokes crack harder
				const float Decay = V.Stroke == 2 ? 380.0f : 260.0f;
				if (Tsec < 0.03f)
				{
					Pulse += CylGain[c] * FMath::Exp(-Tsec * Decay) * (1.0f - FMath::Exp(-Tsec * 9000.0f));
				}
			}
			const float Combust = (0.35f + 0.65f * Load) * (0.6f + 0.4f * Thr);
			float X = Pulse * Combust + 0.08f * Frand() * Load; // some combustion noise
			// exhaust resonances (two-pole resonators)
			Res1v += (X - Res1) * W1 * W1 - Res1v * ResQ1 * 2.0f * W1; Res1 += Res1v;
			Res2v += (X - Res2) * W2 * W2 - Res2v * ResQ2 * 2.0f * W2; Res2 += Res2v;
			// muffling: outboards exhaust through the prop hub (underwater at speed: duller),
			// inboard/sterndrive wet exhaust: deep; jet: muffled engine under the roar
			const float Cut = V.Kind == 0 ? 0.10f + 0.08f * Thr : (V.Kind == 3 ? 0.05f : 0.06f + 0.06f * Thr);
			Lp1 += (X - Lp1) * Cut;
			Lp2 += (Lp1 - Lp2) * Cut;
			float Eng = 0.9f * Lp2 + 0.35f * Res1 + (V.Stroke == 2 ? 0.25f : 0.12f) * Res2;
			// the low rumble an engine body makes (firing fundamental, soft)
			Rumble += (Pulse - Rumble) * 0.02f;
			Eng += 0.3f * Rumble * (V.Kind == 0 ? 0.6f : 1.0f);
			S += Eng;
			// intake hiss rises with throttle and rpm
			NoiseLp += (Frand() - NoiseLp) * 0.35f;
			S += 0.05f * NoiseLp * Thr * (Rev / 100.0f);
			// gear whine (lower unit / drive): tied to prop shaft speed
			WhinePhase = FMath::Fmod(WhinePhase + Rev * 13.0f / 2.0f * Dt, 1.0);
			S += (V.Kind <= 1 ? 0.018f : 0.006f) * FMath::Sin(2.0f * PI * (float)WhinePhase) * FMath::Min(Rev / 40.0f, 1.0f);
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
		Out[n] = (int16)(FMath::Clamp(Y * Gain * 3.0f, -1.0f, 1.0f) * 32767.0f);
	}
	return NumSamples;
}
