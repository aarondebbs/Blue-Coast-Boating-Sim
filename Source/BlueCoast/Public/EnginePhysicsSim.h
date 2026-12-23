#pragma once
// Engine sound from physics (no samples, no tone generators): every cylinder is a small gas-dynamics model -
// piston motion (slider-crank), compression and expansion work, combustion heat release (Wiebe), gas flow
// through ports or valves (isentropic orifice flow, choked when it must be), two-stroke crankcase pumping
// through reed valves - and the exhaust is a network of acoustic waveguides (runners -> collector ->
// midsection / exhaust pipe -> outlet) in which the pressure waves travel and reflect. What you hear is the
// sound radiated from the exhaust outlet, the intake, and the engine block (structure-borne combustion noise).
// The same approach as physically based engine simulators (cylinder thermodynamics + exhaust pressure waves).
//
// Plain C++ (no engine headers) so it can be built and listened to outside the game.

#include <cmath>
#include <cstdint>
#include <vector>
#include <algorithm>

struct FEnginePhysSpec
{
	int Cylinders = 4;
	int Stroke = 2;                 // 2 or 4
	bool bVee = false;
	int Kind = 0;                   // 0 outboard, 1 sterndrive, 2 inboard, 3 jet
	float Hp = 115.0f;
	bool bDirectInjection = false;  // two-stroke DI: stratified, clean idle
	bool bCrossPlane = false;       // V8 cross-plane crank (inboard / sterndrive): uneven pulses per bank
	uint32_t Seed = 1;
	/** maker's house sound, as physical differences: 0 neutral, 1 raspy (Mercury / Mariner style: short sharp
	 *  passages, wide exhaust ports), 2 smooth (Yamaha style: longer passages, intake-forward), 3 throaty
	 *  (Evinrude / Johnson style: long midsection, deep resonance), 4 quiet (Suzuki / Tohatsu style: well damped) */
	int House = 0;
};

class FEnginePhysSim
{
public:
	static constexpr float Patm = 101325.0f;
	static constexpr float Rg = 287.0f;
	static constexpr float Gam = 1.35f;

	void Setup(const FEnginePhysSpec& S, float SampleRate)
	{
		Spec = S;
		Fs = SampleRate;
		{
			static const float HRun[5]    = {1.0f, 0.85f, 1.1f, 1.25f, 1.05f};
			static const float HMid[5]    = {1.0f, 0.9f, 1.05f, 1.3f, 1.1f};
			static const float HPort[5]   = {1.0f, 1.15f, 0.95f, 1.05f, 0.9f};
			static const float HLoss[5]   = {0.85f, 0.92f, 0.8f, 0.78f, 0.72f};
			static const float HTurb[5]   = {0.6f, 0.75f, 0.55f, 0.6f, 0.45f};
			static const float HBright[5] = {5.0f, 6.0f, 4.5f, 4.5f, 4.0f};
			static const float HInt[5]    = {1.0f, 0.9f, 1.4f, 1.1f, 0.8f};
			static const float HStr[5]    = {1.0f, 1.2f, 0.8f, 1.1f, 0.8f};
			static const float HWat[5]    = {0.18f, 0.22f, 0.16f, 0.14f, 0.14f};
			const int h = std::min(std::max(S.House, 0), 4);
			KRun = HRun[h]; KMid = HMid[h]; KPort = HPort[h]; KLoss = HLoss[h]; KBright = HBright[h];
			KInt = HInt[h]; KStr = HStr[h]; KWat = HWat[h]; KTurb = HTurb[h];
			// four-stroke outboards: calibrated against an owner recording of a 115 hp inline-4 at full throttle (the
			// firing note through the intake dominates, little fizz above 1 kHz): intake x2, presence band x0.4
			if (S.Stroke == 4 && S.Kind == 0)
			{
				KInt *= 2.0f;
				// presence by size class, from owner recordings: small and mid engines (40 I3, 115 I4, 200 V6) are
				// dull; the big-block 150 I4 (3 l) and the 300 hp class are bright
				const bool bBigI4 = S.Cylinders == 4 && S.Hp >= 140.0f;
				const bool bBigVee = S.Cylinders >= 6 && S.Hp >= 250.0f;
				KBright *= bBigI4 ? 2.0f : (bBigVee ? 1.5f : 0.4f);
			}
			// water-jacketed exhaust with cooling-water spray and an expansion chamber in the midsection: very lossy,
			// so its resonances are broad (a lightly damped pipe makes the pitch hop between harmonics in the mid range)
			KHead = 0.8f; KJunc = 0.85f; KEnd = S.Kind == 0 ? 0.4f : 0.55f;
			// the throb's level relative to the exhaust falls with engine size (measured: ~ displacement^-0.6), so it is
			// normalised to sit at a constant share of the sound for every engine
			KTq = TqShare * (S.Stroke == 2 ? 3.0f : 2.5f) * 11.0f * std::pow(std::max(S.Hp / (S.Stroke == 2 ? 72.0f : 62.0f), 0.05f) / 2.0f, -0.6f);
		}
		Rng = 2654435761u * (S.Seed | 1u);
		const int N = std::max(1, std::min(S.Cylinders, 12));
		NCyl = N;
		// displacement from power: two-stroke outboards ~72 hp/l (225 hp V6 = 3.0 l), four-strokes ~62 hp/l
		const float DispL = std::max(0.08f, S.Hp / (S.Stroke == 2 ? 72.0f : 62.0f));
		const float Vd = DispL * 1e-3f / N;                       // per cylinder, m^3
		const float BoreToStroke = S.Stroke == 2 ? 1.3f : 1.05f;  // e.g. 89 x 67 mm two-stroke V6
		StrokeM = std::cbrt(4.0f * Vd / (3.14159265f * BoreToStroke * BoreToStroke));
		Bore = BoreToStroke * StrokeM;
		Apist = 3.14159265f * Bore * Bore * 0.25f;
		Crank = StrokeM * 0.5f;
		Rod = 2.0f * StrokeM;
		for (int k = 0; k <= 721; ++k) XTab[k] = PistonXExact(k * 0.5f);
		static bool bPsi = false;
		if (!bPsi)
		{
			for (int k = 0; k <= 256; ++k)
			{
				const float Pr = 0.537f + (1.0f - 0.537f) * k / 256.0f;
				PsiTab[k] = std::sqrt(std::max(2.0f * Gam / (Gam - 1.0f) * (std::pow(Pr, 2.0f / Gam) - std::pow(Pr, (Gam + 1.0f) / Gam)), 0.0f));
			}
			bPsi = true;
		}
		const float CR = S.Stroke == 2 ? 7.0f : 9.6f;
		Vc = Vd / (CR - 1.0f);
		// ports / valves
		if (S.Stroke == 2)
		{
			ExhOpen = 90.0f;                                     // deg after TDC (two-stroke V6 patent data)
			TrOpen = 120.0f;                                     // transfer duration ~120 deg (touring outboard)
			XExh = PistonX(ExhOpen);
			XTr = PistonX(TrOpen);
			WExh = 0.65f * Bore * KPort;
			WTr = 0.95f * Bore;
			VccMax = Vd * 1.45f / 0.45f;                          // crankcase compression ratio 1.45
			ReedA = 0.35f * Apist;
		}
		else
		{
			const float Dv = 0.42f * Bore;
			ValveA = 3.14159265f * Dv * Dv * 0.25f * (Bore > 0.08f ? 2.0f : 1.0f);   // 4 valves on big bores
		}
		// spark and burn
		BurnDur = S.Stroke == 2 ? 45.0f : 60.0f;
		// firing offsets (even firing), V8 cross-plane bank assignment
		Cyl.assign(N, FCyl());
		const float CycleDeg = S.Stroke == 2 ? 360.0f : 720.0f;
		static const int CrossPlaneOrder[8] = {0, 7, 3, 2, 5, 4, 6, 1};   // 1-8-4-3-6-5-7-2
		for (int i = 0; i < N; ++i)
		{
			FCyl& C = Cyl[i];
			C.Offset = -CycleDeg * i / N;
			C.Bank = (S.bVee && N >= 4) ? (i % 2) : 0;
			if (S.bCrossPlane && N == 8)
			{
				C.Bank = CrossPlaneOrder[i] % 2;   // cylinder numbering: odd bank / even bank
			}
			C.Gain = 1.0f + 0.06f * Frand();
			C.M = Patm * (Vc + Vd) / (Rg * 300.0f);
			C.U = C.M * Cv() * 300.0f;
			C.Mcc = Patm * VccMax / (Rg * 300.0f);
			C.Ucc = C.Mcc * Cv() * 300.0f;
			C.Fresh = C.M;
			const float A0 = std::fmod(C.Offset + 2.0f * CycleDeg, CycleDeg);
			C.LastA = A0;
			C.Vprev = Volume(A0);
			C.VccPrev = S.Stroke == 2 ? CrankcaseV(A0) : 0.0f;
			C.M = Patm * C.Vprev / (Rg * 300.0f);
			C.U = C.M * Cv() * 300.0f;
			C.Fresh = C.M;
			C.Mcc = Patm * (S.Stroke == 2 ? C.VccPrev : 1e-4f) / (Rg * 300.0f);
			C.Ucc = C.Mcc * Cv() * 300.0f;
		}
		// exhaust network: runner per cylinder -> bank collector -> bank pipe -> (outboards: one midsection) -> outlet
		NBank = (S.bVee && N >= 4) ? 2 : 1;
		const float Cs = 520.0f;   // speed of sound in hot exhaust
		auto Samples = [&](float L) { return std::max(2, (int)std::lround(L / Cs * Fs)); };
		const float Scale = std::sqrt(std::max(DispL, 0.2f) / 2.0f);
		const float RunnerL = (S.Kind == 0 ? 0.22f : 0.45f) * (0.8f + 0.2f * Scale) * KRun;
		for (int i = 0; i < N; ++i)
		{
			const float L = RunnerL * (1.0f + 0.05f * Frand());
			Cyl[i].Fwd.Init(Samples(L));
			Cyl[i].Back.Init(Samples(L));
		}
		Runner.A = 3.14159265f * std::pow(0.55f * Bore, 2.0f);   // exhaust passage cast into the block
		Banks.assign(NBank, FPipe());
		const float BankL = S.Kind == 0 ? 0.25f : 1.6f * (0.9f + 0.1f * Scale);
		for (int b = 0; b < NBank; ++b)
		{
			Banks[b].Fwd.Init(Samples(BankL * (1.0f + 0.03f * b)));
			Banks[b].Back.Init(Samples(BankL * (1.0f + 0.03f * b)));
		}
		// outboard midsection: the exhaust drops through the driveshaft housing to the prop hub
		Mid.Fwd.Init(Samples(0.55f * (0.85f + 0.15f * Scale) * KMid));
		Mid.Back.Init(Samples(0.55f * (0.85f + 0.15f * Scale) * KMid));
		RadPrev = 0.0f;
		for (float& v : Block) v = 0.0f;
	}

	// Rpm from the game; Throttle 0..1 (lever), Load 0..1 (prop load). Returns one sample, roughly -1..1.
	// AirShare: how much of the outlet is heard in air (idle relief / dry exhaust) vs. under water through the hub.
	float Step(float Rpm, float Throttle, float Load, float AirShare, float LimiterCut)
	{
		const float Dt = 1.0f / Fs;
		const float Sub = (float)SubSteps;              // physics steps per sample (2 for the player, 1 for distant boats)
		const float H = Dt / Sub;
		const float DegPerS = Rpm * 6.0f;
		const float CycleDeg = Spec.Stroke == 2 ? 360.0f : 720.0f;
		// throttle: two-stroke reed intake area / four-stroke manifold pressure (idle ~0.35 bar)
		const float Thr = std::min(std::max(Throttle, 0.0f), 1.0f);
		const float Idle0 = Spec.Stroke == 2 ? (Spec.bDirectInjection ? IdleOpenDI : IdleOpenCarb) : 0.035f;
		const float Open = Idle0 + (1.0f - Idle0) * Thr * Thr;   // idle stop: the throttle is never fully shut
		const float Pman = Patm * (0.33f + 0.67f * std::sqrt(Thr));
		const float IdleK = std::min(std::max(1.0f - (Rpm - 600.0f) / 900.0f, 0.0f), 1.0f);
		float IntakeFlow = 0.0f;
		float StructSum = 0.0f, TorqueSum = 0.0f;
		for (int sub = 0; sub < (int)Sub; ++sub)
		{
			CrankDeg += DegPerS * H;
			if (CrankDeg >= CycleDeg) CrankDeg -= CycleDeg;
			for (int i = 0; i < NCyl; ++i)
			{
				FCyl& C = Cyl[i];
				float A = std::fmod(CrankDeg + C.Offset + 2.0f * CycleDeg, CycleDeg);   // 0 = firing TDC
				const float V = Volume(A);
				const float dV = V - C.Vprev;
				C.Vprev = V;
				const float T = std::min(std::max(C.U / (C.M * Cv()), 250.0f), 3200.0f);
				float P = (Gam - 1.0f) * C.U / V;
				// compression / expansion work
				C.U -= P * dV;
				// heat loss to the walls (keeps temperatures real)
				C.U -= 18.0f * H * (T - 420.0f) * C.M * Cv() * (1.0f + Rpm / 3000.0f);
				// spark
				const float Spark = SparkAngle(Rpm, Thr);
				const float Since = std::fmod(A - Spark + 2.0f * CycleDeg, CycleDeg);          // degrees since the spark
				const float SincePrev = std::fmod(C.LastA - Spark + 2.0f * CycleDeg, CycleDeg);
				if (Since < SincePrev && !C.bBurning)
				{
					// fresh charge diluted by burnt gas: past the dilution limit the flame doesn't take (carb
					// two-strokes "four-stroke" at idle; DI stratifies the charge, so it fires clean)
					const float FreshFrac = C.Fresh / std::max(C.M, 1e-9f);
					const float Limit = Spec.bDirectInjection || Spec.Stroke == 4 ? 0.08f : 0.36f;   // carb two-stroke light-load misfire limit
					const float Chance = std::min(std::max((FreshFrac - Limit * 0.55f) / (Limit * 0.9f), 0.0f), 1.0f);
					const bool bFire = Frand01() < Chance && Frand01() > LimiterCut * 0.8f;
					// cycle-to-cycle variation of the burn: larger when the charge is weak
					const float Cov = (Spec.bDirectInjection ? 0.03f : 0.06f) + 0.18f * (1.0f - Chance);
					C.Qcycle = bFire ? C.Fresh / 14.7f * 43e6f * 0.9f * C.Gain * std::max(0.3f, 1.0f + Cov * Frand()) : 0.0f;
					C.BurnSpeed = 1.0f + 0.15f * Frand();
					C.bBurning = bFire;
					if (bFire) ++DbgFires; else ++DbgMiss;
					DbgFresh = FreshFrac;
					C.Burned = 0.0f;
					C.FreshAtSpark = C.Fresh;
				}
				if (C.bBurning)
				{
					const float X = Since / (BurnDur * C.BurnSpeed);
					const float Xb = (X <= 0.0f) ? 0.0f : 1.0f - std::exp(-5.0f * X * X * X);
					const float Dx = std::max(Xb - C.Burned, 0.0f);
					C.Burned = Xb;
					C.U += C.Qcycle * Dx;
					C.Fresh = std::max(C.Fresh - C.FreshAtSpark * Dx, 0.0f);
					if (X > 1.6f) C.bBurning = false;
				}
				// gas exchange
				P = (Gam - 1.0f) * C.U / V;
				const float Tc = std::min(std::max(C.U / (C.M * Cv()), 250.0f), 3200.0f);
				// pressure in the small port volume behind the valve/port: it fills from the pipe waves over a
				// fraction of a millisecond (without it the explicit cylinder-pipe coupling rings at Nyquist)
				C.PortP += (C.Out + C.Back.Peek() - C.PortP) * 0.12f;
				const float Phead = Patm + C.PortP;
				float Aex = 0.0f, Ain = 0.0f;
				if (Spec.Stroke == 2)
				{
					const float X = PistonX(A);
					Aex = WExh * std::max(X - XExh, 0.0f);
					Ain = WTr * std::max(X - XTr, 0.0f);
				}
				else
				{
					Aex = ValveA * Lift(A, 130.0f, 370.0f);
					Ain = ValveA * Lift(A, 350.0f, 590.0f);
				}
				// exhaust: cylinder <-> runner
				float MdotEx = 0.0f;
				if (Aex > 0.0f)
				{
					MdotEx = Orifice(P, Tc, Phead, 800.0f, Aex * 0.7f);
					float Dm = MdotEx * H;
					Dm = std::min(Dm, 0.3f * C.M);
					Dm = std::max(Dm, -0.3f * C.M);
					const float Hs = Dm > 0.0f ? Cp() * Tc : Cp() * 800.0f;
					// loop scavenging pushes the burnt gas out ahead of the fresh charge (between perfect displacement and
					// perfect mixing): the outflow carries less fresh charge than the cylinder average
					const float Fr = C.Fresh / C.M;
					const float FreshOut = Dm > 0.0f ? Dm * (Spec.Stroke == 2 ? Fr * Fr : Fr) : 0.0f;
					C.M -= Dm;
					C.U -= Dm * Hs;
					C.Fresh -= FreshOut;
				}
				// intake: transfer from crankcase (two-stroke) or manifold (four-stroke)
				if (Ain > 0.0f)
				{
					float Pu, Tu;
					if (Spec.Stroke == 2)
					{
						const float Vcc = CrankcaseV(A);
						Pu = (Gam - 1.0f) * C.Ucc / Vcc;
						Tu = std::min(std::max(C.Ucc / (C.Mcc * Cv()), 250.0f), 900.0f);
					}
					else
					{
						Pu = Pman;
						Tu = 310.0f;
					}
					const float Pc = (Gam - 1.0f) * C.U / V;
					float Mdot = Orifice(Pu, Tu, Pc, Tc, Ain * 0.65f);
					if (i == 0) { DbgPcc = std::max(DbgPcc, Pu); DbgPcyl = Pc; DbgPhead = std::max(DbgPhead, Phead); DbgTrans += Mdot * H; }
					float Dm = Mdot * H;
					Dm = std::min(Dm, 0.3f * (Spec.Stroke == 2 ? C.Mcc : 1.0f));
					Dm = std::max(Dm, -0.3f * C.M);
					const float Hs = Dm > 0.0f ? Cp() * Tu : Cp() * Tc;
					C.M += Dm;
					C.U += Dm * Hs;
					if (Dm > 0.0f) C.Fresh += Dm;
					else C.Fresh = std::max(C.Fresh + Dm * C.Fresh / std::max(C.M, 1e-9f), 0.0f);
					if (Spec.Stroke == 2)
					{
						C.Mcc -= Dm;
						C.Ucc -= Dm * Hs;
					}
					else
					{
						IntakeFlow += Dm;
					}
				}
				// two-stroke crankcase: piston pumps; reed valve lets air in only (throttled)
				if (Spec.Stroke == 2)
				{
					const float Vcc = CrankcaseV(A);
					const float dVcc = Vcc - C.VccPrev;
					C.VccPrev = Vcc;
					const float Pcc = (Gam - 1.0f) * C.Ucc / Vcc;
					C.Ucc -= Pcc * dVcc;
					const float Pcc2 = (Gam - 1.0f) * C.Ucc / Vcc;
					if (Pcc2 < Patm)
					{
						float Mdot = Orifice(Patm, 300.0f, Pcc2, 300.0f, ReedA * Open * 0.6f);
						const float Dm = std::max(Mdot * H, 0.0f);
						C.Mcc += Dm;
						C.Ucc += Dm * Cp() * 300.0f;
						IntakeFlow += Dm;
					}
					C.Mcc = std::max(C.Mcc, 1e-7f);
					C.Ucc = std::max(C.Ucc, C.Mcc * Cv() * 250.0f);
				}
				C.M = std::max(C.M, 1e-7f);
				C.U = std::max(C.U, C.M * Cv() * 250.0f);
				C.Fresh = std::min(std::max(C.Fresh, 0.0f), C.M);
				// flow into the runner -> acoustic wave (rho c u = Z q); losses at the head
				const float Rho = std::max(Phead, 2e4f) / (Rg * 800.0f);
				float Qv = MdotEx / Rho;
				if (Aex > 0.0f && MdotEx > 0.0f)
				{
					// turbulent jet through the port: the blowdown jet is turbulent, its flow fluctuates by a fraction
					// that grows with jet velocity (shear-layer noise) - this is the exhaust's rasp and crackle
					const float U = Qv / (Aex * 0.7f);
					C.TurbLp += (Frand() - C.TurbLp) * 0.35f;    // shear-layer eddies: energy mostly below ~4 kHz
					C.TurbLp2 += (C.TurbLp - C.TurbLp2) * 0.35f;
					Qv *= 1.0f + KTurb * 2.0f * C.TurbLp2 * std::min((Spec.Stroke == 4 ? 0.35f : 0.1f) + U / 250.0f, 1.6f);
				}
				C.Qacc += Qv;
				// block: structure-borne combustion noise follows the rate of pressure rise
				const float Pn = (Gam - 1.0f) * C.U / V;
				DbgPeakP = std::max(DbgPeakP, Pn);
				// crank torque from this cylinder: gas force times the piston's lever arm (dx/dtheta)
				TorqueSum += (Pn - Patm) * Apist * (PistonX(A + 1.0f) - PistonX(A - 1.0f)) * 28.65f;
				const float Rise = Pn - C.Pprev;
				C.Pprev = Pn;
				StructSum += (Rise - C.RisePrev);
				C.RisePrev = Rise;
				C.LastA = A;
			}
		}
		// acoustic network, once per sample
		const float Zr = 1.2f * 520.0f / Runner.A * 0.35f;
		float Arrive[12];
		for (int i = 0; i < NCyl; ++i)
		{
			FCyl& C = Cyl[i];
			const float Back = C.Back.Read();
			const float Q = C.Qacc / Sub;
			C.Qacc = 0.0f;
			// pipes lose the highs (wall friction, heat transfer): one-pole loss on each trip
			C.BackLp += (Back - C.BackLp) * KLoss;
			C.QLp = Q;
			C.Out = KHead * C.BackLp + Zr * C.QLp;     // closed-ish runner head reflects, plus what the port pushes in
			C.Fwd.Write(C.Out);
			if (i == 0) { DbgOutMin = std::min(DbgOutMin, C.Out); DbgOutMax = std::max(DbgOutMax, C.Out); }
			Arrive[i] = C.Fwd.ReadAhead();
		}
		float BankOut[2] = {0.0f, 0.0f};
		for (int b = 0; b < NBank; ++b)
		{
			int K = 1;
			const float BankBack = Banks[b].Back.Read();
			float Sum = BankBack;
			for (int i = 0; i < NCyl; ++i) if (Cyl[i].Bank == b) { Sum += Arrive[i]; ++K; }
			const float Pj = 2.0f * Sum / K;
			for (int i = 0; i < NCyl; ++i) if (Cyl[i].Bank == b) Cyl[i].Back.Write(KJunc * (Pj - Arrive[i]));
			const float ToPipe = Pj - BankBack;
			Banks[b].Fwd.Write(KJunc * ToPipe);
			BankOut[b] = Banks[b].Fwd.ReadAhead();
		}
		float Rad = 0.0f;
		if (Spec.Kind == 0)
		{
			// outboard: the banks join and drop through the midsection to the hub
			const float MidBack = Mid.Back.Read();
			const int K = NBank + 1;
			float Sum = MidBack;
			for (int b = 0; b < NBank; ++b) Sum += BankOut[b];
			const float Pj = 2.0f * Sum / K;
			for (int b = 0; b < NBank; ++b) Banks[b].Back.Write(KJunc * (Pj - BankOut[b]));
			Mid.Fwd.Write(KJunc * (Pj - MidBack));
			const float End = Mid.Fwd.ReadAhead();
			Rad = OpenEnd(End, Mid, KEnd);
		}
		else
		{
			for (int b = 0; b < NBank; ++b)
			{
				const float End = BankOut[b];
				Rad += OpenEnd(End, Banks[b], KEnd);
			}
		}
		// radiated pressure: the pulsating part of the outlet flow, with a little of its rate of change
		// (radiation rises with frequency) - the mean flow is not heard
		// radiation from an open pipe end rises with frequency up to ~ka = 1 (a few kHz for an outlet this size),
		// then levels off; air absorbs and the cowl / hull shade the top octaves
		PresLo += (Rad - PresLo) * 0.08f;                 // ~650 Hz
		PresHi += (Rad - PresHi) * 0.55f;                 // ~6 kHz
		// carb / EFI two-strokes at idle are dull and bassy (owner recording of a racing 2.5 L V6 on the hose: the
		// 1.2-5 kHz band ~18 dB under the firing note); the crack comes in as the throttle opens
		// two-strokes at wide-open throttle: more rasp in the presence band (owner recordings of a 15 hp twin at ~6,100 rpm
		// and a 90 hp at ~4,400 rpm both sit ~6-10 dB above the model at 1.2-5 kHz; four-stroke recordings do not)
		const float BrightK = (Spec.Stroke == 2 ? 1.0f + 1.5f * Thr * Thr : 1.0f)
			* ((Spec.Stroke == 2 && !Spec.bDirectInjection) ? 0.2f + 0.8f * std::min(Thr * 1.5f, 1.0f) : 1.0f);
		const float Dr = Rad + KBright * BrightK * 0.35f * (PresHi - PresLo);
		AirLp += (Dr - AirLp) * 0.7f;                     // top-octave roll-off (~9 kHz)
		RadPrev = Rad;
		// in air (idle relief, dry outlet) vs through the water at the hub (dull, bubbly)
		WaterLp1 += (Dr - WaterLp1) * KWat;     // through the water at the hub: ~1.2-1.8 kHz roll-off
		WaterLp2 += (WaterLp1 - WaterLp2) * KWat;
		BubLp += (Frand() - BubLp) * 0.02f;
		const float Water = WaterLp2 * (1.0f + 0.9f * BubLp) * 1.6f;
		const float Air = AirLp;
		float Out = AirShare * Air + (1.0f - AirShare) * Water;
		DbgE[0] += Air * Air; DbgE[1] += Water * Water;
		// intake: reed / throttle-body flow pulsing through the airbox (an honk at the box resonance)
		const float If = IntakeFlow * Fs;
		const float Id = If - IntakePrev;
		IntakePrev = If;
		// airbox / plenum: a broad, well-damped resonance (silencer foam, large volume) - a narrow one would pick out
		// whichever engine harmonic sits on it and make the pitch jump through the rev range
		const float BoxF = (Spec.Stroke == 2 ? 240.0f : 380.0f) * std::pow(200.0f / std::max(Spec.Hp, 20.0f), 0.2f);
		IntakeRes = Resonate(IntakeRes, IntakeResV, Id, BoxF, 0.45f);
		Out += IntakeRes * (Spec.Stroke == 2 ? 0.9f : 0.5f) * 3.0e6f * KInt;   // calibrated: intake ~ -6 dB under the exhaust at full throttle
		DbgE[2] += IntakeRes * IntakeRes * 3.6e13f; DbgE[4] += Rad * Rad;
		// mounts and transom: the crank torque surges once per firing; through the engine mounts and the hull this is
		// the low throb heard (and felt) at the helm, always at the firing frequency
		const float Tq = TorqueSum / Sub;
		TqLp1 += (Tq - TqLp1) * 0.045f;   // ~350 Hz: hull and mounts pass only the low part
		TqLp2 += (TqLp1 - TqLp2) * 0.045f;
		Out += TqLp2 * KTq;
		DbgS[6] = TqLp2 * KTq;
		// block: structure-borne combustion knock through the powerhead's modes
		static const float ModeF[3] = {850.0f, 2100.0f, 4300.0f};
		float Struct = 0.0f;
		for (int k = 0; k < 3; ++k)
		{
			Block[k] = Resonate(Block[k], BlockV[k], StructSum, ModeF[k], 0.04f);
			Struct += Block[k];
		}
		Out += Struct * 0.5f * KStr * (Spec.bDirectInjection ? 1.6f : 1.0f);   // calibrated: block ~ -10 dB under the exhaust
		DbgE[3] += Struct * Struct * 0.25f;
		DbgS[0] = Air; DbgS[1] = Water; DbgS[2] = IntakeRes * 6.0e6f; DbgS[3] = Struct * 0.5f; DbgS[4] = Rad; DbgS[5] = Cyl[0].Out;
		(void)Load; (void)IdleK;
		// remove DC and sub-audio drift (two one-pole high-passes at ~25 Hz)
		const float Kh = 1.0f - 2.0f * 3.14159265f * 25.0f / Fs;
		Hp1 = Kh * (Hp1 + Out - HpIn1); HpIn1 = Out;
		Hp2 = Kh * (Hp2 + Hp1 - HpIn2); HpIn2 = Hp1;
		return Hp2 * OutGain();
	}

private:
	struct FDelay
	{
		std::vector<float> Buf;
		int Pos = 0;
		float LastV = 0.0f;
		void Init(int N) { Buf.assign(std::max(N, 2), 0.0f); Pos = 0; LastV = 0.0f; }
		float Read() const { return Buf[Pos]; }            // value written N samples ago (call before Write)
		float Peek() const { return Buf[Pos]; }
		float ReadAhead() const { return Buf[Pos]; }       // after Write: next oldest
		float Last() const { return LastV; }
		void Write(float V) { LastV = Buf[Pos]; Buf[Pos] = V; Pos = (Pos + 1) % (int)Buf.size(); }
	};
	struct FPipe { FDelay Fwd, Back; float RefLp = 0.0f; };
	struct FCyl
	{
		float Offset = 0.0f, Gain = 1.0f;
		int Bank = 0;
		float M = 0.0f, U = 0.0f, Fresh = 0.0f, Vprev = 0.0f, LastA = 0.0f;
		float Mcc = 0.0f, Ucc = 0.0f, VccPrev = 0.0f;
		bool bBurning = false;
		float Qcycle = 0.0f, Burned = 0.0f, FreshAtSpark = 0.0f, BurnSpeed = 1.0f;
		float Qacc = 0.0f, Out = 0.0f, Pprev = 0.0f, RisePrev = 0.0f, BackLp = 0.0f, QLp = 0.0f, PortP = 0.0f, TurbLp = 0.0f, TurbLp2 = 0.0f;
		FDelay Fwd, Back;
	};
	struct FRunner { float A = 1e-3f; };

	float OpenEnd(float Arrive, FPipe& P, float R)
	{
		// open end: most of the wave reflects inverted (low frequencies), the highs radiate out
		P.RefLp += (Arrive - P.RefLp) * 0.25f;
		const float Refl = -R * P.RefLp;
		P.Back.Write(Refl);
		return Arrive - Refl;     // outflow ~ forward minus reflected
	}
	float Resonate(float Y, float& Yv, float X, float F, float Damp) const
	{
		const float W = 2.0f * 3.14159265f * F / Fs;
		Yv += (X - Y) * W * W - Yv * 2.0f * Damp * W;
		return Y + Yv;
	}
	float Volume(float A) const { return Vc + Apist * PistonX(A); }
	float PistonX(float Adeg) const
	{
		// table lookup (0.5 deg steps, linear interpolation)
		float F = Adeg * 2.0f;
		F -= 720.0f * std::floor(F / 720.0f);
		const int I = (int)F;
		const float T = F - I;
		return XTab[I] + (XTab[I + 1] - XTab[I]) * T;
	}
	float PistonXExact(float Adeg) const
	{
		const float a = Adeg * 0.01745329f;
		const float s = std::sin(a), c = std::cos(a);
		return Crank * (1.0f - c) + Rod - std::sqrt(std::max(Rod * Rod - Crank * Crank * s * s, 1e-9f));
	}
	float CrankcaseV(float A) const { return VccMax - Apist * PistonX(A); }
	static float Lift(float A, float Open, float Close)
	{
		const float Dur = Close - Open;
		const float X = std::fmod(A - Open + 1440.0f, 720.0f);
		if (X > Dur) return 0.0f;
		const float S = std::sin(3.14159265f * X / Dur);
		return S * S;
	}
	float SparkAngle(float Rpm, float Thr) const
	{
		// advance grows with speed and throttle; idle is near TDC (outboards idle retarded)
		const float Adv = std::min(Rpm / 4000.0f, 1.0f) * (Spec.Stroke == 2 ? 22.0f : 22.0f) * (0.6f + 0.4f * Thr);
		const float Base = Spec.Stroke == 2 ? (Spec.bDirectInjection ? 2.0f : 4.0f) : 5.0f;
		const float CycleDeg = Spec.Stroke == 2 ? 360.0f : 720.0f;
		float S = Base - Adv;
		if (S < 0.0f) S += CycleDeg;
		return S;
	}
	static float Orifice(float Pu, float Tu, float Pd, float Td, float A)
	{
		// isentropic compressible flow; positive = from u to d
		if (A <= 0.0f) return 0.0f;
		float Sign = 1.0f;
		if (Pd > Pu) { std::swap(Pu, Pd); std::swap(Tu, Td); Sign = -1.0f; }
		float Pr = Pd / std::max(Pu, 1.0f);
		Pr = std::max(Pr, 0.537f);   // choked
		// very small pressure differences: viscous (linear) flow - the inviscid formula's infinite slope at
		// equal pressures would make the cylinder / exhaust coupling numerically unstable
		constexpr float PrLam = 0.99f;
		float LamK = 1.0f;
		if (Pr > PrLam) { LamK = (1.0f - Pr) / (1.0f - PrLam); Pr = PrLam; }
		const float Fk = std::min((Pr - 0.537f) / (1.0f - 0.537f), 1.0f) * 256.0f;
		const int Ik = std::min((int)Fk, 255);
		const float Psi = PsiTab[Ik] + (PsiTab[Ik + 1] - PsiTab[Ik]) * (Fk - Ik);
		return Sign * LamK * A * Pu / std::sqrt(Rg * std::max(Tu, 200.0f)) * Psi;
	}
	static constexpr float Cv() { return Rg / (Gam - 1.0f); }
	static constexpr float Cp() { return Gam * Rg / (Gam - 1.0f); }
	float OutGain() const { return GainK; }
public:
	float GainK = 1.6e-5f;           // overall level (calibrated)
	float IdleOpenCarb = 0.005f;     // carb two-stroke idle stop: ~15-20 % of cycles misfire (the "four-stroking" lope)
	float IdleOpenDI = 0.015f;       // DI idle: lean stratified charge, ~14 bar peak
	int SubSteps = 2;
private:
	float TqLp1 = 0, TqLp2 = 0, KTq = 50.0f, TqShare = 1.0f;   // firing throb: 3x (two-stroke) / 2.5x (four-stroke) the exhaust - keeps the firing pitch steady through the rev range
	float PresLo = 0, PresHi = 0, AirLp = 0;
	float KRun = 1, KMid = 1, KPort = 1, KLoss = 0.75f, KBright = 4, KInt = 1, KStr = 1, KWat = 0.18f, KTurb = 0.45f, KHead = 0.8f, KJunc = 0.85f, KEnd = 0.4f;
public:
	float DbgPeakP = 0.0f; int DbgFires = 0, DbgMiss = 0; double DbgE[5] = {0,0,0,0,0}; float DbgS[7] = {}; float DbgOutMin = 0, DbgOutMax = 0; float DbgFresh = 0.0f, DbgPcc = 0.0f, DbgPcyl = 0.0f, DbgPhead = 0.0f, DbgTrans = 0.0f;   // diagnostics
private:
	float Frand() { Rng = Rng * 1664525u + 1013904223u; return (float)((Rng >> 8) & 0xFFFF) / 32768.0f - 1.0f; }
	float Frand01() { return 0.5f * (Frand() + 1.0f); }

	FEnginePhysSpec Spec;
	float Fs = 48000.0f;
	uint32_t Rng = 1;
	int NCyl = 4, NBank = 1;
	float StrokeM = 0.07f, Bore = 0.09f, Apist = 0.006f, Crank = 0.035f, Rod = 0.14f, Vc = 1e-4f;
	float ExhOpen = 90.0f, TrOpen = 120.0f, XExh = 0.0f, XTr = 0.0f, WExh = 0.05f, WTr = 0.08f, VccMax = 1e-3f, ReedA = 1e-3f;
	float ValveA = 1e-3f, BurnDur = 50.0f;
	float CrankDeg = 0.0f;
	float XTab[722] = {};
	static float PsiTab[257];
	std::vector<FCyl> Cyl;
	std::vector<FPipe> Banks;
	FPipe Mid;
	FRunner Runner;
	float RadPrev = 0.0f, WaterLp1 = 0.0f, WaterLp2 = 0.0f, BubLp = 0.0f;
	float IntakePrev = 0.0f, IntakeRes = 0.0f, IntakeResV = 0.0f;
	float Block[3] = {0, 0, 0}, BlockV[3] = {0, 0, 0};
	float Hp1 = 0.0f, Hp2 = 0.0f, HpIn1 = 0.0f, HpIn2 = 0.0f;
};

inline float FEnginePhysSim::PsiTab[257] = {};
