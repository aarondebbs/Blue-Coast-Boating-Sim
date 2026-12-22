#include "BoatHullGeometry.h"

namespace
{
	// section ids (aliases, not a using-directive: unity builds merge this file with others)
	constexpr BoatMeshSection::Type SecTopsides = BoatMeshSection::Topsides;
	constexpr BoatMeshSection::Type SecBottom = BoatMeshSection::Bottom;
	constexpr BoatMeshSection::Type SecDeck = BoatMeshSection::Deck;
	constexpr BoatMeshSection::Type SecSuperstructure = BoatMeshSection::Superstructure;
	constexpr BoatMeshSection::Type SecGlass = BoatMeshSection::Glass;
	constexpr BoatMeshSection::Type SecUpholstery = BoatMeshSection::Upholstery;
	constexpr BoatMeshSection::Type SecEngine = BoatMeshSection::Engine;
	constexpr BoatMeshSection::Type SecMetal = BoatMeshSection::Metal;
	constexpr BoatMeshSection::Type SecTubes = BoatMeshSection::Tubes;
	constexpr BoatMeshSection::Type SecAccent = BoatMeshSection::Accent;
	constexpr BoatMeshSection::Type SecStitching = BoatMeshSection::Stitching;
	constexpr BoatMeshSection::Type SecSticker = BoatMeshSection::Sticker;
	constexpr BoatMeshSection::Type SecWheelRim = BoatMeshSection::WheelRim;

	FVector Mir(const FVector& V, float Side) { return FVector(V.X, V.Y * Side, V.Z); }

	struct FHullProfile
	{
		FVector Keel, Bottom1, Chine, Topside1, Sheer; // starboard (+Y) side
		float SheerZ = 0.0f;
		float HalfBeam = 0.0f;
	};

	class FGeo
	{
	public:
		FGeo(const FBoatVisualParams& InP, TArray<FBoatMeshSection>& InS)
			: P(InP), S(InS), L(InP.LengthCm), B(InP.BeamCm), H(InP.HeightCm)
		{
		}

		void Build()
		{
			BuildHull();
			BuildRubRail();
			switch (P.Style)
			{
			case EHullStyle::OpenBow:       BuildOpenBow(); break;
			case EHullStyle::Offshore:      BuildOffshore(); break;
			case EHullStyle::CenterConsole: BuildCenterConsole(); break;
			case EHullStyle::DayCruiser:    BuildDayCruiser(); break;
			case EHullStyle::SportCruiser:  BuildSportCruiser(); break;
			case EHullStyle::CabinCruiser:  BuildCabinCruiser(); break;
			case EHullStyle::RIB:           BuildRIB(); break;
			}
			BuildDrives();
			FinishNormals();
		}

		/** Helm position (seat floor point), used by the pawn for the driver/camera. */
		FVector HelmFloor() const { return FVector(X(HelmT()), HB(HelmT()) * HelmSide(), Sole(HelmT())); }

	private:
		const FBoatVisualParams& P;
		TArray<FBoatMeshSection>& S;
		float L, B, H;

		// ------------------------------------------------------------ low-level mesh helpers

		int32 Vert(int32 Sec, const FVector& V, const FVector& N)
		{
			FBoatMeshSection& M = S[Sec];
			M.Normals.Add(N);
			M.UVs.Add(FVector2D(V.X * 0.01, (V.Y + V.Z) * 0.01));
			return M.Vertices.Add(V);
		}

		/** Adds a triangle facing Hint. bAccumulate: add face normal to the vertex normals (smooth shading). */
		void Tri(int32 Sec, int32 A, int32 Bi, int32 C, const FVector& Hint, bool bAccumulate)
		{
			FBoatMeshSection& M = S[Sec];
			const FVector VA = M.Vertices[A];
			const FVector VB = M.Vertices[Bi];
			const FVector VC = M.Vertices[C];
			// Unreal's front-face normal for (A, B, C), matching UKismetProceduralMeshLibrary.
			FVector N = FVector::CrossProduct(VB - VC, VA - VC);
			if (FVector::DotProduct(N, Hint) < 0.0)
			{
				const int32 T = Bi;
				Bi = C;
				C = T;
				N = -N;
			}
			if (P.bFlipWinding)
			{
				M.Triangles.Add(A); M.Triangles.Add(C); M.Triangles.Add(Bi);
			}
			else
			{
				M.Triangles.Add(A); M.Triangles.Add(Bi); M.Triangles.Add(C);
			}
			if (bAccumulate)
			{
				M.Normals[A] += N;
				M.Normals[Bi] += N;
				M.Normals[C] += N;
			}
		}

		/** Smooth grid: Pos(i, j) gives the vertex, Hint(centroid) the outward direction of each quad. */
		template <typename PosFn, typename HintFn>
		void Strip(int32 Sec, int32 NI, int32 NJ, PosFn Pos, HintFn Hint)
		{
			TArray<int32> Idx;
			for (int32 i = 0; i < NI; ++i)
			{
				for (int32 j = 0; j < NJ; ++j)
				{
					Idx.Add(Vert(Sec, Pos(i, j), FVector::ZeroVector));
				}
			}
			const FBoatMeshSection& M = S[Sec];
			for (int32 i = 0; i + 1 < NI; ++i)
			{
				for (int32 j = 0; j + 1 < NJ; ++j)
				{
					const int32 A = Idx[i * NJ + j];
					const int32 Bq = Idx[(i + 1) * NJ + j];
					const int32 C = Idx[(i + 1) * NJ + j + 1];
					const int32 D = Idx[i * NJ + j + 1];
					const FVector Centroid = (M.Vertices[A] + M.Vertices[Bq] + M.Vertices[C] + M.Vertices[D]) * 0.25;
					const FVector Hn = Hint(Centroid);
					Tri(Sec, A, Bq, C, Hn, true);
					Tri(Sec, A, C, D, Hn, true);
				}
			}
		}

		/** Flat polygon (fan from centroid) facing Normal. */
		void FlatPoly(int32 Sec, const TArray<FVector>& Pts, const FVector& Normal)
		{
			if (Pts.Num() < 3)
			{
				return;
			}
			FVector C = FVector::ZeroVector;
			for (const FVector& Pt : Pts)
			{
				C += Pt;
			}
			C = C / (double)Pts.Num();
			const int32 Ci = Vert(Sec, C, Normal);
			TArray<int32> Idx;
			for (const FVector& Pt : Pts)
			{
				Idx.Add(Vert(Sec, Pt, Normal));
			}
			for (int32 k = 0; k < Idx.Num(); ++k)
			{
				Tri(Sec, Ci, Idx[k], Idx[(k + 1) % Idx.Num()], Normal, false);
			}
		}

		/** Six-sided solid from 8 corners, index = x + 2y + 4z (0 = min side). */
		void Hexa(int32 Sec, const FVector C[8])
		{
			static const int32 Faces[6][4] = {
				{0, 2, 6, 4}, {1, 3, 7, 5}, {0, 1, 5, 4}, {2, 3, 7, 6}, {0, 1, 3, 2}, {4, 5, 7, 6}};
			FVector Center = FVector::ZeroVector;
			for (int32 k = 0; k < 8; ++k)
			{
				Center += C[k];
			}
			Center = Center / 8.0;
			for (int32 f = 0; f < 6; ++f)
			{
				const FVector A = C[Faces[f][0]], Bv = C[Faces[f][1]], Cv = C[Faces[f][2]], D = C[Faces[f][3]];
				const FVector FaceCenter = (A + Bv + Cv + D) * 0.25;
				FVector N = FVector::CrossProduct(Cv - A, D - Bv).GetSafeNormal();
				if (FVector::DotProduct(N, FaceCenter - Center) < 0.0)
				{
					N = -N;
				}
				if (N.IsNearlyZero())
				{
					N = (FaceCenter - Center).GetSafeNormal();
				}
				const int32 I0 = Vert(Sec, A, N), I1 = Vert(Sec, Bv, N), I2 = Vert(Sec, Cv, N), I3 = Vert(Sec, D, N);
				Tri(Sec, I0, I1, I2, N, false);
				Tri(Sec, I0, I2, I3, N, false);
			}
		}

		void Box(int32 Sec, const FVector& C, const FVector& Half, const FRotator& Rot = FRotator::ZeroRotator)
		{
			FVector Cs[8];
			for (int32 k = 0; k < 8; ++k)
			{
				const FVector Local((k & 1) ? Half.X : -Half.X, (k & 2) ? Half.Y : -Half.Y, (k & 4) ? Half.Z : -Half.Z);
				Cs[k] = C + Rot.RotateVector(Local);
			}
			Hexa(Sec, Cs);
		}

		/** Box whose top face is smaller and shifted aft/fore: cabins, consoles, cowlings. */
		void Frustum(int32 Sec, const FVector& Base, float BotHX, float BotHY, float TopHX, float TopHY, float Height, float TopShiftX)
		{
			FVector Cs[8];
			for (int32 k = 0; k < 8; ++k)
			{
				const bool bTop = (k & 4) != 0;
				const float HX = bTop ? TopHX : BotHX;
				const float HY = bTop ? TopHY : BotHY;
				Cs[k] = Base + FVector(((k & 1) ? HX : -HX) + (bTop ? TopShiftX : 0.0f), (k & 2) ? HY : -HY, bTop ? Height : 0.0f);
			}
			Hexa(Sec, Cs);
		}

		void Cylinder(int32 Sec, const FVector& A, const FVector& Bp, float R, int32 Sides, bool bCaps)
		{
			const FVector D = (Bp - A).GetSafeNormal();
			if (D.IsNearlyZero())
			{
				return;
			}
			const FVector Ref = FMath::Abs(D.Z) < 0.9 ? FVector(0.0, 0.0, 1.0) : FVector(1.0, 0.0, 0.0);
			const FVector U = FVector::CrossProduct(D, Ref).GetSafeNormal();
			const FVector V = FVector::CrossProduct(D, U).GetSafeNormal();
			TArray<int32> RingA, RingB;
			TArray<FVector> CapA, CapB;
			for (int32 k = 0; k <= Sides; ++k)
			{
				const float Ang = 2.0f * PI * k / Sides;
				const FVector Dir = U * FMath::Cos(Ang) + V * FMath::Sin(Ang);
				RingA.Add(Vert(Sec, A + Dir * R, Dir));
				RingB.Add(Vert(Sec, Bp + Dir * R, Dir));
				if (k < Sides)
				{
					CapA.Add(A + Dir * R);
					CapB.Add(Bp + Dir * R);
				}
			}
			for (int32 k = 0; k < Sides; ++k)
			{
				const float Ang = 2.0f * PI * (k + 0.5f) / Sides;
				const FVector Dir = U * FMath::Cos(Ang) + V * FMath::Sin(Ang);
				Tri(Sec, RingA[k], RingB[k], RingB[k + 1], Dir, false);
				Tri(Sec, RingA[k], RingB[k + 1], RingA[k + 1], Dir, false);
			}
			if (bCaps)
			{
				FlatPoly(Sec, CapA, -D);
				FlatPoly(Sec, CapB, D);
			}
		}

		/** Ring (steering wheel rim). Axis is the ring's normal. */
		void Torus(int32 Sec, const FVector& Center, const FVector& Axis, float MajorR, float MinorR, int32 SegMajor, int32 SegMinor)
		{
			const FVector N = Axis.GetSafeNormal();
			const FVector Ref = FMath::Abs(N.Z) < 0.9 ? FVector(0.0, 0.0, 1.0) : FVector(1.0, 0.0, 0.0);
			const FVector U = FVector::CrossProduct(N, Ref).GetSafeNormal();
			const FVector V = FVector::CrossProduct(N, U).GetSafeNormal();
			TArray<int32> Idx;
			for (int32 i = 0; i <= SegMajor; ++i)
			{
				const float A = 2.0f * PI * i / SegMajor;
				const FVector Radial = U * FMath::Cos(A) + V * FMath::Sin(A);
				for (int32 j = 0; j <= SegMinor; ++j)
				{
					const float Bt = 2.0f * PI * j / SegMinor;
					const FVector Dir = Radial * FMath::Cos(Bt) + N * FMath::Sin(Bt);
					Idx.Add(Vert(Sec, Center + Radial * MajorR + Dir * MinorR, Dir));
				}
			}
			const int32 NJ = SegMinor + 1;
			const FBoatMeshSection& M = S[Sec];
			for (int32 i = 0; i < SegMajor; ++i)
			{
				for (int32 j = 0; j < SegMinor; ++j)
				{
					const int32 A = Idx[i * NJ + j], Bq = Idx[(i + 1) * NJ + j], C = Idx[(i + 1) * NJ + j + 1], D = Idx[i * NJ + j + 1];
					const FVector Hn = (M.Normals[A] + M.Normals[Bq] + M.Normals[C] + M.Normals[D]);
					Tri(Sec, A, Bq, C, Hn, false);
					Tri(Sec, A, C, D, Hn, false);
				}
			}
		}

		void FinishNormals()
		{
			for (FBoatMeshSection& M : S)
			{
				for (FVector& N : M.Normals)
				{
					N = N.GetSafeNormal();
					if (N.IsNearlyZero())
					{
						N = FVector(0.0, 0.0, 1.0);
					}
				}
			}
		}

		// ------------------------------------------------------------ hull shape

		float TaperStart() const
		{
			switch (P.Style)
			{
			case EHullStyle::Offshore:     return 0.30f;
			case EHullStyle::CabinCruiser: return 0.50f;
			case EHullStyle::SportCruiser: return 0.45f;
			default:                       return 0.42f;
			}
		}

		float X(float T) const { return -L * 0.5f + T * L; }

		/** Half beam at the sheer. */
		float HB(float T) const
		{
			float Bh = B * 0.5f;
			const float Ts = TaperStart();
			if (T > Ts)
			{
				const float U = FMath::Clamp((T - Ts) / (1.0f - Ts), 0.0f, 1.0f);
				Bh *= FMath::Pow(FMath::Max(FMath::Cos(U * HALF_PI), 0.0f), 0.75f);
			}
			Bh *= 0.93f + 0.07f * FMath::SmoothStep(0.0f, 0.25f, T);
			return FMath::Max(Bh, 0.0f);
		}

		float KeelZ(float T) const { return -H * 0.5f + H * 0.6f * FMath::Pow(FMath::SmoothStep(0.55f, 1.0f, T), 1.6f); }
		float SheerZ(float T) const { return H * 0.5f + H * 0.14f * FMath::Pow(T, 2.2f); }

		float DeadriseAt(float T) const
		{
			const float D0 = P.DeadriseDeg;
			return D0 + (55.0f - D0) * FMath::Pow(FMath::SmoothStep(0.45f, 1.0f, T), 1.3f);
		}

		float CockpitWindow(float T) const
		{
			const float A = P.CockpitStart, E = P.CockpitEnd;
			if (E <= A)
			{
				return 0.0f;
			}
			return FMath::SmoothStep(A, A + 0.05f, T) * (1.0f - FMath::SmoothStep(E - 0.05f, E, T));
		}

		float CockpitDepthMax() const
		{
			switch (P.Style)
			{
			case EHullStyle::CabinCruiser: return H * 0.30f;
			case EHullStyle::RIB:          return H * 0.30f;
			case EHullStyle::Offshore:     return H * 0.40f;
			default:                       return H * 0.45f;
			}
		}

		float Sole(float T) const
		{
			const float MaxDepth = FMath::Max(SheerZ(T) - KeelZ(T) - H * 0.18f, 0.0f);
			return SheerZ(T) - FMath::Min(CockpitDepthMax() * CockpitWindow(T), MaxDepth);
		}

		/** Gunwale inner edge (half width). */
		float GunwaleY(float T) const
		{
			const float Width = FMath::Clamp(B * 0.07f, 10.0f, 30.0f);
			return FMath::Max(HB(T) - Width, 0.0f);
		}

		FHullProfile Profile(float T) const
		{
			FHullProfile Pr;
			const float Xc = X(T);
			const float Bh = HB(T);
			const float Zk = KeelZ(T);
			const float Zs = SheerZ(T);
			const float Bc = 0.86f * Bh;
			const float TanD = FMath::Tan(FMath::DegreesToRadians(DeadriseAt(T)));
			const float Zc = FMath::Max(FMath::Min(Zk + Bc * TanD, Zs - 0.18f * H), Zk);
			const float Z1 = FMath::Min(Zk + 0.5f * Bc * TanD * 0.9f, Zc);
			// Raked stem: lower points of the bow sit further aft than the sheer (forefoot curve).
			const float Rake = L * 0.13f * FMath::Pow(FMath::SmoothStep(0.6f, 1.0f, T), 1.4f);
			auto Xr = [&](float Z) { return Xc - Rake * FMath::Clamp((Zs - Z) / FMath::Max(Zs - Zk, 1.0f), 0.0f, 1.0f); };
			const float Zt = FMath::Lerp(Zc, Zs, 0.45f);
			Pr.Keel = FVector(Xr(Zk), 0.0f, Zk);
			Pr.Bottom1 = FVector(Xr(Z1), 0.5f * Bc, Z1);
			Pr.Chine = FVector(Xr(Zc), Bc, Zc);
			Pr.Topside1 = FVector(Xr(Zt), FMath::Lerp(Bc, Bh, 0.7f), Zt);
			Pr.Sheer = FVector(Xc, Bh, Zs);
			Pr.SheerZ = Zs;
			Pr.HalfBeam = Bh;
			return Pr;
		}

		/** Point on the topside, F = 0 at the chine, 1 at the sheer. */
		static FVector TopsideAt(const FHullProfile& Pr, float F)
		{
			F = FMath::Clamp(F, 0.0f, 1.0f);
			if (F <= 0.5f)
			{
				return FMath::Lerp(Pr.Chine, Pr.Topside1, F / 0.5f);
			}
			return FMath::Lerp(Pr.Topside1, Pr.Sheer, (F - 0.5f) / 0.5f);
		}

		static constexpr int32 NS = 40;
		float StationT(int32 i) const { return (float)i / (NS - 1); }

		void BuildHull()
		{
			TArray<FHullProfile> Prof;
			for (int32 i = 0; i < NS; ++i)
			{
				Prof.Add(Profile(StationT(i)));
			}

			// SecBottom: chine(-) .. keel .. chine(+)
			Strip(SecBottom, NS, 5,
				[&](int32 i, int32 j)
				{
					const FHullProfile& Pr = Prof[i];
					switch (j)
					{
					case 0: return Mir(Pr.Chine, -1.0f);
					case 1: return Mir(Pr.Bottom1, -1.0f);
					case 2: return Pr.Keel;
					case 3: return Pr.Bottom1;
					default: return Pr.Chine;
					}
				},
				[](const FVector& C) { return FVector(0.0, C.Y > 0.0 ? 0.35 : -0.35, -1.0); });

			// SecTopsides, split into paint and stripe bands.
			struct FBand { float From, To; int32 Sec; };
			TArray<FBand> Bands;
			float Cur = 0.0f;
			for (const FVector2D& St : P.Stripes)
			{
				const float A = FMath::Clamp((float)St.X, 0.0f, 1.0f);
				const float E = FMath::Clamp((float)St.Y, 0.0f, 1.0f);
				if (E <= A || A < Cur)
				{
					continue;
				}
				if (A > Cur)
				{
					Bands.Add({Cur, A, SecTopsides});
				}
				Bands.Add({A, E, SecAccent});
				Cur = E;
			}
			if (Cur < 1.0f)
			{
				Bands.Add({Cur, 1.0f, SecTopsides});
			}

			for (const float Side : {1.0f, -1.0f})
			{
				for (const FBand& Bd : Bands)
				{
					Strip(Bd.Sec, NS, 3,
						[&](int32 i, int32 j)
						{
							const float T = StationT(i);
							float From = Bd.From, To = Bd.To;
							if (P.bStripeSweep && Bd.Sec == SecAccent)
							{
								const float Rise = 0.3f * FMath::Pow(T, 2.0f);
								From = FMath::Min(From + Rise, 0.97f);
								To = FMath::Min(To + Rise, 0.99f);
							}
							else if (P.bStripeSweep)
							{
								// keep the paint bands meeting the swept stripe
								const float Rise = 0.3f * FMath::Pow(T, 2.0f);
								if (From > 0.0f) { From = FMath::Min(From + Rise, 0.99f); }
								if (To < 1.0f) { To = FMath::Min(To + Rise, 0.97f); }
							}
							const float F = FMath::Lerp(From, To, j * 0.5f);
							return Mir(TopsideAt(Prof[i], F), Side);
						},
						[Side](const FVector& C) { return FVector(C.X > 0.0 ? 0.2 : 0.0, Side, 0.0); });
				}
			}

			// SecDeck: gunwale tops, cockpit walls, cockpit sole / foredeck.
			for (const float Side : {1.0f, -1.0f})
			{
				Strip(SecDeck, NS, 2,
					[&](int32 i, int32 j)
					{
						const float T = StationT(i);
						return j == 0 ? Mir(Prof[i].Sheer, Side) : FVector(X(T), GunwaleY(T) * Side, SheerZ(T));
					},
					[](const FVector&) { return FVector(0.0, 0.0, 1.0); });

				Strip(SecDeck, NS, 2,
					[&](int32 i, int32 j)
					{
						const float T = StationT(i);
						return FVector(X(T), GunwaleY(T) * Side, j == 0 ? SheerZ(T) : Sole(T));
					},
					[Side](const FVector&) { return FVector(0.0, -Side, 0.0); });
			}
			Strip(SecDeck, NS, 3,
				[&](int32 i, int32 j)
				{
					const float T = StationT(i);
					const float Crown = H * 0.04f * (1.0f - CockpitWindow(T));
					if (j == 1)
					{
						return FVector(X(T), 0.0f, Sole(T) + Crown);
					}
					return FVector(X(T), GunwaleY(T) * (j == 0 ? -1.0f : 1.0f), Sole(T));
				},
				[](const FVector&) { return FVector(0.0, 0.0, 1.0); });

			// Transom
			const FHullProfile& Tr = Prof[0];
			const float Crown0 = H * 0.04f * (1.0f - CockpitWindow(0.0f));
			TArray<FVector> Poly = {
				Mir(Tr.Sheer, -1.0f), Mir(Tr.Topside1, -1.0f), Mir(Tr.Chine, -1.0f), Mir(Tr.Bottom1, -1.0f), Tr.Keel,
				Tr.Bottom1, Tr.Chine, Tr.Topside1, Tr.Sheer,
				FVector(Tr.Keel.X, GunwaleY(0.0f), Sole(0.0f)), FVector(Tr.Keel.X, 0.0f, Sole(0.0f) + Crown0),
				FVector(Tr.Keel.X, -GunwaleY(0.0f), Sole(0.0f))};
			FlatPoly(SecTopsides, Poly, FVector(-1.0, 0.0, 0.0));
		}

		void BuildRubRail()
		{
			const float R = FMath::Clamp(B * 0.012f, 2.5f, 5.0f);
			for (const float Side : {1.0f, -1.0f})
			{
				for (int32 i = 0; i + 1 < NS; ++i)
				{
					const FHullProfile A = Profile(StationT(i));
					const FHullProfile Bp = Profile(StationT(i + 1));
					Cylinder(SecMetal, Mir(A.Sheer, Side) + FVector(0.0, Side * R * 0.5, -R), Mir(Bp.Sheer, Side) + FVector(0.0, Side * R * 0.5, -R), R, 6, false);
				}
			}
		}

		// ------------------------------------------------------------ fittings

		float HelmT() const
		{
			switch (P.Style)
			{
			case EHullStyle::CenterConsole: return 0.47f;
			case EHullStyle::CabinCruiser:  return 0.40f;
			case EHullStyle::Offshore:      return 0.47f;
			case EHullStyle::RIB:           return 0.48f;
			default:                        return FMath::Clamp(P.CockpitEnd - 0.18f, 0.3f, 0.6f);
			}
		}

		float HelmSide() const
		{
			return (P.Style == EHullStyle::CenterConsole || P.Style == EHullStyle::RIB || P.Style == EHullStyle::Offshore) ? 0.0f : 0.45f;
		}

		void Windshield(float T, float HalfHeight, float PitchDeg, float WidthFrac, float BaseZ)
		{
			const float W = HB(T) * WidthFrac;
			const FRotator Rot(PitchDeg, 0.0f, 0.0f);
			const FVector Center(X(T), 0.0f, BaseZ + HalfHeight * FMath::Cos(FMath::DegreesToRadians(PitchDeg)));
			Box(SecGlass, Center, FVector(1.2f, W, HalfHeight), Rot);
			// stainless frame along top and sides
			const FVector TL = Center + Rot.RotateVector(FVector(0.0f, -W, HalfHeight));
			const FVector TR = Center + Rot.RotateVector(FVector(0.0f, W, HalfHeight));
			const FVector BL = Center + Rot.RotateVector(FVector(0.0f, -W, -HalfHeight));
			const FVector BR = Center + Rot.RotateVector(FVector(0.0f, W, -HalfHeight));
			Cylinder(SecMetal, TL, TR, 1.6f, 6, true);
			Cylinder(SecMetal, BL, TL, 1.4f, 6, true);
			Cylinder(SecMetal, BR, TR, 1.4f, 6, true);
		}

		/** Seat on a floor point, facing +X rotated by Yaw. */
		void Seat(const FVector& Floor, float HalfX, float HalfY, float Height, bool bBack, float Yaw = 0.0f, int32 StyleOverride = -1)
		{
			const int32 Style = StyleOverride >= 0 ? StyleOverride : P.SeatStyle;
			const FRotator R(0.0f, Yaw, 0.0f);
			auto At = [&](const FVector& Local) { return Floor + R.RotateVector(Local); };
			const float Cush = 8.0f;

			// pedestal / base
			const float BaseH = FMath::Max(Height - 2.0f * Cush, 2.0f);
			Box(SecSuperstructure, At(FVector(0.0f, 0.0f, BaseH * 0.5f)), FVector(HalfX * 0.9f, HalfY * 0.9f, BaseH * 0.5f), R);
			// cushion
			Box(SecUpholstery, At(FVector(0.0f, 0.0f, Height - Cush)), FVector(HalfX, HalfY, Cush), R);
			Box(SecStitching, At(FVector(HalfX - 1.5f, 0.0f, Height + 0.4f)), FVector(0.7f, HalfY - 2.0f, 0.7f), R);
			Box(SecStitching, At(FVector(0.0f, HalfY - 1.5f, Height + 0.4f)), FVector(HalfX - 2.0f, 0.7f, 0.7f), R);
			Box(SecStitching, At(FVector(0.0f, -HalfY + 1.5f, Height + 0.4f)), FVector(HalfX - 2.0f, 0.7f, 0.7f), R);

			if (Style == 2)
			{
				// leaning bolster: tall padded backrest, no back panel
				Box(SecUpholstery, At(FVector(-HalfX + 6.0f, 0.0f, Height + 22.0f)), FVector(6.0f, HalfY, 14.0f), R);
				Box(SecStitching, At(FVector(-HalfX + 12.4f, 0.0f, Height + 22.0f)), FVector(0.7f, HalfY - 2.0f, 0.7f), R);
				return;
			}
			if (Style == 1)
			{
				// bucket bolsters
				for (const float Sd : {1.0f, -1.0f})
				{
					Box(SecUpholstery, At(FVector(0.0f, Sd * (HalfY - 4.0f), Height + 6.0f)), FVector(HalfX, 4.0f, 7.0f), R);
					Box(SecStitching, At(FVector(0.0f, Sd * (HalfY - 4.0f), Height + 13.4f)), FVector(HalfX - 2.0f, 0.7f, 0.7f), R);
				}
			}
			if (bBack)
			{
				const float BackH = Style == 1 ? 32.0f : 28.0f;
				Box(SecUpholstery, At(FVector(-HalfX + 5.0f, 0.0f, Height + BackH)), FVector(5.0f, HalfY, BackH), R);
				Box(SecStitching, At(FVector(-HalfX + 5.0f, 0.0f, Height + 2.0f * BackH + 0.4f)), FVector(4.0f, HalfY - 2.0f, 0.7f), R);
				Box(SecStitching, At(FVector(-HalfX + 10.4f, 0.0f, Height + BackH)), FVector(0.7f, HalfY - 2.0f, 0.7f), R);
				if (Style == 1)
				{
					// pleats
					for (int32 k = 1; k <= 3; ++k)
					{
						const float Y = -HalfY + k * (2.0f * HalfY / 4.0f);
						Box(SecStitching, At(FVector(-HalfX + 10.4f, Y, Height + BackH)), FVector(0.7f, 0.7f, BackH - 4.0f), R);
					}
				}
			}
		}

		/** Helm dash with steering wheel, throttle box and gauges. DashFront = front face center at dash top. */
		void Helm(const FVector& DashBase, float HalfW, float DashHeight)
		{
			Box(SecSuperstructure, DashBase + FVector(0.0f, 0.0f, DashHeight * 0.5f), FVector(16.0f, HalfW, DashHeight * 0.5f));
			// dark dash panel, angled toward the driver
			const FVector PanelC = DashBase + FVector(-12.0f, 0.0f, DashHeight + 4.0f);
			Box(SecGlass, PanelC, FVector(10.0f, HalfW * 0.9f, 1.0f), FRotator(-30.0f, 0.0f, 0.0f));
			// gauges
			const int32 NG = HalfW > 30.0f ? 4 : 2;
			for (int32 g = 0; g < NG; ++g)
			{
				const float Y = -HalfW * 0.7f + (NG == 1 ? 0.0f : g * (HalfW * 1.4f / (NG - 1)));
				const FVector C = PanelC + FVector(-1.0f, Y, 1.5f);
				Cylinder(SecMetal, C, C + FVector(-1.0f, 0.0f, 1.8f), 5.0f, 12, true);
			}
			SteeringWheel(DashBase + FVector(-22.0f, 0.0f, DashHeight + 2.0f));
			// binnacle throttle on the right of the wheel
			const FVector Tb = DashBase + FVector(-8.0f, FMath::Min(HalfW * 0.75f, 30.0f), DashHeight);
			Box(SecEngine, Tb + FVector(0.0f, 0.0f, 4.0f), FVector(7.0f, 5.0f, 4.0f));
			const int32 Levers = FMath::Clamp(P.EngineCount, 1, 4);
			for (int32 k = 0; k < Levers; ++k)
			{
				const float Y = (k - (Levers - 1) * 0.5f) * 3.0f;
				Cylinder(SecMetal, Tb + FVector(0.0f, Y, 8.0f), Tb + FVector(-4.0f, Y, 22.0f), 0.9f, 6, true);
				Box(SecUpholstery, Tb + FVector(-4.5f, Y, 23.0f), FVector(1.5f, 1.3f, 1.5f));
			}
		}

		void SteeringWheel(const FVector& Mount)
		{
			// wheel tilted ~30 degrees back, facing the driver (aft and up)
			const FVector Axis = FVector(-0.85, 0.0, 0.5).GetSafeNormal();
			float R = 19.0f, RimR = 1.6f;
			int32 Spokes = 5;
			int32 RimSec = SecMetal;
			switch (P.WheelStyle)
			{
			case 1: R = 17.0f; RimR = 2.3f; Spokes = 3; RimSec = SecWheelRim; break;
			case 2: R = 20.0f; RimR = 2.0f; Spokes = 6; RimSec = SecWheelRim; break;
			case 3: R = 15.0f; RimR = 2.5f; Spokes = 3; RimSec = SecWheelRim; break;
			default: break;
			}
			const FVector Hub = Mount + Axis * 6.0f;
			Cylinder(SecMetal, Mount - Axis * 4.0f, Hub, 2.2f, 8, true); // column
			Cylinder(SecEngine, Hub, Hub + Axis * 3.0f, 4.5f, 12, true);  // hub cap
			Torus(RimSec, Hub + Axis * 2.0f, Axis, R, RimR, 32, 8);
			const FVector Ref(0.0, 0.0, 1.0);
			const FVector U = FVector::CrossProduct(Axis, Ref).GetSafeNormal();
			const FVector V = FVector::CrossProduct(Axis, U).GetSafeNormal();
			for (int32 k = 0; k < Spokes; ++k)
			{
				const float A = 2.0f * PI * k / Spokes + HALF_PI;
				const FVector Dir = U * FMath::Cos(A) + V * FMath::Sin(A);
				Cylinder(P.WheelStyle == 0 || P.WheelStyle == 2 ? SecMetal : SecWheelRim, Hub + Axis * 1.5f, Hub + Axis * 2.0f + Dir * (R - RimR), RimR * 0.45f, 6, false);
			}
			if (P.WheelStyle == 0)
			{
				// stainless power knob
				const FVector Knob = Hub + Axis * 2.0f + U * R;
				Cylinder(SecUpholstery, Knob, Knob + Axis * 7.0f, 1.6f, 8, true);
			}
		}

		void BowRail(float FromT)
		{
			const float RailH = 55.0f;
			TArray<FVector> TopL, TopR;
			const int32 Posts = 5;
			for (int32 k = 0; k < Posts; ++k)
			{
				const float T = FMath::Lerp(FromT, 0.985f, (float)k / (Posts - 1));
				for (const float Side : {1.0f, -1.0f})
				{
					const FVector Base(X(T), Side * FMath::Max(GunwaleY(T) + 4.0f, 0.0f), SheerZ(T));
					const FVector Top = Base + FVector(0.0f, 0.0f, RailH);
					Cylinder(SecMetal, Base, Top, 1.2f, 6, true);
					(Side > 0.0f ? TopR : TopL).Add(Top);
				}
			}
			for (int32 k = 0; k + 1 < Posts; ++k)
			{
				Cylinder(SecMetal, TopR[k], TopR[k + 1], 1.3f, 6, false);
				Cylinder(SecMetal, TopL[k], TopL[k + 1], 1.3f, 6, false);
			}
			Cylinder(SecMetal, TopL[Posts - 1], TopR[Posts - 1], 1.3f, 6, false);
		}

		void Cleats()
		{
			for (const float T : {0.04f, 0.5f, 0.93f})
			{
				for (const float Side : {1.0f, -1.0f})
				{
					const FVector C(X(T), Side * (GunwaleY(T) + HB(T)) * 0.5f, SheerZ(T) + 2.0f);
					Box(SecMetal, C, FVector(9.0f, 1.5f, 1.5f));
				}
			}
		}

		void OpenCockpitSeating()
		{
			const float Hh = HelmT();
			const float HeadFloor = Sole(Hh);
			// helm and passenger seats
			for (const float Side : {1.0f, -1.0f})
			{
				const float Y = HB(Hh - 0.08f) * 0.45f * Side;
				Seat(FVector(X(Hh - 0.08f), Y, Sole(Hh - 0.08f)), 24.0f, 24.0f, 45.0f, true);
			}
			// rear bench across the transom
			const float Tb = P.CockpitStart + 0.07f;
			Seat(FVector(X(Tb), 0.0f, Sole(Tb)), 24.0f, GunwaleY(Tb) * 0.95f, 42.0f, true, 0.0f, 0);
			// sun pad over the engine (sterndrive/inboard)
			if (P.Drive != EDriveVisual::Outboard)
			{
				const float Ts = 0.035f;
				Box(SecUpholstery, FVector(X(Ts), 0.0f, SheerZ(Ts) + 6.0f), FVector(L * 0.03f, GunwaleY(Ts) * 0.9f, 6.0f));
			}
			(void)HeadFloor;
		}

		// ------------------------------------------------------------ styles

		void BuildOpenBow()
		{
			const float Wt = FMath::Clamp(P.CockpitEnd - 0.25f, 0.35f, 0.66f);
			const float Hh = HelmT();
			Windshield(Wt, 27.0f, 32.0f, 0.95f, SheerZ(Wt));
			const float Side = HelmSide();
			Helm(FVector(X(Hh), HB(Hh) * Side, Sole(Hh)), FMath::Min(HB(Hh) * 0.35f, 40.0f), SheerZ(Hh) - Sole(Hh) + 10.0f);
			// passenger console
			Box(SecSuperstructure, FVector(X(Hh), -HB(Hh) * Side, Sole(Hh) + (SheerZ(Hh) - Sole(Hh) + 5.0f) * 0.5f), FVector(16.0f, FMath::Min(HB(Hh) * 0.3f, 35.0f), (SheerZ(Hh) - Sole(Hh) + 5.0f) * 0.5f));
			OpenCockpitSeating();
			// bow lounge (bowrider only: cockpit runs forward of the windshield)
			if (P.CockpitEnd > Wt + 0.12f)
			{
				const float Tb = (Wt + P.CockpitEnd) * 0.5f;
				for (const float S2 : {1.0f, -1.0f})
				{
					Seat(FVector(X(Tb), S2 * GunwaleY(Tb) * 0.6f, Sole(Tb)), L * 0.05f, GunwaleY(Tb) * 0.35f, 40.0f, false, 0.0f, 0);
				}
				BowRail(Wt + 0.1f);
			}
			Cleats();
		}

		void BuildOffshore()
		{
			// wrap-around low windshield / canopy over a small cockpit
			const float Wt = P.CockpitEnd;
			FVector Base(X(Wt) - 10.0f, 0.0f, SheerZ(Wt));
			Frustum(SecGlass, Base, L * 0.035f, HB(Wt) * 0.8f, L * 0.02f, HB(Wt) * 0.55f, 32.0f, -L * 0.03f);
			// bolster seats side by side
			const float Tc = (P.CockpitStart + P.CockpitEnd) * 0.5f;
			for (const float Side : {1.0f, -1.0f})
			{
				Seat(FVector(X(Tc), Side * GunwaleY(Tc) * 0.45f, Sole(Tc)), 20.0f, 20.0f, 40.0f, true, 0.0f, 1);
			}
			Helm(FVector(X(Wt) - 30.0f, 0.0f, Sole(Wt - 0.02f)), FMath::Min(GunwaleY(Wt) * 0.8f, 50.0f), SheerZ(Wt) - Sole(Wt - 0.02f) + 5.0f);
			// long engine hatch with vents
			const float H0 = 0.04f, H1 = P.CockpitStart - 0.02f;
			const float Mid = (H0 + H1) * 0.5f;
			Frustum(SecTopsides, FVector(X(Mid), 0.0f, SheerZ(Mid)), (H1 - H0) * L * 0.5f, GunwaleY(Mid), (H1 - H0) * L * 0.45f, GunwaleY(Mid) * 0.8f, 14.0f, 0.0f);
			for (int32 v = 0; v < 4; ++v)
			{
				const float Tv = FMath::Lerp(H0 + 0.03f, H1 - 0.03f, v / 3.0f);
				for (const float Side : {1.0f, -1.0f})
				{
					Box(SecGlass, FVector(X(Tv), Side * GunwaleY(Tv) * 0.5f, SheerZ(Tv) + 14.5f), FVector(L * 0.012f, GunwaleY(Tv) * 0.15f, 0.8f));
				}
			}
			Cleats();
		}

		void BuildCenterConsole()
		{
			const float Tc = HelmT() + 0.03f;
			const float Floor = Sole(Tc);
			const float ConsoleH = SheerZ(Tc) - Floor + 55.0f;
			const float HX = L * 0.055f, HY = FMath::Min(GunwaleY(Tc) * 0.4f, 55.0f);
			Frustum(SecSuperstructure, FVector(X(Tc), 0.0f, Floor), HX, HY, HX * 0.8f, HY * 0.9f, ConsoleH, -HX * 0.15f);
			// helm panel on the aft face
			const FVector PanelC(X(Tc) - HX * 0.95f, 0.0f, Floor + ConsoleH - 18.0f);
			Box(SecGlass, PanelC, FVector(1.0f, HY * 0.8f, 14.0f), FRotator(-15.0f, 0.0f, 0.0f));
			SteeringWheel(FVector(X(Tc) - HX - 2.0f, 0.0f, Floor + ConsoleH - 30.0f));
			Box(SecEngine, FVector(X(Tc) - HX, HY * 0.7f, Floor + ConsoleH - 25.0f), FVector(6.0f, 5.0f, 4.0f));
			for (int32 k = 0; k < FMath::Clamp(P.EngineCount, 1, 4); ++k)
			{
				const FVector Tb(X(Tc) - HX - 2.0f, HY * 0.7f + (k - (P.EngineCount - 1) * 0.5f) * 3.0f, Floor + ConsoleH - 21.0f);
				Cylinder(SecMetal, Tb, Tb + FVector(-4.0f, 0.0f, 12.0f), 0.9f, 6, true);
			}
			// console windshield
			const FVector WsBase(X(Tc) + HX * 0.3f, 0.0f, Floor + ConsoleH);
			Box(SecGlass, WsBase + FVector(-8.0f, 0.0f, 14.0f), FVector(1.2f, HY * 0.95f, 15.0f), FRotator(40.0f, 0.0f, 0.0f));
			// T-top: four poles and a hard top
			const float TopZ = Floor + 215.0f;
			const float PX0 = X(Tc) - HX * 1.7f, PX1 = X(Tc) + HX * 0.6f;
			const float PY = HY * 1.05f;
			for (const float Px : {PX0, PX1})
			{
				for (const float Side : {1.0f, -1.0f})
				{
					Cylinder(SecMetal, FVector(Px, Side * PY, Floor), FVector(Px, Side * PY, TopZ), 2.5f, 8, true);
				}
			}
			Frustum(SecSuperstructure, FVector((PX0 + PX1) * 0.5f, 0.0f, TopZ), (PX1 - PX0) * 0.75f, PY * 1.6f, (PX1 - PX0) * 0.7f, PY * 1.5f, 7.0f, 0.0f);
			// leaning post and cooler seat
			Seat(FVector(X(Tc) - HX * 2.4f, 0.0f, Floor), 22.0f, HY * 0.9f, 60.0f, true, 0.0f, 2);
			Seat(FVector(X(Tc) + HX * 1.6f, 0.0f, Floor), 22.0f, HY * 0.8f, 42.0f, false, 0.0f, 0);
			// bow seating and rear fold-down bench
			const float Tbow = FMath::Min(P.CockpitEnd - 0.08f, 0.82f);
			Seat(FVector(X(Tbow), 0.0f, Sole(Tbow)), L * 0.03f, GunwaleY(Tbow) * 0.7f, 40.0f, false, 0.0f, 0);
			const float Trear = P.CockpitStart + 0.06f;
			Seat(FVector(X(Trear), 0.0f, Sole(Trear)), 18.0f, GunwaleY(Trear) * 0.8f, 40.0f, true, 0.0f, 0);
			// rod holders on the T-top's aft edge
			for (int32 r = 0; r < 5; ++r)
			{
				const float Y = FMath::Lerp(-PY * 1.4f, PY * 1.4f, r / 4.0f);
				Cylinder(SecMetal, FVector(PX0 - 4.0f, Y, TopZ), FVector(PX0 - 12.0f, Y, TopZ + 20.0f), 2.0f, 6, true);
			}
			BowRail(0.78f);
			Cleats();
		}

		void Cabin(float T0, float T1, float Height, float WidthFrac, bool bWindows)
		{
			const float Mid = (T0 + T1) * 0.5f;
			const float HalfLen = (T1 - T0) * L * 0.5f;
			const float HY = GunwaleY(Mid) * WidthFrac;
			const float Base = SheerZ(T0);
			Frustum(SecSuperstructure, FVector(X(Mid), 0.0f, Base), HalfLen, HY, HalfLen * 0.92f, HY * 0.88f, Height, -HalfLen * 0.04f);
			if (bWindows)
			{
				for (const float Side : {1.0f, -1.0f})
				{
					Box(SecGlass, FVector(X(Mid), Side * (HY * 0.94f + 0.6f), Base + Height * 0.55f), FVector(HalfLen * 0.7f, 1.2f, Height * 0.16f));
				}
			}
		}

		void BuildDayCruiser()
		{
			const float C0 = P.CockpitEnd, C1 = 0.84f;
			Cabin(C0, C1, 58.0f, 0.85f, true);
			// hatch
			Box(SecGlass, FVector(X((C0 + C1) * 0.5f + 0.04f), 0.0f, SheerZ(C0) + 58.5f), FVector(L * 0.03f, GunwaleY(C1) * 0.4f, 1.0f));
			Windshield(C0 + 0.01f, 22.0f, 38.0f, 0.82f, SheerZ(C0) + 52.0f);
			const float Hh = HelmT();
			Helm(FVector(X(C0) - 20.0f, GunwaleY(C0) * 0.45f, Sole(C0 - 0.03f)), 32.0f, SheerZ(C0) - Sole(C0 - 0.03f) + 12.0f);
			OpenCockpitSeating();
			BowRail(C1 - 0.04f);
			Cleats();
			(void)Hh;
		}

		void BuildSportCruiser()
		{
			const float C0 = P.CockpitEnd, C1 = 0.86f;
			Cabin(C0, C1, 48.0f, 0.9f, true);
			// wrap windscreen
			Windshield(C0 + 0.01f, 28.0f, 45.0f, 0.9f, SheerZ(C0) + 40.0f);
			// hardtop over the helm with glass side panels
			const float Tt0 = FMath::Max(P.CockpitStart + 0.15f, C0 - 0.22f);
			const float TopZ = Sole(C0 - 0.05f) + 205.0f;
			const float HX = (C0 - Tt0) * L * 0.5f;
			const float HY = GunwaleY(C0) * 0.95f;
			Frustum(SecSuperstructure, FVector(X((Tt0 + C0) * 0.5f), 0.0f, TopZ), HX, HY, HX * 0.95f, HY * 0.9f, 8.0f, 0.0f);
			for (const float Side : {1.0f, -1.0f})
			{
				Box(SecGlass, FVector(X(C0) - 10.0f, Side * HY * 0.97f, (SheerZ(C0) + TopZ) * 0.5f), FVector(10.0f, 1.0f, (TopZ - SheerZ(C0)) * 0.5f));
				Cylinder(SecMetal, FVector(X(Tt0), Side * HY * 0.95f, SheerZ(Tt0)), FVector(X(Tt0), Side * HY * 0.95f, TopZ), 3.0f, 8, true);
			}
			Helm(FVector(X(C0) - 25.0f, GunwaleY(C0) * 0.45f, Sole(C0 - 0.03f)), 35.0f, SheerZ(C0) - Sole(C0 - 0.03f) + 12.0f);
			OpenCockpitSeating();
			// L-shaped lounge
			const float Tl = (P.CockpitStart + C0) * 0.5f - 0.05f;
			Seat(FVector(X(Tl), -GunwaleY(Tl) * 0.65f, Sole(Tl)), L * 0.05f, GunwaleY(Tl) * 0.3f, 40.0f, true, 90.0f, 0);
			BowRail(C1 - 0.06f);
			Cleats();
		}

		void BuildCabinCruiser()
		{
			const float D0 = P.CockpitEnd, D1 = 0.74f;
			const float HouseH = 150.0f;
			Cabin(D0, D1, HouseH, 0.9f, true);
			// big saloon windows: second glass band
			const float Mid = (D0 + D1) * 0.5f;
			const float HY = GunwaleY(Mid) * 0.9f;
			for (const float Side : {1.0f, -1.0f})
			{
				Box(SecGlass, FVector(X(Mid) + 10.0f, Side * (HY * 0.93f + 0.6f), SheerZ(D0) + HouseH * 0.72f), FVector((D1 - D0) * L * 0.38f, 1.2f, HouseH * 0.14f));
			}
			// raked front windscreen
			Windshield(D1 - 0.01f, 32.0f, -35.0f, 0.75f, SheerZ(D1) + HouseH * 0.5f);
			// aft saloon door
			Box(SecGlass, FVector(X(D0) - 1.0f, 0.0f, SheerZ(D0) + 95.0f), FVector(1.0f, HY * 0.4f, 90.0f));
			// foredeck trunk + hatch
			Cabin(D1, 0.88f, 30.0f, 0.75f, true);
			BowRail(0.7f);
			// aft deck bench
			const float Tb = P.CockpitStart + 0.07f;
			Seat(FVector(X(Tb), 0.0f, Sole(Tb)), 22.0f, GunwaleY(Tb) * 0.85f, 42.0f, true, 0.0f, 0);
			// lower helm inside the saloon, starboard forward
			const float Th = D1 - 0.08f;
			Helm(FVector(X(Th), GunwaleY(Th) * 0.5f, SheerZ(D0) + 5.0f), 30.0f, 85.0f);
			Seat(FVector(X(Th) - 55.0f, GunwaleY(Th) * 0.5f, SheerZ(D0) + 5.0f), 24.0f, 24.0f, 45.0f, true);
			// swim platform
			Box(SecDeck, FVector(-L * 0.5f - 35.0f, 0.0f, -H * 0.5f + H * 0.25f), FVector(35.0f, HB(0.0f) * 0.95f, 4.0f));

			if (P.bFlybridge)
			{
				const float F0 = D0 + 0.02f, F1 = D1 - 0.12f;
				const float FMid = (F0 + F1) * 0.5f;
				const float RoofZ = SheerZ(D0) + HouseH;
				const float FHX = (F1 - F0) * L * 0.5f, FHY = GunwaleY(FMid) * 0.8f;
				Frustum(SecSuperstructure, FVector(X(FMid), 0.0f, RoofZ), FHX, FHY, FHX, FHY, 40.0f, 0.0f);
				// flybridge helm, seats, windscreen, rail
				Helm(FVector(X(F1) - 40.0f, 0.0f, RoofZ + 40.0f), 35.0f, 75.0f);
				Seat(FVector(X(F1) - 95.0f, -FHY * 0.4f, RoofZ + 40.0f), 24.0f, FHY * 0.45f, 45.0f, true);
				Seat(FVector(X(F1) - 95.0f, FHY * 0.4f, RoofZ + 40.0f), 24.0f, FHY * 0.35f, 45.0f, true);
				Seat(FVector(X(F0) + 40.0f, 0.0f, RoofZ + 40.0f), 22.0f, FHY * 0.85f, 42.0f, true);
				Box(SecGlass, FVector(X(F1) - 5.0f, 0.0f, RoofZ + 40.0f + 28.0f), FVector(1.2f, FHY * 0.9f, 22.0f), FRotator(35.0f, 0.0f, 0.0f));
				for (const float Side : {1.0f, -1.0f})
				{
					Cylinder(SecMetal, FVector(X(F0), Side * FHY, RoofZ + 95.0f), FVector(X(F1) - 20.0f, Side * FHY, RoofZ + 95.0f), 1.5f, 6, true);
					for (int32 k = 0; k < 4; ++k)
					{
						const float Xp = FMath::Lerp(X(F0), X(F1) - 20.0f, k / 3.0f);
						Cylinder(SecMetal, FVector(Xp, Side * FHY, RoofZ + 40.0f), FVector(Xp, Side * FHY, RoofZ + 95.0f), 1.2f, 6, true);
					}
				}
				// radar arch and dome
				const FVector Arch(X(F0) + 20.0f, 0.0f, RoofZ + 40.0f);
				Frustum(SecSuperstructure, Arch, 12.0f, FHY * 0.9f, 8.0f, FHY * 0.6f, 120.0f, -15.0f);
				Cylinder(SecSuperstructure, Arch + FVector(-15.0f, 0.0f, 120.0f), Arch + FVector(-15.0f, 0.0f, 145.0f), 30.0f, 16, true);
			}
			Cleats();
		}

		void BuildRIB()
		{
			// tubes follow the sheer from the transom around the bow
			const float R = FMath::Clamp(B * 0.09f, 18.0f, 28.0f);
			for (const float Side : {1.0f, -1.0f})
			{
				for (int32 i = 0; i + 1 < NS; ++i)
				{
					const FHullProfile A = Profile(StationT(i));
					const FHullProfile Bp = Profile(StationT(i + 1));
					const FVector Pa(A.Sheer.X - (i == 0 ? R * 1.5f : 0.0f), Side * (A.HalfBeam + R * 0.3f), A.SheerZ - R * 0.2f);
					const FVector Pb(Bp.Sheer.X, Side * (Bp.HalfBeam + R * 0.3f), Bp.SheerZ - R * 0.2f);
					Cylinder(SecTubes, Pa, Pb, R, 14, i == 0);
					// rubbing strake
					if (i % 2 == 0)
					{
						Cylinder(SecAccent, Pa + FVector(0.0f, Side * R * 0.9f, -R * 0.3f), Pb + FVector(0.0f, Side * R * 0.9f, -R * 0.3f), R * 0.15f, 6, false);
					}
				}
			}
			// grab lines along the top of the tubes
			for (const float Side : {1.0f, -1.0f})
			{
				for (int32 i = 4; i + 4 < NS; i += 4)
				{
					const FHullProfile A = Profile(StationT(i));
					const FHullProfile Bp = Profile(StationT(i + 4));
					Cylinder(SecMetal, FVector(A.Sheer.X, Side * (A.HalfBeam + R * 0.3f), A.SheerZ + R * 0.85f), FVector(Bp.Sheer.X, Side * (Bp.HalfBeam + R * 0.3f), Bp.SheerZ + R * 0.85f), 0.8f, 4, false);
				}
			}
			const float Tc = HelmT();
			const float Floor = Sole(Tc);
			const float HX = L * 0.06f, HY = GunwaleY(Tc) * 0.4f;
			const float ConsoleH = SheerZ(Tc) - Floor + 45.0f;
			Frustum(SecSuperstructure, FVector(X(Tc), 0.0f, Floor), HX, HY, HX * 0.8f, HY * 0.9f, ConsoleH, -HX * 0.15f);
			SteeringWheel(FVector(X(Tc) - HX - 2.0f, 0.0f, Floor + ConsoleH - 25.0f));
			Box(SecGlass, FVector(X(Tc), 0.0f, Floor + ConsoleH + 14.0f), FVector(1.2f, HY, 15.0f), FRotator(40.0f, 0.0f, 0.0f));
			// jockey seat (straddle) and bow cushion
			Seat(FVector(X(Tc) - HX * 2.6f, 0.0f, Floor), HX * 0.9f, 18.0f, 62.0f, true, 0.0f, 1);
			const float Tb = 0.75f;
			Box(SecUpholstery, FVector(X(Tb), 0.0f, Sole(Tb) + 25.0f), FVector(L * 0.06f, GunwaleY(Tb) * 0.7f, 25.0f));
			// A-frame / radar arch at the stern
			const float Ta = 0.06f;
			for (const float Side : {1.0f, -1.0f})
			{
				Cylinder(SecMetal, FVector(X(Ta), Side * GunwaleY(Ta) * 0.8f, Sole(Ta)), FVector(X(Ta) - 10.0f, Side * GunwaleY(Ta) * 0.6f, Sole(Ta) + 190.0f), 3.0f, 8, true);
			}
			Cylinder(SecMetal, FVector(X(Ta) - 10.0f, -GunwaleY(Ta) * 0.6f, Sole(Ta) + 190.0f), FVector(X(Ta) - 10.0f, GunwaleY(Ta) * 0.6f, Sole(Ta) + 190.0f), 3.0f, 8, true);
			// navigation light pole
			Cylinder(SecMetal, FVector(X(Ta) - 10.0f, 0.0f, Sole(Ta) + 190.0f), FVector(X(Ta) - 10.0f, 0.0f, Sole(Ta) + 240.0f), 1.0f, 6, true);
		}

		// ------------------------------------------------------------ drives

		void Propeller(const FVector& Hub, float Radius, int32 Blades, float TwistSign)
		{
			Cylinder(SecMetal, Hub + FVector(6.0f, 0.0f, 0.0f), Hub - FVector(8.0f, 0.0f, 0.0f), Radius * 0.2f, 10, true);
			// blade angle from pitch: tan(angle) = pitch / (pi * 0.7 D)
			const float PitchCm = P.PropPitchIn * 2.54f;
			const float BladeAngle = FMath::RadiansToDegrees(FMath::Atan(PitchCm / (PI * 0.7f * 2.0f * Radius))) * TwistSign;
			const int32 N = FMath::Clamp(Blades, 2, 6);
			for (int32 k = 0; k < N; ++k)
			{
				const FRotator Roll(0.0f, 0.0f, 360.0f * k / N);
				const FRotator Twist(0.0f, BladeAngle, 0.0f);
				FVector Cs[8];
				for (int32 c = 0; c < 8; ++c)
				{
					// blade: thin in its local X, chord along Y, span along Z
					const FVector Local((c & 1) ? 0.6f : -0.6f, (c & 2) ? Radius * 0.28f : -Radius * 0.28f, (c & 4) ? Radius : Radius * 0.15f);
					const FVector Chord = Twist.RotateVector(FVector(Local.X, Local.Y, 0.0f)) + FVector(0.0f, 0.0f, Local.Z);
					Cs[c] = Hub + Roll.RotateVector(Chord);
				}
				Hexa(SecMetal, Cs);
			}
		}

		/** Visible decals on a cowling side. SecBottom/top half widths describe the cowling's taper. */
		void Stickers(const FVector& Base, float HalfX, float BotHY, float TopHY, float Height)
		{
			auto SideBox = [&](float F, float HX, float HZ, float XOff)
			{
				const float Y = FMath::Lerp(BotHY, TopHY, F) + 0.6f;
				for (const float Side : {1.0f, -1.0f})
				{
					Box(SecSticker, Base + FVector(XOff, Side * Y, Height * F), FVector(HX, 0.7f, HZ));
				}
			};
			switch (P.StickerStyle)
			{
			case 1: SideBox(0.55f, HalfX * 0.85f, Height * 0.05f, 0.0f); break;
			case 2: SideBox(0.45f, HalfX * 0.75f, Height * 0.18f, 0.0f); break;
			case 3: SideBox(0.35f, HalfX * 0.9f, Height * 0.012f + 0.5f, 0.0f); SideBox(0.42f, HalfX * 0.9f, Height * 0.012f + 0.5f, 0.0f); break;
			default: return;
			}
			// brand badge block near the top rear
			SideBox(0.78f, HalfX * 0.22f, Height * 0.05f, -HalfX * 0.45f);
		}

		void BuildOutboards()
		{
			const int32 N = FMath::Clamp(P.EngineCount, 1, 4);
			const float S0 = FMath::Clamp(FMath::Pow(P.HPPerEngine / 300.0f, 0.33f), 0.75f, 1.4f);
			const float Spacing = FMath::Min(80.0f * S0, B * 0.8f / N);
			const float Xt = X(0.0f);
			const float TopZ = SheerZ(0.0f);
			const float KeelT = KeelZ(0.0f);
			const float Lift = P.JackPlateCm;
			const float Setback = 12.0f + P.JackPlateCm * 0.8f;
			// SecEngine bracket / jack plate across the transom
			Box(SecMetal, FVector(Xt - Setback * 0.5f, 0.0f, TopZ - 25.0f), FVector(Setback * 0.5f, (N - 1) * Spacing * 0.5f + 16.0f, 18.0f + Lift * 0.3f));
			for (int32 e = 0; e < N; ++e)
			{
				const float Y = (e - (N - 1) * 0.5f) * Spacing;
				const FVector O(Xt - Setback - 28.0f * S0, Y, TopZ + Lift);
				float BotHX = 36.0f * S0, BotHY = 24.0f * S0, TopHX = 34.0f * S0, TopHY = 22.0f * S0, Ht = 72.0f * S0, Shift = 0.0f;
				switch (P.CowlingStyle)
				{
				case 1: TopHX = 26.0f * S0; TopHY = 16.0f * S0; Ht = 70.0f * S0; Shift = -6.0f * S0; break;
				case 2: BotHX = 33.0f * S0; BotHY = 23.0f * S0; TopHX = 30.0f * S0; TopHY = 19.0f * S0; Ht = 88.0f * S0; Shift = -9.0f * S0; break;
				case 3: BotHX = 40.0f * S0; BotHY = 22.0f * S0; TopHX = 28.0f * S0; TopHY = 13.0f * S0; Ht = 55.0f * S0; Shift = -12.0f * S0; break;
				default: break;
				}
				// lower cowl (chaps), upper cowling and cap
				Box(SecEngine, O + FVector(0.0f, 0.0f, -6.0f * S0), FVector(BotHX * 0.88f, BotHY * 0.9f, 12.0f * S0));
				Frustum(SecEngine, O + FVector(0.0f, 0.0f, 4.0f * S0), BotHX, BotHY, TopHX, TopHY, Ht, Shift);
				if (P.CowlingStyle == 2 || P.CowlingStyle == 3)
				{
					// air intake scoop
					Box(SecGlass, O + FVector(Shift - TopHX * 0.5f, 0.0f, 4.0f * S0 + Ht * 0.92f), FVector(TopHX * 0.35f, TopHY * 0.7f, 2.0f * S0));
				}
				Stickers(O + FVector(0.0f, 0.0f, 4.0f * S0), BotHX, BotHY, TopHY, Ht);
				// midsection down to the anti-ventilation plate
				const float LowerBottom = KeelT - 22.0f + Lift; // shaft length fixed: lifting the engine lifts the prop
				const float PlateZ = LowerBottom + 30.0f * S0;
				const float MidTop = O.Z - 18.0f * S0;
				Box(SecEngine, FVector(O.X + 6.0f * S0, Y, (MidTop + PlateZ) * 0.5f), FVector(14.0f * S0, 10.0f * S0, (MidTop - PlateZ) * 0.5f));
				Box(SecEngine, FVector(O.X - 2.0f * S0, Y, PlateZ), FVector(26.0f * S0, 15.0f * S0, 1.2f));
				// gearcase torpedo and skeg
				const float PropZ = PlateZ - 14.0f * S0;
				Cylinder(SecEngine, FVector(O.X + 18.0f * S0, Y, PropZ), FVector(O.X - 12.0f * S0, Y, PropZ), 7.0f * S0, 12, true);
				Box(SecEngine, FVector(O.X + 6.0f * S0, Y, (PlateZ + PropZ) * 0.5f), FVector(10.0f * S0, 5.0f * S0, (PlateZ - PropZ) * 0.5f));
				Box(SecEngine, FVector(O.X - 4.0f * S0, Y, PropZ - 14.0f * S0), FVector(9.0f * S0, 1.5f, 8.0f * S0));
				// power steering cylinder / tilt tube
				Cylinder(SecMetal, FVector(Xt - Setback, Y - 15.0f * S0, TopZ - 8.0f + Lift), FVector(Xt - Setback, Y + 15.0f * S0, TopZ - 8.0f + Lift), 2.5f, 8, true);
				const float Rp = P.PropDiameterCm * 0.5f;
				const float Twist = (N > 1 && e < N / 2) ? -1.0f : 1.0f; // counter-rotation on port engines
				Propeller(FVector(O.X - 18.0f * S0, Y, PropZ), Rp, P.PropBlades, Twist);
				if (P.bDuoProp)
				{
					Propeller(FVector(O.X - 26.0f * S0, Y, PropZ), Rp * 0.94f, P.PropBlades - 1, -Twist);
				}
			}
		}

		void EngineHatch()
		{
			const float T0 = 0.0f, T1 = FMath::Max(P.CockpitStart + 0.06f, 0.08f);
			const float Mid = (T0 + T1) * 0.5f;
			Box(SecUpholstery, FVector(X(Mid), 0.0f, SheerZ(Mid) + 5.0f), FVector((T1 - T0) * L * 0.45f, GunwaleY(Mid) * 0.85f, 5.0f));
		}

		void BuildSterndrives()
		{
			const int32 N = FMath::Clamp(P.EngineCount, 1, 2);
			const float Xt = X(0.0f);
			const float GimbalZ = SheerZ(0.0f) - H * 0.55f;
			const float LegBottom = KeelZ(0.0f) - 30.0f;
			for (int32 e = 0; e < N; ++e)
			{
				const float Y = N == 1 ? 0.0f : (e == 0 ? -1.0f : 1.0f) * B * 0.2f;
				// gimbal housing and upper gear housing (brand colour with decals)
				Box(SecEngine, FVector(Xt - 12.0f, Y, GimbalZ), FVector(12.0f, 18.0f, 14.0f));
				const FVector UpperBase(Xt - 26.0f, Y, (GimbalZ + LegBottom) * 0.5f + 5.0f);
				Frustum(SecEngine, FVector(Xt - 30.0f, Y, LegBottom + 18.0f), 14.0f, 7.0f, 18.0f, 11.0f, GimbalZ - LegBottom - 4.0f, 4.0f);
				Stickers(FVector(Xt - 30.0f, Y, LegBottom + 18.0f), 14.0f, 7.0f, 11.0f, GimbalZ - LegBottom - 4.0f);
				// anti-ventilation plate, torpedo, skeg
				Box(SecEngine, FVector(Xt - 32.0f, Y, LegBottom + 18.0f), FVector(22.0f, 14.0f, 1.2f));
				Cylinder(SecEngine, FVector(Xt - 12.0f, Y, LegBottom + 4.0f), FVector(Xt - 48.0f, Y, LegBottom + 4.0f), 7.5f, 12, true);
				Box(SecEngine, FVector(Xt - 30.0f, Y, LegBottom - 10.0f), FVector(9.0f, 1.5f, 9.0f));
				const float Rp = P.PropDiameterCm * 0.5f;
				Propeller(FVector(Xt - 54.0f, Y, LegBottom + 4.0f), Rp, P.PropBlades, e == 0 && N > 1 ? -1.0f : 1.0f);
				if (P.bDuoProp)
				{
					Propeller(FVector(Xt - 62.0f, Y, LegBottom + 4.0f), Rp * 0.94f, P.PropBlades - 1, -1.0f);
				}
				(void)UpperBase;
			}
			EngineHatch();
		}

		void BuildInboards()
		{
			const int32 N = FMath::Clamp(P.EngineCount, 1, 2);
			for (int32 e = 0; e < N; ++e)
			{
				const float Y = N == 1 ? 0.0f : (e == 0 ? -1.0f : 1.0f) * B * 0.22f;
				const float Ts = 0.32f, Te = 0.06f;
				const FVector ShaftStart(X(Ts), Y, KeelZ(Ts) + H * 0.12f);
				const FVector ShaftEnd(X(Te), Y, KeelZ(Te) - 22.0f);
				Cylinder(SecMetal, ShaftStart, ShaftEnd, 3.0f, 8, true);
				// P-bracket strut
				Box(SecMetal, FVector(X(Te + 0.03f), Y, (KeelZ(Te + 0.03f) + ShaftEnd.Z) * 0.5f + 4.0f), FVector(4.0f, 1.5f, 14.0f), FRotator(-20.0f, 0.0f, 0.0f));
				const float Rp = P.PropDiameterCm * 0.5f;
				Propeller(ShaftEnd - FVector(6.0f, 0.0f, 0.0f), Rp, P.PropBlades, e == 0 && N > 1 ? -1.0f : 1.0f);
				// rudder
				Box(SecMetal, FVector(X(Te) - 35.0f, Y, ShaftEnd.Z - 4.0f), FVector(14.0f, 1.5f, 24.0f));
				Cylinder(SecMetal, FVector(X(Te) - 35.0f, Y, ShaftEnd.Z + 20.0f), FVector(X(Te) - 35.0f, Y, KeelZ(Te) + 10.0f), 2.0f, 6, true);
			}
			// underwater exhaust outlets on the transom
			for (int32 e = 0; e < N; ++e)
			{
				const float Y = N == 1 ? 0.0f : (e == 0 ? -1.0f : 1.0f) * B * 0.22f;
				Cylinder(SecMetal, FVector(X(0.0f), Y, KeelZ(0.0f) + H * 0.3f), FVector(X(0.0f) - 4.0f, Y, KeelZ(0.0f) + H * 0.3f), 7.0f, 12, true);
			}
			EngineHatch();
		}

		void BuildJet()
		{
			const float Z = KeelZ(0.0f) + 16.0f;
			const float Xt = X(0.0f);
			Cylinder(SecMetal, FVector(Xt + 5.0f, 0.0f, Z), FVector(Xt - 30.0f, 0.0f, Z), 16.0f, 16, true);
			Cylinder(SecMetal, FVector(Xt - 30.0f, 0.0f, Z), FVector(Xt - 48.0f, 0.0f, Z), 11.0f, 16, true); // steering nozzle
			Box(SecMetal, FVector(Xt - 50.0f, 0.0f, Z - 12.0f), FVector(4.0f, 14.0f, 12.0f));               // reverse bucket
			// intake grate under the hull
			Box(SecMetal, FVector(X(0.12f), 0.0f, KeelZ(0.12f) + 1.0f), FVector(L * 0.05f, 15.0f, 1.0f));
			EngineHatch();
		}

		void BuildDrives()
		{
			switch (P.Drive)
			{
			case EDriveVisual::Outboard:   BuildOutboards(); break;
			case EDriveVisual::Sterndrive: BuildSterndrives(); break;
			case EDriveVisual::Inboard:    BuildInboards(); break;
			case EDriveVisual::Jet:        BuildJet(); break;
			}
		}
	};
}

void BuildBoatGeometry(const FBoatVisualParams& Params, TArray<FBoatMeshSection>& OutSections)
{
	OutSections.Reset();
	OutSections.SetNum(BoatMeshSection::Num);
	FGeo Geo(Params, OutSections);
	Geo.Build();
}
