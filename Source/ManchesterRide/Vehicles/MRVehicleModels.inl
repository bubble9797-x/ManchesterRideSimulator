// Shapes and per-model bodywork for dirt bikes, light electric bikes and scooters. Included once by
// MRVehicleMeshBuilder.cpp, inside its anonymous namespace. Cm, +X forward, +Z up.

/** One slice across a lofted part: centre, half width and half height. */
struct FSlice { FVector C; float W, H; };

/** Smooth body through slices that lie across X. Square: 0 oval, 1 nearly a box. */
void Loft(FMRMeshSection& S, const TArray<FSlice>& Rows, float Square = 0.4f, int32 Sides = 16)
{
	const int32 Base = S.V.Num(), N = Rows.Num();
	const float Power = FMath::Lerp(1.f, 0.35f, Square);
	auto Curve = [Power](float V) { return FMath::Sign(V) * FMath::Pow(FMath::Abs(V), Power); };
	for (int32 r = 0; r < N; ++r)
	{
		const FSlice& A = Rows[FMath::Max(0, r - 1)]; const FSlice& Z = Rows[FMath::Min(N - 1, r + 1)];
		const float Run = FMath::Max(1.f, float(FMath::Abs(Z.C.X - A.C.X))), Way = Z.C.X >= A.C.X ? 1.f : -1.f;
		for (int32 k = 0; k <= Sides; ++k)
		{
			const float T = 2.f * PI * k / Sides, Cs = FMath::Cos(T), Sn = FMath::Sin(T);
			const FVector P = Rows[r].C + FVector(0, Curve(Cs) * Rows[r].W, Curve(Sn) * Rows[r].H);
			const float Grow = (FMath::Abs(Cs) * (Z.W - A.W) + FMath::Abs(Sn) * (Z.H - A.H) + Sn * float(Z.C.Z - A.C.Z)) / Run;
			VehicleAddV(S, P, FVector(-Grow * Way, Cs / FMath::Max(0.3f, Rows[r].W), Sn / FMath::Max(0.3f, Rows[r].H)).GetSafeNormal());
		}
	}
	for (int32 r = 0; r + 1 < N; ++r)
		for (int32 k = 0; k < Sides; ++k)
		{
			const int32 A = Base + r * (Sides + 1) + k, B = A + Sides + 1;
			VehicleQuad(S, A, B, B + 1, A + 1);
		}
	for (const int32 End : { 0, N - 1 })
	{
		const float Way = (Rows[N - 1].C.X >= Rows[0].C.X) == (End > 0) ? 1.f : -1.f;
		const int32 Mid = VehicleAddV(S, Rows[End].C, FVector(Way, 0, 0));
		const int32 Rim = S.V.Num();
		for (int32 k = 0; k <= Sides; ++k) { const FVector Copy = S.V[Base + End * (Sides + 1) + k]; VehicleAddV(S, Copy, FVector(Way, 0, 0)); }
		for (int32 k = 0; k < Sides; ++k) VehicleAddTri(S, Mid, Rim + k, Rim + k + 1);
	}
}

/** Side panel cut to an outline (X, Z), slightly domed. Y is its inner face, Side says which way is out. */
void SidePanel(FMRMeshSection& S, const TArray<FVector2D>& Outline, float Y, float Side, float Thick, float Dome)
{
	FVector2D Mid(0, 0);
	for (const FVector2D& P : Outline) Mid += P / Outline.Num();
	const int32 N = Outline.Num();
	auto Ring = [&](float Scale, float Out, float Lean)
	{
		const int32 First = S.V.Num();
		for (const FVector2D& P : Outline)
		{
			const FVector2D Q = Mid + (P - Mid) * Scale, D = (P - Mid).GetSafeNormal();
			VehicleAddV(S, FVector(Q.X, Y + Side * Out, Q.Y), FVector(D.X * Lean, Side, D.Y * Lean).GetSafeNormal());
		}
		return First;
	};
	const int32 A = Ring(1.f, Thick, 0.8f), B = Ring(0.86f, Thick + Dome * 0.7f, 0.35f), C = Ring(0.45f, Thick + Dome, 0.1f);
	const int32 Top = VehicleAddV(S, FVector(Mid.X, Y + Side * (Thick + Dome), Mid.Y), FVector(0, Side, 0));
	const int32 Back = VehicleAddV(S, FVector(Mid.X, Y, Mid.Y), FVector(0, -Side, 0));
	const int32 R = S.V.Num();
	for (const FVector2D& P : Outline) VehicleAddV(S, FVector(P.X, Y, P.Y), FVector(0, -Side, 0));
	for (int32 i = 0; i < N; ++i)
	{
		const int32 j = (i + 1) % N;
		VehicleQuad(S, A + i, B + i, B + j, A + j);
		VehicleQuad(S, B + i, C + i, C + j, B + j);
		VehicleAddTri(S, C + i, Top, C + j);
		VehicleAddTri(S, R + i, Back, R + j);
		const FVector2D E = Outline[j] - Outline[i], Mp = (Outline[i] + Outline[j]) * 0.5 - Mid;
		FVector2D Nm = FVector2D(E.Y, -E.X).GetSafeNormal();
		if ((Nm | Mp) < 0) Nm = -Nm;
		const FVector Out(Nm.X, 0, Nm.Y);
		const int32 V0 = VehicleAddV(S, FVector(Outline[i].X, Y, Outline[i].Y), Out), V1 = VehicleAddV(S, FVector(Outline[j].X, Y, Outline[j].Y), Out);
		const int32 V2 = VehicleAddV(S, FVector(Outline[j].X, Y + Side * Thick, Outline[j].Y), Out), V3 = VehicleAddV(S, FVector(Outline[i].X, Y + Side * Thick, Outline[i].Y), Out);
		VehicleQuad(S, V0, V1, V2, V3);
	}
}

FVector GuardPoint(const FVector (&G)[3], float T) { return FMath::Lerp(FMath::Lerp(G[0], G[1], T), FMath::Lerp(G[1], G[2], T), T); }

/** Mudguard that follows a curve: crowned across, with turned-down edges. Both faces. */
void CurvedGuard(FMRMeshSection& S, const FVector (&G)[3], float W0, float W1, float Crown, int32 Seg = 18)
{
	static const float Across[7] = { -1.f, -0.9f, -0.5f, 0.f, 0.5f, 0.9f, 1.f }, Fall[7] = { 1.5f, 0.75f, 0.18f, 0.f, 0.18f, 0.75f, 1.5f };
	for (int32 Face = 0; Face < 2; ++Face)
	{
		const float Sgn = Face ? -1.f : 1.f;
		const int32 Base = S.V.Num();
		for (int32 i = 0; i <= Seg; ++i)
		{
			const float T = float(i) / Seg;
			const FVector P = GuardPoint(G, T), Tg = (GuardPoint(G, FMath::Min(1.f, T + 0.02f)) - GuardPoint(G, FMath::Max(0.f, T - 0.02f))).GetSafeNormal();
			FVector Up = FVector::CrossProduct(Tg, FVector::RightVector).GetSafeNormal();
			if (Up.Z < 0) Up = -Up;
			const float Half = FMath::Lerp(W0, W1, T) * 0.5f;
			for (int32 k = 0; k < 7; ++k)
				VehicleAddV(S, P + FVector(0, Across[k] * Half, 0) - Up * (Fall[k] * Crown + (Face ? 0.5f : 0.f)), ((Up + FVector(0, Across[k] * 0.45f, 0)) * Sgn).GetSafeNormal());
		}
		for (int32 i = 0; i < Seg; ++i) for (int32 k = 0; k < 6; ++k) VehicleQuad(S, Base + i * 7 + k, Base + (i + 1) * 7 + k, Base + (i + 1) * 7 + k + 1, Base + i * 7 + k + 1);
	}
}

// ------------------------------------------------------------------ dirt bikes

/** Which model a dirt bike is. 0 to 5 are the light electric bikes, 6 and up full size. */
int32 DirtModel(const FString& Id)
{
	static const TCHAR* Names[] = { TEXT("lightbee"), TEXT("ultrabee"), TEXT("sting"), TEXT("talaria_xxx"), TEXT("segway"), TEXT("tuttio"), TEXT("vargmx"), TEXT("vargex"), TEXT("mx250"), TEXT("enduro300"), TEXT("trail125") };
	for (int32 i = 0; i < UE_ARRAY_COUNT(Names); ++i) if (Has(Id, Names[i])) return i;
	return Has(Id, TEXT("lemx")) ? int32(FCrc::StrCrc32(*Id) % 6) : 6 + int32(FCrc::StrCrc32(*Id) % 5);
}

struct FDirtSpace { float L, Ks, SeatZ; FVector SP, HeadMid, LowerClamp, D; };

/** Frame, battery and covers of the six light electric bikes. */
void LightFrame(FMRPartMesh& B, int32 Model, const FDirtSpace& G)
{
	const float K = G.Ks, L = G.L, Z = G.SeatZ;
	const FVector SP = G.SP, Bat(L * 0.5f, 0, Z - 26.f * K);
	const FQuat Tilt(FVector::RightVector, Rad(-12.f));
	auto Pt = [&](float X, float Up) { return FVector2D(L * X, Z + Up * K); };
	auto Cells = [&](const FVector& C, const FVector& Half) // battery case with ribs and a handle
	{
		Box(B[EMRVisMat::Black], C, Tilt, Half * K);
		for (int32 r = -2; r <= 2; ++r) Box(B[EMRVisMat::Alloy], C + Tilt.RotateVector(FVector(r * Half.X * 0.36f, 0, 0)) * K, Tilt, FVector(0.5f, Half.Y + 0.3f, Half.Z * 0.88f) * K);
		PathTube(B[EMRVisMat::Black], { C + Tilt.RotateVector(FVector(-5.f, 0, Half.Z)) * K, C + Tilt.RotateVector(FVector(-4.f, 0, Half.Z + 3.f)) * K, C + Tilt.RotateVector(FVector(4.f, 0, Half.Z + 3.f)) * K, C + Tilt.RotateVector(FVector(5.f, 0, Half.Z)) * K }, 0.7f * K, 8, true);
	};
	if (Model != 5) // everyone but the smallest has a bolted alloy subframe
		for (const float Side : { -1.f, 1.f })
			PathTube(B[EMRVisMat::Alloy], { SP + FVector(4.f, Side * 7.f, 14.f) * K, FVector(L * 0.12f, Side * 6.f, Z - 7.f * K) }, 1.4f * K, 8, true);
	switch (Model)
	{
	case 0: // slim forged beams, battery in full view behind a narrow cover
		for (const float Side : { -1.f, 1.f })
		{
			Bar(B[EMRVisMat::Alloy], G.HeadMid + FVector(0, Side * 3.5f, 0), SP + FVector(6.f, Side * 7.f, 16.f * K), 2.f, 9.f * K);
			Bar(B[EMRVisMat::Black], SP + FVector(30.f, Side * 8.2f, 26.f) * K, SP + FVector(12.f, Side * 8.4f, 14.f) * K, 0.7f, 3.f * K);
			SidePanel(B[EMRVisMat::Paint], { Pt(0.40f, -13), Pt(0.52f, -9), Pt(0.60f, -14), Pt(0.57f, -38), Pt(0.45f, -40) }, Side * 8.2f * K, Side, 0.6f * K, 0.8f * K);
		}
		Cells(Bat, FVector(14.f, 7.6f, 17.f));
		Loft(B[EMRVisMat::Paint], { { FVector(L * 0.56f, 0, Z - 6 * K), 7 * K, 3 * K }, { FVector(L * 0.63f, 0, Z - 5 * K), 8 * K, 5 * K }, { FVector(L * 0.71f, 0, Z - 3 * K), 6 * K, 5 * K }, { FVector(L * 0.76f, 0, Z - 1 * K), 3 * K, 3 * K } }, 0.3f);
		break;
	case 1: // wide perimeter frame wrapped in plastics
		for (const float Side : { -1.f, 1.f })
		{
			PathTube(B[EMRVisMat::Black], { G.HeadMid + FVector(0, Side * 4.f, 0), FVector(L * 0.66f, Side * 11.f * K, Z - 14 * K), FVector(L * 0.5f, Side * 11.5f * K, Z - 24 * K), SP + FVector(5.f, Side * 9.f, 8.f) * K }, 2.8f * K, 12, true);
			SidePanel(B[EMRVisMat::Paint], { Pt(0.36f, -7), Pt(0.56f, -5), Pt(0.74f, 1), Pt(0.81f, -8), Pt(0.73f, -21), Pt(0.58f, -27), Pt(0.44f, -20) }, Side * 11.f * K, Side, 0.9f * K, 2.2f * K);
			SidePanel(B[EMRVisMat::Black], { Pt(0.44f, -22), Pt(0.58f, -29), Pt(0.68f, -25), Pt(0.63f, -44), Pt(0.48f, -44) }, Side * 9.4f * K, Side, 0.8f * K, 1.2f * K);
			for (int32 k = 0; k < 3; ++k) Bar(B[EMRVisMat::Black], FVector(L * (0.64f + 0.03f * k), Side * 14.4f * K, Z - (9 - 1.5f * k) * K), FVector(L * (0.60f + 0.03f * k), Side * 14.2f * K, Z - (16 - 1.5f * k) * K), 0.8f * K, 1.6f * K);
		}
		Box(B[EMRVisMat::Black], Bat, Tilt, FVector(17.f, 9.f, 18.f) * K);
		Loft(B[EMRVisMat::Paint], { { FVector(L * 0.52f, 0, Z - 3 * K), 9 * K, 3 * K }, { FVector(L * 0.62f, 0, Z - 1 * K), 12 * K, 6 * K }, { FVector(L * 0.72f, 0, Z + 1 * K), 11 * K, 6 * K }, { FVector(L * 0.79f, 0, Z + 2 * K), 6 * K, 4 * K } }, 0.5f);
		break;
	case 2: // steel cradle under a big gearbox, sharp tank cover
		for (const float Side : { -1.f, 1.f })
		{
			PathTube(B[EMRVisMat::Black], { G.LowerClamp - G.D * 2.f, FVector(L * 0.70f, Side * 6.f * K, SP.Z - 4 * K), FVector(L * 0.56f, Side * 8.f * K, SP.Z - 17 * K), SP + FVector(2.f, Side * 8.f, -13.f) * K, SP + FVector(0, Side * 8.f, 4.f) * K }, 1.7f * K, 10, true);
			Bar(B[EMRVisMat::Black], G.HeadMid + FVector(0, Side * 3.f, 0), SP + FVector(8.f, Side * 7.f, 18.f) * K, 3.2f * K, 6.f * K);
			SidePanel(B[EMRVisMat::Paint], { Pt(0.50f, -2), Pt(0.72f, 5), Pt(0.80f, -4), Pt(0.66f, -15), Pt(0.55f, -10) }, Side * 8.f * K, Side, 0.8f * K, 1.6f * K);
			SidePanel(B[EMRVisMat::Alloy], { Pt(0.41f, -20), Pt(0.60f, -16), Pt(0.63f, -24), Pt(0.55f, -42), Pt(0.42f, -40) }, Side * 8.2f * K, Side, 0.5f * K, 0.6f * K);
			for (int32 k = 0; k < 6; ++k) Tube(B[EMRVisMat::Chrome], SP + (Circ(k * PI / 3.f) * 7.f + FVector(14.f, Side * 11.2f, -4.f)) * K, SP + (Circ(k * PI / 3.f) * 7.f + FVector(14.f, Side * 12.f, -4.f)) * K, 0.7f * K, 0.7f * K, 6, true);
		}
		Cells(Bat, FVector(15.f, 7.8f, 18.f));
		Loft(B[EMRVisMat::Black], { { FVector(L * 0.52f, 0, Z - 3 * K), 7 * K, 2.5f * K }, { FVector(L * 0.68f, 0, Z + 2 * K), 8 * K, 4 * K }, { FVector(L * 0.77f, 0, Z + 5 * K), 5 * K, 3 * K } }, 0.7f);
		break;
	case 3: // painted trellis
		for (const float Side : { -1.f, 1.f })
		{
			const FVector T0 = G.HeadMid + FVector(0, Side * 3.f, 2.f), T1(L * 0.42f, Side * 8.f * K, Z - 9 * K), U0 = G.LowerClamp - G.D * 3.f + FVector(0, Side * 3.f, 0), U1 = SP + FVector(6.f, Side * 8.f, 0) * K;
			Tube(B[EMRVisMat::Paint], T0, T1, 1.6f * K, 1.6f * K, 10, true);
			Tube(B[EMRVisMat::Paint], U0, U1, 1.6f * K, 1.6f * K, 10, true);
			Tube(B[EMRVisMat::Paint], T1, U1, 1.6f * K, 1.6f * K, 10, true);
			for (int32 k = 0; k < 4; ++k) Tube(B[EMRVisMat::Paint], FMath::Lerp(k % 2 ? T0 : U0, k % 2 ? T1 : U1, 0.15f + 0.2f * k), FMath::Lerp(k % 2 ? U0 : T0, k % 2 ? U1 : T1, 0.35f + 0.2f * k), 1.f * K, 1.f * K, 8, true);
			SidePanel(B[EMRVisMat::Black], { Pt(0.42f, -8), Pt(0.60f, -4), Pt(0.66f, -8), Pt(0.60f, -13), Pt(0.46f, -15) }, Side * 6.f * K, Side, 0.6f * K, 0.8f * K);
		}
		Cells(Bat + FVector(1.f, 0, 1.f), FVector(12.f, 6.6f, 15.f));
		Loft(B[EMRVisMat::Black], { { FVector(L * 0.54f, 0, Z - 5 * K), 5 * K, 2 * K }, { FVector(L * 0.66f, 0, Z - 3 * K), 6 * K, 3 * K }, { FVector(L * 0.73f, 0, Z - 1 * K), 4 * K, 2 * K } }, 0.6f);
		break;
	case 4: // crossed spars and two batteries, one above the other
		for (const float Side : { -1.f, 1.f })
		{
			Bar(B[EMRVisMat::Alloy], G.HeadMid + FVector(0, Side * 4.f, 0), SP + FVector(4.f, Side * 10.f, 0.f) * K, 2.2f, 7.f * K);
			Bar(B[EMRVisMat::Alloy], G.LowerClamp - G.D * 5.f + FVector(0, Side * 4.f, 0), FVector(L * 0.38f, Side * 10.f * K, Z - 8 * K), 2.2f, 5.f * K);
			Disc(B[EMRVisMat::Black], FVector(L * 0.60f, Side * 9.5f * K, Z - 18 * K), AxisY, 0.f, 4.f * K, 1.6f * K, 20);
			SidePanel(B[EMRVisMat::Paint], { Pt(0.42f, -8), Pt(0.53f, -4), Pt(0.58f, -12), Pt(0.50f, -21), Pt(0.42f, -19) }, Side * 9.f * K, Side, 0.8f * K, 1.4f * K);
			SidePanel(B[EMRVisMat::Paint], { Pt(0.50f, -26), Pt(0.60f, -23), Pt(0.67f, -30), Pt(0.60f, -44), Pt(0.49f, -43) }, Side * 8.6f * K, Side, 0.8f * K, 1.4f * K);
		}
		Cells(Bat + FVector(3.f, 0, 10.f) * K, FVector(12.f, 8.f, 8.f));
		Cells(Bat + FVector(8.f, 0, -9.f) * K, FVector(12.f, 8.f, 8.f));
		Loft(B[EMRVisMat::Paint], { { FVector(L * 0.55f, 0, Z - 3 * K), 7 * K, 3 * K }, { FVector(L * 0.66f, 0, Z + 1 * K), 10 * K, 6 * K }, { FVector(L * 0.76f, 0, Z + 3 * K), 9 * K, 3 * K } }, 0.1f);
		break;
	default: // small backbone frame with the battery box hung under it
		PathTube(B[EMRVisMat::Paint], { G.HeadMid, FVector(L * 0.6f, 0, Z - 9 * K), FVector(L * 0.34f, 0, Z - 11 * K), FVector(L * 0.08f, 0, Z - 6 * K) }, 3.4f * K, 14, true);
		PathTube(B[EMRVisMat::Paint], { FVector(L * 0.36f, 0, Z - 12 * K), SP + FVector(2.f, 0, 12.f) * K, SP }, 2.6f * K, 12, true);
		Loft(B[EMRVisMat::Black], { { FVector(L * 0.40f, 0, Z - 27 * K), 7 * K, 10 * K }, { FVector(L * 0.46f, 0, Z - 27 * K), 9 * K, 14 * K }, { FVector(L * 0.62f, 0, Z - 25 * K), 9 * K, 13 * K }, { FVector(L * 0.70f, 0, Z - 22 * K), 6 * K, 8 * K } }, 0.7f);
		for (const float Side : { -1.f, 1.f }) SidePanel(B[EMRVisMat::Paint], { Pt(0.44f, -17), Pt(0.62f, -15), Pt(0.66f, -24), Pt(0.60f, -35), Pt(0.45f, -36) }, Side * 8.6f * K, Side, 0.6f * K, 1.6f * K);
		break;
	}
}

/** Radiator shrouds of the full-size bikes. */
void DirtShrouds(FMRPartMesh& B, int32 Model, const FDirtSpace& G)
{
	const float K = G.Ks, L = G.L, Z = G.SeatZ;
	auto Pt = [&](float X, float Up) { return FVector2D(L * X, Z + Up * K); };
	static const TArray<FVector2D> Cut[5] = {
		{ { .54, -4 }, { .70, 3 }, { .84, -6 }, { .76, -22 }, { .67, -34 }, { .62, -18 } },             // electric cross: long and pointed
		{ { .55, -5 }, { .70, 2 }, { .80, -3 }, { .79, -17 }, { .70, -27 }, { .60, -17 } },             // electric enduro
		{ { .50, -6 }, { .66, 1 }, { .82, 1 }, { .80, -11 }, { .72, -29 }, { .64, -30 }, { .60, -16 } }, // flowing
		{ { .52, -10 }, { .68, 2 }, { .86, -2 }, { .73, -14 }, { .70, -31 }, { .63, -20 } },            // razor edged
		{ { .56, -6 }, { .68, 0 }, { .77, -2 }, { .78, -11 }, { .73, -19 }, { .63, -19 }, { .57, -13 } } }; // small and round
	TArray<FVector2D> Outline;
	for (const FVector2D& P : Cut[FMath::Clamp(Model - 6, 0, 4)]) Outline.Add(Pt(float(P.X), float(P.Y)));
	TArray<FVector2D> Vent;
	for (const FVector2D& P : Outline) Vent.Add(FMath::Lerp(P, FVector2D(L * 0.71f, Z - 14 * K), 0.66f));
	for (const float Side : { -1.f, 1.f })
	{
		FPanelScope Panel(B, MRSim::EPanel::Fairing, FVector(L * 0.6f, Side * 12.f * K, Z - 8 * K), FRotator(-7, Side * 11, Side * 5), int(Side));
		SidePanel(B[EMRVisMat::Paint], Outline, Side * 13.f * K, Side, 0.8f * K, 1.8f * K);
		SidePanel(B[EMRVisMat::Black], Vent, Side * 15.4f * K, Side, 0.5f * K, 0.3f * K);
	}
}

/** Side number panels and the seat, shaped for each model. */
void DirtTail(FMRPartMesh& B, int32 Model, const FDirtSpace& G)
{
	const float K = G.Ks, L = G.L, Z = G.SeatZ;
	static const TArray<FVector2D> Cut[11] = {
		{ { .14, -7 }, { .36, -8 }, { .33, -17 }, { .24, -20 } },
		{ { .08, -4 }, { .38, -6 }, { .40, -22 }, { .30, -28 }, { .18, -17 } },
		{ { .10, -3 }, { .40, -7 }, { .34, -15 }, { .30, -25 }, { .22, -12 } },
		{ { .16, -8 }, { .34, -9 }, { .32, -14 }, { .20, -14 } },
		{ { .12, -6 }, { .30, -7 }, { .36, -16 }, { .28, -24 }, { .16, -18 } },
		{ { .16, -6 }, { .32, -7 }, { .30, -14 }, { .19, -13 } },
		{ { .06, -3 }, { .42, -7 }, { .38, -21 }, { .27, -30 }, { .18, -18 } },
		{ { .10, -5 }, { .40, -7 }, { .40, -20 }, { .24, -25 }, { .14, -16 } },
		{ { .07, -4 }, { .40, -6 }, { .42, -17 }, { .33, -28 }, { .22, -26 }, { .13, -14 } },
		{ { .05, -2 }, { .41, -8 }, { .34, -27 }, { .26, -19 } },
		{ { .12, -6 }, { .36, -7 }, { .38, -17 }, { .30, -23 }, { .19, -21 }, { .13, -14 } } };
	const float Yp = (Model < 6 ? 8.f : 10.f) * K;
	for (const float Side : { -1.f, 1.f })
	{
		TArray<FVector2D> Outline;
		for (const FVector2D& P : Cut[Model]) Outline.Add(FVector2D(L * P.X, Z + P.Y * K));
		FPanelScope Panel(B, MRSim::EPanel::Fairing, FVector(L * 0.3f, Side * Yp, Z - 14 * K), FRotator(-8, Side * 12, Side * 6), int(Side));
		SidePanel(B[EMRVisMat::Paint], Outline, Side * Yp, Side, 0.7f * K, 1.3f * K);
	}
	// Seat: height of the nose, the dip and the tail, and how wide it is.
	static const float Shape[11][4] = { { 1.f, -2.f, 1.5f, 8.f }, { 3.f, -1.f, 2.f, 11.f }, { 5.f, -2.f, 4.f, 9.5f }, { 0.f, -1.f, 0.f, 7.5f }, { 3.f, -2.f, 6.f, 9.f }, { 1.f, 0.f, 1.f, 8.f },
		{ 3.f, 0.f, 1.f, 10.f }, { 3.f, -1.f, 2.f, 11.f }, { 4.f, 0.f, 1.f, 10.f }, { 5.f, 0.f, 2.f, 9.5f }, { 2.f, -2.f, 2.f, 12.f } };
	const float* H = Shape[Model];
	auto Slice = [&](float X, float Up, float W, float T) { return FSlice{ FVector(L * X, 0, Z + (Up - 3.f) * K), W * H[3] * K, T * K }; };
	Loft(B[EMRVisMat::Seat], { Slice(0.10f, H[2] - 0.5f, 0.6f, 1.6f), Slice(0.14f, H[2], 0.95f, 3.f), Slice(0.26f, H[2] * 0.6f, 1.05f, 3.6f), Slice(0.42f, H[1], 1.f, 3.8f), Slice(0.55f, H[0] * 0.6f, 0.75f, 3.2f), Slice(0.65f, H[0], 0.5f, 2.f) }, 0.55f, 18);
	for (int32 k = 0; k < (Model % 3) * 2 + 2; ++k) // ribs in the cover
	{
		const float X = 0.2f + 0.05f * k;
		Box(B[EMRVisMat::Black], FVector(L * X, 0, Z + (H[2] * 0.5f + 0.7f) * K), FQuat::Identity, FVector(0.35f, H[3] * 0.8f, 0.35f) * K);
	}
}

// ------------------------------------------------------------------ road motorbikes

/** 0 naked, 1 sports, 2 adventure, 3 commuter. */
int32 RoadModel(const FString& Id, bool bFaired, bool bAdventure)
{
	return bFaired ? 1 : bAdventure ? 2 : Has(Id, TEXT("commuter")) || Has(Id, TEXT("125")) ? 3 : 0;
}

struct FRoadSpace { float L, K, SeatZ; FVector Tank, Seat, EC, Upper, Lower; };

void RoadTank(FMRPartMesh& B, int32 Model, const FRoadSpace& G, const FStyle& Style)
{
	const float K = G.K, Wide = Style.Vary(11, 0.94f, 1.06f) * (Model == 3 ? 0.84f : Model == 1 ? 1.06f : 1.f), Square = Model == 0 ? 0.55f : Model == 1 ? 0.45f : Model == 2 ? 0.6f : 0.25f;
	auto Row = [&](float X, float Z, float W, float H) { return FSlice{ G.Tank + FVector(X, 0, Z) * K, W * Wide * K, H * K }; };
	const float Back = float(G.SeatZ - G.Tank.Z) / K;
	Loft(B[EMRVisMat::Paint], { Row(-29.f, FMath::Min(-2.f, Back), 6.f, 4.f), Row(-22.f, -3.f, 9.f, 8.f), Row(-8.f, 0.f, 13.5f, 11.5f), Row(5.f, 0.f, 17.f, 12.f), Row(16.f, -1.f, Model == 0 ? 18.5f : 15.f, 10.f), Row(25.f, -1.f, 8.f, 6.f) }, Square, 24);
	if (Model != 0 && Model != 2) return;
	for (const float Side : { -1.f, 1.f }) // shrouds that reach down beside the radiator
	{
		auto Q = [&](float X, float Z) { return FVector2D(G.Tank.X + X * K, G.Tank.Z + Z * K); };
		const TArray<FVector2D> Cut = Model == 0 ? TArray<FVector2D>{ Q(-2, 2), Q(18, 3), Q(27, -5), Q(14, -16), Q(4, -10) } : TArray<FVector2D>{ Q(-4, 3), Q(16, 6), Q(26, -2), Q(22, -24), Q(12, -30), Q(4, -12) };
		SidePanel(B[EMRVisMat::Paint], Cut, G.Tank.Y + Side * 15.f * K, Side, 1.f * K, 1.6f * K);
		TArray<FVector2D> Vent;
		for (const FVector2D& P : Cut) Vent.Add(FMath::Lerp(P, Q(15, -7), 0.68f));
		SidePanel(B[EMRVisMat::Black], Vent, Side * 17.4f * K, Side, 0.5f * K, 0.3f * K);
	}
}

/** Rider seat, passenger seat, tail and the covers under them, in one line. */
void RoadSeat(FMRPartMesh& B, int32 Model, const FRoadSpace& G)
{
	const float K = G.K;
	static const float Shape[4][4] = { { 6.f, 10.f, 12.f, 6.f }, { 9.f, 13.f, 9.f, 7.f }, { 5.f, 3.f, 14.f, 5.f }, { 3.f, 3.f, 12.f, 3.f } }; // step up, tail lift, pillion width, tail depth
	const float* H = Shape[Model];
	auto Row = [&](float X, float Z, float W, float T) { return FSlice{ G.Seat + FVector(X, 0, Z) * K, W * K, T * K }; };
	const float Front = float(G.Tank.X - G.Seat.X) / K - 24.f;
	Loft(B[EMRVisMat::Seat], { Row(-17.f, H[0] * 0.8f, 11.f, 3.f), Row(-12.f, 1.f, 13.f, 3.6f), Row(0.f, 0.f, 13.f, 3.8f), Row(Front * 0.6f, 0.5f, 9.f, 3.6f), Row(Front, 2.f, 6.f, 3.f) }, 0.5f, 20);
	Loft(B[EMRVisMat::Seat], { Row(-42.f, H[0] + 2.5f, H[2] * 0.55f, 2.f), Row(-34.f, H[0] + 1.5f, H[2] * 0.85f, 3.f), Row(-20.f, H[0], H[2] * 0.9f, 3.2f), Row(-15.f, H[0] - 1.f, H[2] * 0.7f, 2.4f) }, 0.55f, 18);
	Loft(B[EMRVisMat::Paint], { Row(-54.f, H[1] - 2.f, 4.5f, 2.f), Row(-46.f, H[1] - 5.f, 8.f, H[3] * 0.7f), Row(-30.f, -3.f, 10.5f, H[3]), Row(-12.f, -7.f, 11.f, H[3]), Row(-2.f, -9.f, 9.f, H[3] * 0.7f) }, 0.6f, 20);
	for (const float Side : { -1.f, 1.f })
	{
		auto Q = [&](float X, float Z) { return FVector2D(G.Seat.X + X * K, G.Seat.Z + Z * K); };
		if (Model == 3) SidePanel(B[EMRVisMat::Paint], { Q(-14, -5), Q(8, -4), Q(12, -14), Q(2, -26), Q(-10, -20) }, Side * 9.f * K, Side, 1.f * K, 2.f * K);
		else SidePanel(B[EMRVisMat::Black], { Q(-10, -8), Q(10, -4), Q(16, -10), Q(6, -20), Q(-4, -17) }, Side * 9.f * K, Side, 1.f * K, 1.4f * K);
		if (Model >= 2) PathTube(B[EMRVisMat::Alloy], { G.Seat + FVector(-16.f, Side * 12.f, 0) * K, G.Seat + FVector(-24.f, Side * 14.5f, 5.f) * K, G.Seat + FVector(-44.f, Side * 13.f, 7.f) * K, G.Seat + FVector(-50.f, Side * 6.f, 6.f) * K }, 1.f * K, 10, true); // grab rail
	}
}

/** Side of a full fairing, with cut-outs, plus the belly under the engine. */
void RoadFairing(FMRPartMesh& B, const FRoadSpace& G, float Side)
{
	const float K = G.K;
	const FVector& E = G.EC;
	TArray<FVector2D> Cut = { { E.X - 18.f * K, G.Tank.Z - 12.f * K }, { G.Tank.X + 14.f * K, G.Tank.Z - 3.f * K }, { G.Upper.X + 9.f * K, G.Upper.Z - 13.f * K }, { G.Lower.X + 1.f * K, G.Lower.Z - 12.f * K }, { E.X + 25.f * K, E.Z + 10.f * K }, { E.X + 21.f * K, E.Z - 8.f * K }, { E.X - 2.f * K, E.Z - 17.f * K }, { E.X - 24.f * K, E.Z - 15.f * K }, { E.X - 12.f * K, E.Z + 4.f * K } };
	SidePanel(B[EMRVisMat::Paint], Cut, Side * 15.f * K, Side, 1.2f * K, 2.6f * K);
	for (int32 k = 0; k < 3; ++k) // gills
		Bar(B[EMRVisMat::Black], FVector(E.X + (2.f + k * 6.f) * K, Side * 18.6f * K, E.Z + (16.f + k * 2.f) * K), FVector(E.X + (-4.f + k * 6.f) * K, Side * 18.4f * K, E.Z + (4.f + k * 2.f) * K), 0.9f * K, 2.2f * K, FVector(1, 0, 0));
}

// ------------------------------------------------------------------ e-scooters

/** How each scooter is put together. */
struct FScooterLook
{
	int32 Deck;  // 0 slab, 1 deep belly, 2 stepped with a kick plate, 3 thin taper, 4 arched
	int32 Neck;  // 0 plain strut, 1 swept curve, 2 twin plates, 3 folding tower
	int32 Stem;  // 0 round, 1 twin, 2 square, 3 battery sleeve, 4 tapered blade
	int32 Arms;  // 0 rigid fork, 1 sprung fork, 2 swinging arms with coil springs, 3 single-sided
	int32 Lamp;  // 0 on the stem, 1 twin at the deck, 2 wide bar, 3 inside the stem top, 4 low and round
	int32 Bars;  // 0 straight, 1 riser with a brace, 2 swept back
	int32 Guard; // 0 short, 1 full, 2 with stays
	float Screen;
};

const FScooterLook& ScooterLook(const FString& Id)
{
	struct FKnown { const TCHAR* Key; FScooterLook Value; };
	static const FKnown Known[] = {
		{ TEXT("g2pro"), { 0, 0, 0, 1, 0, 0, 0, 0.8f } }, { TEXT("g2max"), { 1, 1, 4, 1, 2, 0, 1, 1.f } }, { TEXT("g3pro"), { 2, 2, 1, 2, 1, 1, 2, 1.1f } }, { TEXT("g4max"), { 2, 3, 1, 2, 2, 1, 1, 1.6f } },
		{ TEXT("kukirin_g3"), { 1, 2, 0, 2, 4, 1, 2, 0.9f } }, { TEXT("kukirin_g4"), { 1, 3, 2, 2, 0, 0, 1, 1.5f } }, { TEXT("commuter"), { 3, 1, 4, 0, 3, 2, 0, 0.7f } }, { TEXT("performance"), { 4, 1, 0, 3, 4, 2, 1, 0.9f } } };
	for (const auto& K : Known) if (Has(Id, K.Key)) return K.Value;
	return Known[FCrc::StrCrc32(*Id) % UE_ARRAY_COUNT(Known)].Value;
}

void BuildScooter(FMRVehicleVisual& V, const MRSim::FVehicleParams& P, const FString& Id)
{
	const FScooterLook& Look = ScooterLook(Id);
	const float L = P.Wheelbase * 100.f, RF = P.WheelRadiusFront * 100.f, RR = P.WheelRadiusRear * 100.f;
	const bool bOff = Has(Id, TEXT("offroad")) || P.Tyre == ETyre::Knobbly;
	const bool bSprung = P.Front.Travel > 0.025f;
	const bool bDual = Has(Id, TEXT("dual")) || bOff;
	const float DeckZ = RR + (bSprung ? 9.f : 6.f);
	FStyle Style(Id);
	const int32 Slot = Style.Slot;
	const float DeckW = (bOff ? 22.f : bDual ? 20.f : 16.f) + Style.Vary(1, -1.f, 1.f);
	const FVector RearAxle(0, 0, RR), FrontAxle(L, 0, RF);
	const float HA = bOff ? 72.f : 76.f;
	const FVector D(-FMath::Cos(Rad(HA)), 0, FMath::Sin(Rad(HA)));
	const float X0 = RR * 0.9f, X1 = L * 0.74f, Mid = (X0 + X1) * 0.5f, W2 = DeckW * 0.5f;
	const FVector Crown = FrontAxle + D * (RF + 9.f), Neck = Crown + D * 8.f, Root(X1 - 4.f, 0, DeckZ - 2.f);

	// Deck: the top is always level at DeckZ, what is under it differs.
	FMRPartMesh& B = V.Body;
	auto Row = [&](float T, float Wide, float Deep) { return FSlice{ FVector(FMath::Lerp(X0, X1, T), 0, DeckZ - Deep * 0.5f), W2 * Wide, Deep * 0.5f }; };
	float GripFront = 1.f;
	switch (Look.Deck)
	{
	case 0: Loft(B[EMRVisMat::Paint], { Row(0, 0.85f, 4), Row(0.05f, 1, 5), Row(0.95f, 1, 5), Row(1, 0.8f, 4) }, 0.85f, 24); break;
	case 1:
		Loft(B[EMRVisMat::Black], { Row(0, 0.75f, 5), Row(0.1f, 0.95f, 8.5f), Row(0.85f, 0.95f, 8.5f), Row(1, 0.7f, 5) }, 0.7f, 24);
		for (const float Side : { -1.f, 1.f }) Bar(B[EMRVisMat::Paint], FVector(X0 + 2.f, Side * W2, DeckZ - 1.6f), FVector(X1 - 2.f, Side * W2, DeckZ - 1.6f), 1.6f, 3.f);
		break;
	case 2:
		Loft(B[EMRVisMat::Paint], { Row(0, 0.8f, 5), Row(0.08f, 1, 7), Row(0.45f, 1, 7), Row(0.55f, 0.9f, 5), Row(1, 0.9f, 5) }, 0.9f, 24);
		Bar(B[EMRVisMat::Black], FVector(X0 + 9.f, 0, DeckZ + 0.4f), FVector(X0 - 3.f, 0, DeckZ + 7.f), DeckW * 0.85f, 1.4f); // kick plate
		for (const float Side : { -1.f, 1.f }) Bar(B[EMRVisMat::Alloy], FVector(X0 + 2.f, Side * W2 * 0.7f, DeckZ - 2.f), FVector(X0 - 1.f, Side * W2 * 0.7f, DeckZ + 5.f), 1.f, 2.f);
		break;
	case 3:
		Loft(B[EMRVisMat::Paint], { Row(0, 0.9f, 3), Row(0.1f, 1, 3.6f), Row(0.7f, 0.86f, 3.6f), Row(1, 0.55f, 4.5f) }, 0.6f, 24);
		GripFront = 0.72f;
		break;
	default: // arched: a slim shell that deepens in the middle
		Loft(B[EMRVisMat::Paint], { Row(0, 0.6f, 3), Row(0.2f, 0.95f, 5.5f), Row(0.5f, 1.05f, 7.f), Row(0.8f, 0.95f, 5.5f), Row(1, 0.6f, 4) }, 0.45f, 24);
		GripFront = 0.9f;
	}
	const float G0 = X0 + 3.f, G1 = FMath::Lerp(X0, X1, GripFront) - 2.f, GripW = W2 * (Look.Deck == 3 ? 0.8f : 0.88f);
	Box(B[EMRVisMat::Rubber], FVector((G0 + G1) * 0.5f, 0, DeckZ + 0.15f), FQuat::Identity, FVector((G1 - G0) * 0.5f, GripW, 0.3f));
	for (int32 k = 0; k < 4 + Slot; ++k) // tread pattern, different on each
		Box(B[Slot % 2 ? EMRVisMat::Paint : EMRVisMat::Black], FVector(FMath::Lerp(G0 + 4.f, G1 - 4.f, k / float(3 + Slot)), 0, DeckZ + 0.5f), FQuat(FVector::UpVector, Rad(Slot % 3 * 20.f)), FVector(0.5f, GripW * 0.65f, 0.12f));
	for (const float Side : { -1.f, 1.f })
	{
		if (Look.Lamp == 1) Bar(B[EMRVisMat::Lens], FVector(X0 + 6.f, Side * (W2 + 0.2f), DeckZ - 4.f), FVector(X1 - 6.f, Side * (W2 + 0.2f), DeckZ - 4.f), 0.5f, 0.7f); // lit edge
		if (Look.Deck == 1) for (int32 k = 0; k < 7; ++k) Box(B[EMRVisMat::Alloy], FVector(FMath::Lerp(X0 + 9.f, X1 - 9.f, k / 6.f), Side * W2 * 0.93f, DeckZ - 5.5f), FQuat::Identity, FVector(1.1f, 0.5f, 1.4f)); // cooling fins
		Box(B[EMRVisMat::Amber], FVector(X0 + 1.f, Side * W2 * 0.86f, DeckZ - 2.f), FQuat::Identity, FVector(0.8f, 1.2f, 0.7f));
	}

	// Rear end
	const float ArmY = 5.f + (bOff ? 1.5f : 0.f);
	for (const float Side : { -1.f, 1.f })
	{
		if (Look.Arms == 3 && Side > 0.f) continue;
		const FVector Axle = RearAxle + AxisY * (Side * ArmY);
		if (Look.Arms == 2)
		{
			const FVector Pivot(X0 + 7.f, Side * ArmY, DeckZ - 7.f), Eye(X0 + 3.f, Side * ArmY, DeckZ + 1.f), Low = FMath::Lerp(Axle, Pivot, 0.35f);
			Bar(B[EMRVisMat::Alloy], Pivot, Axle, 2.f, 3.6f);
			Tube(B[EMRVisMat::Black], Low, Eye, 1.f, 1.f, 10, true);
			Helix(B[Slot % 2 ? EMRVisMat::Gold : EMRVisMat::Chrome], FMath::Lerp(Low, Eye, 0.1f), FMath::Lerp(Low, Eye, 0.9f), 2.f, 0.42f, 5.f);
		}
		else if (Look.Arms == 3) Loft(B[EMRVisMat::Paint], { { Axle + FVector(-3.f, 0, 0), 1.2f, 2.4f }, { Axle, 1.7f, 3.6f }, { FMath::Lerp(Axle, FVector(X0 + 4.f, Side * ArmY, DeckZ - 3.f), 0.6f), 1.5f, 2.6f }, { FVector(X0 + 6.f, Side * ArmY, DeckZ - 3.f), 1.8f, 2.8f } }, 0.5f, 14);
		else Bar(B[EMRVisMat::Black], FVector(X0, Side * (W2 - 1.f), DeckZ - 2.f), Axle, 2.f, Look.Arms == 1 ? 4.2f : 3.f);
	}
	const float GuardEnd = Look.Guard == 0 ? 130.f : 178.f;
	ArcStrip(B[Look.Guard == 1 ? EMRVisMat::Paint : EMRVisMat::Black], RearAxle, RR + 2.4f, DeckW * 0.6f, Rad(35.f), Rad(GuardEnd), 20, 0.6f);
	const FVector Tail = RearAxle + Circ(Rad(GuardEnd - 8.f)) * (RR + 3.4f);
	if (Look.Guard == 2) for (const float Side : { -1.f, 1.f }) Tube(B[EMRVisMat::Alloy], RearAxle + AxisY * (Side * (ArmY + 1.f)), RearAxle + Circ(Rad(150.f)) * (RR + 2.2f) + AxisY * (Side * DeckW * 0.28f), 0.4f, 0.4f, 6, true);
	Box(B[EMRVisMat::RedLens], Tail, FQuat::Identity, Look.Guard == 1 ? FVector(0.8f, 4.6f, 0.7f) : FVector(0.8f, 2.2f, 1.2f));

	// Neck
	const FVector NeckEnd = Neck - D * 3.f;
	if (Look.Neck == 0) Bar(B[EMRVisMat::Paint], Root, NeckEnd, 7.f, 5.f);
	else if (Look.Neck == 1) PathTube(B[EMRVisMat::Paint], { Root - FVector(4.f, 0, 0), Root + FVector(3.f, 0, 0.5f), FMath::Lerp(Root, NeckEnd, 0.55f) + FVector(3.f, 0, -3.f), NeckEnd }, Look.Deck == 3 ? 2.6f : 3.3f, 16, true);
	else if (Look.Neck == 2)
	{
		for (const float Side : { -1.f, 1.f })
			SidePanel(B[EMRVisMat::Paint], { FVector2D(Root.X - 8.f, Root.Z - 2.5f), FVector2D(Root.X - 5.f, Root.Z + 2.f), FVector2D(NeckEnd.X - 4.f, NeckEnd.Z + 3.f), FVector2D(NeckEnd.X + 1.5f, NeckEnd.Z + 3.f), FVector2D(NeckEnd.X + 1.f, NeckEnd.Z - 5.f), FVector2D(Root.X + 4.f, Root.Z - 3.f) }, Side * 3.2f, Side, 0.9f, 0.4f);
		for (int32 k = 1; k < 4; ++k) Tube(B[EMRVisMat::Chrome], FMath::Lerp(Root, NeckEnd, k * 0.25f) - AxisY * 4.6f, FMath::Lerp(Root, NeckEnd, k * 0.25f) + AxisY * 4.6f, 0.8f, 0.8f, 10, true);
	}
	else
	{
		Bar(B[EMRVisMat::Black], Root, NeckEnd - FVector(1.f, 0, 2.f), 9.f, 7.f);
		Disc(B[EMRVisMat::Alloy], FMath::Lerp(Root, NeckEnd, 0.6f), AxisY, 0.f, 3.2f, 10.5f, 20);
		Bar(B[EMRVisMat::Paint], FMath::Lerp(Root, NeckEnd, 0.2f) + FVector(0, 0, 3.8f), NeckEnd + FVector(-2.f, 0, 2.5f), 5.f, 1.2f);
	}
	Tube(B[EMRVisMat::Black], Neck - D * 4.f, Neck + D * 4.f, 2.4f, 2.4f, 14, true);

	// Stem and fork
	const FVector SteerOff(L, 0, 0);
	auto Sv = [&](const FVector& X) { return X - SteerOff; };
	auto Lv = [&](const FVector& X) { return X - FrontAxle; };
	FMRPartMesh& St = V.Steer;
	FMRPartMesh& Lw = V.FrontLowers;
	const FVector StemTop = Neck + D * ((108.f - Neck.Z) / D.Z);
	auto Up = [&](float T) { return FMath::Lerp(Neck, StemTop, T); };
	switch (Look.Stem)
	{
	case 1:
		for (const float Side : { -1.f, 1.f }) Tube(St[EMRVisMat::Paint], Sv(Crown + AxisY * (Side * 2.8f)), Sv(StemTop + AxisY * (Side * 2.8f)), 1.5f, 1.3f, 12, true);
		for (const float T : { 0.25f, 0.6f, 0.95f }) Box(St[EMRVisMat::Black], Sv(Up(T)), FQuat(FVector::RightVector, Rad(HA - 90.f)), FVector(1.8f, 4.6f, 1.3f));
		break;
	case 2: Bar(St[EMRVisMat::Paint], Sv(Crown), Sv(StemTop), 5.f, 4.f, FVector(1, 0, 0)); Bar(St[EMRVisMat::Black], Sv(Up(0.2f) + FVector(2.1f, 0, 0)), Sv(Up(0.85f) + FVector(2.1f, 0, 0)), 2.6f, 0.5f, FVector(1, 0, 0)); break;
	case 3: Tube(St[EMRVisMat::Paint], Sv(Crown), Sv(StemTop), 2.f, 1.8f, 14, true); Tube(St[EMRVisMat::Black], Sv(Up(0.3f)), Sv(Up(0.72f)), 3.6f, 3.6f, 16, true); break;
	case 4: Tube(St[EMRVisMat::Paint], Sv(Crown), Sv(StemTop), 3.4f, 1.9f, 18, true); Tube(St[EMRVisMat::Black], Sv(Up(0.02f)), Sv(Up(0.1f)), 3.7f, 3.5f, 18, true); break;
	default: Tube(St[EMRVisMat::Paint], Sv(Crown), Sv(StemTop), 2.1f, 1.9f, 14, true); Tube(St[EMRVisMat::Alloy], Sv(Up(0.82f)), Sv(Up(0.86f)), 2.6f, 2.6f, 14, true);
	}
	PathTube(St[EMRVisMat::Black], { Sv(StemTop + FVector(1.f, 5.f, -1.f)), Sv(Up(0.7f) + FVector(4.f, 3.f, 0)), Sv(Neck + D * 5.f + FVector(3.5f, 1.5f, 0)) }, 0.35f, 6, false); // cable
	Box(St[EMRVisMat::Black], Sv(Neck + D * 6.f + FVector(2.f, 0, 0)), FQuat::Identity, FVector(3.f, 3.f, 4.f)); // fold latch
	Bar(St[EMRVisMat::Alloy], Sv(Neck + D * 9.f + FVector(-3.f, 3.2f, 0)), Sv(Neck + D * 2.f + FVector(-5.f, 3.2f, 0)), 0.8f, 1.6f);
	Bar(St[EMRVisMat::Black], Sv(Crown - AxisY * (ArmY + 1.f)), Sv(Crown + AxisY * (ArmY + 1.f)), 3.f, 3.f, D);
	for (const float Side : { -1.f, 1.f })
	{
		if (Look.Arms == 3 && Side > 0.f) continue;
		const FVector Off = AxisY * (Side * ArmY), Low = FrontAxle + Off, High = Crown + Off;
		if (Look.Arms == 2) // leading link: fixed leg, short arm, coil spring
		{
			const FVector Knee = FrontAxle + D * (RF * 0.35f) + FVector(-RF * 0.75f, 0, 0) + Off;
			Bar(St[EMRVisMat::Black], Sv(High), Sv(Knee), 2.f, 3.2f, FVector(1, 0, 0));
			Bar(Lw[EMRVisMat::Alloy], Lv(Knee), Lv(Low), 1.8f, 3.2f);
			Tube(Lw[EMRVisMat::Black], Lv(FMath::Lerp(Knee, Low, 0.7f)), Lv(High - D * 1.5f + FVector(1.f, 0, 0)), 0.9f, 0.9f, 10, true);
			Helix(Lw[Slot % 2 ? EMRVisMat::Gold : EMRVisMat::Chrome], Lv(FMath::Lerp(FMath::Lerp(Knee, Low, 0.7f), High, 0.15f)), Lv(FMath::Lerp(FMath::Lerp(Knee, Low, 0.7f), High, 0.85f)), 2.f, 0.42f, 5.f);
		}
		else if (Look.Arms == 3)
		{
			Bar(St[EMRVisMat::Paint], Sv(High), Sv(High - D * 7.f), 2.6f, 5.f, FVector(1, 0, 0));
			Bar(Lw[EMRVisMat::Paint], Lv(Low - D * 2.f), Lv(Low + D * (RF + 3.f)), 2.2f, 4.f, FVector(1, 0, 0));
			Disc(Lw[EMRVisMat::Alloy], Lv(Low - AxisY * 1.4f), AxisY, 0.f, 2.6f, 0.8f, 18);
		}
		else
		{
			Tube(St[EMRVisMat::Black], Sv(High), Sv(High - D * 6.f), 1.5f, 1.5f, 10, true);
			Tube(Lw[EMRVisMat::Black], Lv(Low), Lv(Low + D * (RF + 2.f)), Look.Arms == 1 ? 1.f : 1.4f, 1.3f, 10, true);
			if (Look.Arms == 1) Helix(Lw[EMRVisMat::Gold], Lv(Low + D * 5.f), Lv(Low + D * (RF + 2.f)), 1.7f, 0.35f, 5.f);
		}
	}

	// Bars
	const float H = (bOff ? 31.f : 26.f) + (Look.Bars == 1 ? 2.f : 0.f);
	const FVector Grip = StemTop + (Look.Bars == 1 ? FVector(-1.f, 0, 5.f) : Look.Bars == 2 ? FVector(-4.f, 0, 1.f) : FVector::ZeroVector);
	for (const float Side : { -1.f, 1.f })
	{
		const FVector Tip = Grip + AxisY * (Side * H);
		PathTube(St[EMRVisMat::Black], { Sv(StemTop), Sv(StemTop + AxisY * (Side * 5.f)), Sv(Grip + AxisY * (Side * (H - 13.f))), Sv(Tip) }, 1.1f, 10, true);
		Tube(St[EMRVisMat::Rubber], Sv(Grip + AxisY * (Side * (H - 11.f))), Sv(Grip + AxisY * (Side * (H + 0.5f))), 1.6f, 1.6f, 12, true);
		Bar(St[EMRVisMat::Alloy], Sv(Grip + FVector(0, Side * (H - 12.f), 0.5f)), Sv(Grip + FVector(5.f, Side * (H - 4.f), -1.f)), 0.8f, 1.2f);
	}
	if (Look.Bars == 1) Tube(St[EMRVisMat::Alloy], Sv(Grip - AxisY * (H * 0.45f)), Sv(Grip + AxisY * (H * 0.45f)), 0.7f, 0.7f, 8, true);
	Box(St[EMRVisMat::Black], Sv(StemTop + FVector(1.f, 0, 2.f)), FQuat(FVector::RightVector, Rad(-20.f)), FVector(4.f, 4.f, 1.2f) * Look.Screen); // display
	Box(St[EMRVisMat::Black], Sv(Grip + FVector(0, H - 13.f, -1.f)), FQuat::Identity, FVector(1.5f, 1.5f, 1.5f)); // throttle

	// Lamp
	auto Round = [&](const FVector& C, float R) { Tube(St[EMRVisMat::Black], Sv(C - FVector(3.f, 0, 0)), Sv(C), R * 0.8f, R * 1.15f, 16, true); Disc(St[EMRVisMat::Lens], Sv(C + FVector(0.3f, 0, 0)), FVector(1, 0, 0), 0.f, R, 0.4f, 16); };
	V.FrontLight = Look.Lamp == 0 ? Up(0.5f) + FVector(4.5f, 0, 0) : Look.Lamp == 2 ? Up(0.86f) + FVector(3.5f, 0, 0) : Look.Lamp == 3 ? Up(0.94f) + FVector(2.4f, 0, 0) : Crown + FVector(5.5f, 0, 4.f);
	V.bHasFrontLight = true;
	if (Look.Lamp == 0) Round(V.FrontLight, 2.2f);
	else if (Look.Lamp == 1) for (const float Side : { -1.f, 1.f }) Round(V.FrontLight + AxisY * (Side * 4.2f), 2.4f);
	else if (Look.Lamp == 4) Round(V.FrontLight, 3.6f);
	else
	{
		const FVector Half = Look.Lamp == 2 ? FVector(1.5f, 7.f, 1.8f) : FVector(0.8f, 1.5f, 2.6f);
		Box(St[EMRVisMat::Black], Sv(V.FrontLight), FQuat::Identity, Half);
		Box(St[EMRVisMat::Lens], Sv(V.FrontLight + FVector(Half.X, 0, 0)), FQuat::Identity, FVector(0.3f, Half.Y * 0.88f, Half.Z * 0.65f));
	}
	ArcStrip(Lw[Look.Guard == 1 ? EMRVisMat::Paint : EMRVisMat::Black], FVector::ZeroVector, RF + 2.4f, DeckW * 0.5f, Rad(Look.Guard == 0 ? 55.f : 25.f), Rad(Look.Guard == 0 ? 130.f : 150.f), 18, 0.6f);

	FWheelSpec W;
	W.TyreW = (bOff ? 9.f : 5.5f) * FMath::Max(RR / 12.5f, 0.8f);
	W.TyreH = W.TyreW * 0.95f;
	W.Knobs = bOff ? 1 : 0;
	W.Spokes = 0;
	W.CastArms = 3 + Slot;
	W.RimDepth = 1.5f + 0.4f * (Slot % 3);
	W.bRimBlack = Slot % 3 != 1;
	W.HubR = 2.5f;
	W.HubHalf = 3.5f;
	W.RotorR = bDual || bOff ? 6.5f : 0.f;
	FWheelSpec Wf = W, Wr = W;
	Wf.R = RF; Wr.R = RR;
	Wf.HubMotorR = RF * 0.48f;
	if (bDual) Wr.HubMotorR = RR * 0.48f;
	else Wr.RotorR = 5.5f;
	BuildWheel(V.FrontWheel, Wf);
	BuildWheel(V.RearWheel, Wr);

	V.Bars = Grip;
	V.BarHalfWidth = H - 6.f;
	V.Foot = FVector(L * 0.42f, 0, DeckZ + 3.f);
	V.FootHalfWidth = FMath::Min(DeckW * 0.5f - 4.f, 7.f);
	V.bStanding = true;
	V.Seat = FVector(L * 0.4f, 0, DeckZ + 95.f);
	V.Head = FVector(L * 0.5f, 0, DeckZ + 158.f);
}