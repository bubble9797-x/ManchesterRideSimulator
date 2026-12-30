// The big trails around the eastern dirt park. Included once by MRGeoWorld.cpp, inside its GeoBuild namespace.
// Everything is laid on the real moorland north, east and west of the original park, which stays as it was.
// Distances in cm from the park's hub; -Y is north. Worker thread only: no UObjects here.

struct FDirtTrails
{
	FSec* Secs;
	const FMRTerrain* T;
	FVector2D Hub;
	TArray<AMRGeoWorld::FMapLine>& Lines;
	static constexpr double Step = 125.0;

	enum class EJump : uint8 { Roller, Table, Double };
	struct FJump { double At; EJump Type; double H, Gap; }; // where the take-off begins, how high, and the flat or hole after the lip

	/** An even curve through the control points. */
	TArray<FVector2D> Curve(TArray<FVector2D> C, bool bLoop) const
	{
		TArray<FVector2D> Out;
		const int32 N = C.Num();
		auto P = [&](int32 i) { return bLoop ? C[(i % N + N) % N] : C[FMath::Clamp(i, 0, N - 1)]; };
		FVector2D Last = P(0);
		Out.Add(Last);
		for (int32 i = 0; i < (bLoop ? N : N - 1); ++i)
		{
			const FVector2D A = P(i - 1), B = P(i), D = P(i + 1), E = P(i + 2);
			for (int32 k = 1; k <= 400; ++k)
			{
				const double t = k / 400.0;
				const FVector2D Q = 0.5 * (2.0 * B + (D - A) * t + (2.0 * A - 5.0 * B + 4.0 * D - E) * t * t + (3.0 * B - A - 3.0 * D + E) * t * t * t);
				while (FVector2D::Distance(Last, Q) >= Step) { Last += (Q - Last).GetSafeNormal() * Step; Out.Add(Last); }
			}
		}
		return Out;
	}

	/** Height of a jump at distance D from the start of its take-off. The take-off is steepest at the lip. */
	static double Shape(const FJump& J, double D)
	{
		const double Up = J.H * 2.7, Down = J.H * 3.4;
		if (D <= 0.0) return 0.0;
		if (J.Type == EJump::Roller) return D < J.Gap ? J.H * FMath::Square(FMath::Sin(PI * D / J.Gap)) : 0.0;
		if (D < Up) return J.H * FMath::Pow(D / Up, 1.6);
		D -= Up;
		if (D < J.Gap)
		{
			if (J.Type == EJump::Table) return J.H;
			const double Edge = FMath::Min(D, J.Gap - D); // a double: down the back of the lip, along the bottom, up to the landing
			return J.H * FMath::Clamp(1.0 - Edge / (J.H * 1.1), 0.12, 1.0);
		}
		D -= J.Gap;
		return D < Down ? J.H * (1.0 - FMath::SmoothStep(0.0, 1.0, D / Down)) : 0.0;
	}
	static double Span(const FJump& J) { return J.Type == EJump::Roller ? J.Gap : J.H * 6.1 + J.Gap; }

	/** A raised dirt trail with banked turns and earth shoulders that reach the ground. Drop is the height it starts from. */
	void Trail(const TArray<FVector2D>& Path, double Half, const TArray<FJump>& Jumps, double Drop = 0.0, double DropLength = 1.0, double Berm = 230.0)
	{
		const int32 N = Path.Num();
		if (N < 3) return;
		TArray<double> Turn; Turn.Init(0.0, N);
		for (int32 i = 4; i + 4 < N; ++i)
		{
			const FVector2D A = (Path[i] - Path[i - 4]).GetSafeNormal(), B = (Path[i + 4] - Path[i]).GetSafeNormal();
			Turn[i] = FMath::Asin(FMath::Clamp(A.X * B.Y - A.Y * B.X, -1.0, 1.0)) / (4 * Step); // signed 1 / radius
		}
		constexpr int32 Cols = 11;
		FVector Prev[Cols];
		for (int32 i = 0; i < N; ++i)
		{
			const FVector2D Along = (Path[FMath::Min(i + 1, N - 1)] - Path[FMath::Max(i - 1, 0)]).GetSafeNormal(), Right(-Along.Y, Along.X);
			double Bend = 0.0; int32 Count = 0;
			for (int32 k = FMath::Max(0, i - 8); k <= FMath::Min(N - 1, i + 8); ++k) { Bend += Turn[k]; ++Count; }
			Bend /= Count;
			const double D = i * Step;
			double Lift = 8.0 + (Drop > 0.0 ? Drop * (1.0 - FMath::SmoothStep(0.0, 1.0, FMath::Clamp(D / DropLength, 0.0, 1.0))) : 0.0);
			for (const FJump& J : Jumps) Lift += Shape(J, D - J.At);
			const double Bank = Berm * FMath::Clamp(FMath::Abs(Bend) * 2600.0 - 0.25, 0.0, 1.0), Outer = Bend > 0.0 ? -1.0 : 1.0;
			FVector Row[Cols];
			for (int32 c = 0; c < Cols; ++c)
			{
				const int32 s = c - 5, a = FMath::Abs(s);
				const double Side = FMath::Sign(double(s)), U = FMath::Min(a, 3) / 3.0;
				const double High = Lift + (Side * Outer > 0.0 ? Bank * U * U : 0.0);
				const double Slope = 160.0 + High * 1.35; // earth falls away at about 36 degrees
				const double Out = U * Half + (a == 4 ? Slope * 0.45 : a == 5 ? Slope : 0.0);
				const FVector2D Q = Path[i] + Right * (Side * Out);
				Row[c] = FVector(Q, GroundAt(T, Q.X, Q.Y) + (a <= 3 ? High : a == 4 ? High * 0.52 : -25.0));
			}
			// Never let the moor poke through the riding surface between samples.
			for (int32 c = 2; c <= 8; ++c)
				if (i) { const FVector Mid = (Row[c] + Prev[c]) * 0.5; Row[c].Z += FMath::Max(0.0, GroundAt(T, Mid.X, Mid.Y) + 4.0 - Mid.Z); }
			if (i)
				for (int32 c = 1; c < Cols; ++c)
				{
					FSec& S = Secs[c <= 2 || c >= 9 ? Grass : DirtPath];
					Tri(S, Prev[c - 1], Prev[c], Row[c], FVector::UpVector);
					Tri(S, Prev[c - 1], Row[c], Row[c - 1], FVector::UpVector);
				}
			for (int32 c = 0; c < Cols; ++c) Prev[c] = Row[c];
		}
		TArray<FVector2D> Thin;
		for (int32 i = 0; i < N; i += 6) Thin.Add(Path[i]);
		Thin.Add(Path.Last());
		AddMapLine(Lines, Thin, AMRGeoWorld::EMapLine::MinorRoad);
	}

	/** An earth hill with a flat top. */
	void Hill(const FVector2D& C, double Top, double H)
	{
		constexpr int32 Around = 40, Rings = 9;
		FVector Prev[Around + 1];
		const double Reach = H * 1.9, Zc = GroundAt(T, C.X, C.Y);
		for (int32 r = 0; r <= Rings; ++r)
		{
			const double U = r <= 1 ? 0.0 : double(r - 1) / (Rings - 1), R = r == 0 ? 0.0 : Top + Reach * U;
			FVector Row[Around + 1];
			for (int32 a = 0; a <= Around; ++a)
			{
				const double A = 2.0 * PI * (a % Around) / Around, Wob = 1.0 + (r > 2 ? 0.07 * FMath::Sin(A * 5.0 + 1.0) : 0.0);
				const FVector2D Q = C + FVector2D(FMath::Cos(A), FMath::Sin(A)) * R * Wob;
				const double G = GroundAt(T, Q.X, Q.Y);
				Row[a] = FVector(Q, r <= 1 ? Zc + H : FMath::Lerp(Zc + H, G - 30.0, U * U * (3.0 - 2.0 * U)));
			}
			if (r)
				for (int32 a = 0; a < Around; ++a)
				{
					FSec& S = Secs[r == 1 ? DirtPath : Grass];
					Tri(S, Prev[a], Row[a], Row[a + 1], FVector::UpVector);
					Tri(S, Prev[a], Row[a + 1], Prev[a + 1], FVector::UpVector);
				}
			for (int32 a = 0; a <= Around; ++a) Prev[a] = Row[a];
		}
	}

	/** A timber kicker: curved deck on a frame, open at the back. */
	void Kicker(const FVector2D& At, const FVector2D& Dir, double Width, double H, bool bLanding = false)
	{
		const FVector2D Side(-Dir.Y, Dir.X);
		const double Length = H * (bLanding ? 3.3 : 2.5), G = GroundAt(T, At.X, At.Y);
		constexpr int32 N = 10;
		auto Deck = [&](double U) { return bLanding ? FMath::Lerp(H, 6.0, FMath::SmoothStep(0.0, 1.0, U)) : 6.0 + (H - 6.0) * FMath::Pow(U, 1.7); };
		for (int32 i = 0; i < N; ++i)
		{
			const double U0 = double(i) / N, U1 = double(i + 1) / N;
			auto P = [&](double U, double S) { return FVector(At + Dir * (U * Length) + Side * (S * Width * 0.5), G + Deck(U)); };
			const FVector A = P(U0, -1), B = P(U0, 1), C = P(U1, 1), D = P(U1, -1);
			Tri(Secs[Bark], A, B, C, FVector::UpVector); Tri(Secs[Bark], A, C, D, FVector::UpVector);
			for (const double S : { -1.0, 1.0 })
			{
				const FVector E = P(U0, S), F = P(U1, S), Out(Side * S, 0);
				const FVector E0(E.X, E.Y, G - 20), F0(F.X, F.Y, G - 20);
				if (i % 2 == 0) { Tri(Secs[Bark], E, F, F0, Out); Tri(Secs[Bark], E, F0, E0, Out); }
				else MRMeshKit::Bar(Secs[PropMetal], E0, F - FVector(0, 0, 8), 7.f, 7.f);
			}
			if (i % 2) MRMeshKit::Bar(Secs[PropWhite], A + FVector(0, 0, 1), B + FVector(0, 0, 1), 6.f, 3.f); // tread strip
		}
		const double End = bLanding ? 0.0 : 1.0; // the high end is closed off
		const FVector2D Q = At + Dir * (End * Length);
		const FVector A(Q - Side * Width * 0.5, G + H), B(Q + Side * Width * 0.5, G + H), Down(0, 0, -H - 20);
		const FVector Out(Dir * (bLanding ? -1.0 : 1.0), 0);
		Tri(Secs[PropMetal], A, B, B + Down, Out); Tri(Secs[PropMetal], A, B + Down, A + Down, Out);
	}

	/** Two facing earth walls with a level deck along each top. */
	void HalfPipe(const FVector2D& From, const FVector2D& To, double Half, double H)
	{
		const FVector2D Dir = (To - From).GetSafeNormal(), Side(-Dir.Y, Dir.X);
		const int32 N = FMath::CeilToInt(FVector2D::Distance(From, To) / 250.0);
		constexpr int32 Cols = 23;
		FVector Prev[Cols];
		for (int32 i = 0; i <= N; ++i)
		{
			const FVector2D C = FMath::Lerp(From, To, double(i) / N);
			FVector Row[Cols];
			for (int32 c = 0; c < Cols; ++c)
			{
				const int32 s = c - 11, a = FMath::Abs(s);
				double X, Z;
				if (a <= 2) { X = Half * 0.22 * a; Z = 8.0; }                                                     // flat bottom
				else if (a <= 8) { const double U = (a - 2) / 6.0; X = Half * 0.44 + Half * 0.56 * FMath::Sin(U * PI * 0.42); Z = 8.0 + H * (1.0 - FMath::Cos(U * PI * 0.42)) / (1.0 - FMath::Cos(PI * 0.42)); }
				else if (a == 9) { X = Half + 260.0; Z = 8.0 + H; }
				else if (a == 10) { X = Half + 260.0 + H * 0.6; Z = H * 0.52; }
				else { X = Half + 260.0 + H * 1.4; Z = -25.0; }
				const FVector2D Q = C + Side * (FMath::Sign(double(s)) * X);
				Row[c] = FVector(Q, (a >= 11 ? GroundAt(T, Q.X, Q.Y) : GroundAt(T, C.X, C.Y)) + Z);
			}
			if (i)
				for (int32 c = 1; c < Cols; ++c)
				{
					const int32 a = FMath::Min(FMath::Abs(c - 11), FMath::Abs(c - 12));
					FSec& S = Secs[a >= 9 ? Grass : a >= 8 ? Paving : DirtPath];
					Tri(S, Prev[c - 1], Prev[c], Row[c], FVector::UpVector);
					Tri(S, Prev[c - 1], Row[c], Row[c - 1], FVector::UpVector);
				}
			for (int32 c = 0; c < Cols; ++c) Prev[c] = Row[c];
		}
		AddMapLine(Lines, { From, To }, AMRGeoWorld::EMapLine::Path);
	}

	/** Jumps spread along a trail: rollers, tables and doubles in turn, none in a tight bend. */
	TArray<FJump> Mixed(const TArray<FVector2D>& Path, double Every, double Low, double High, int32 Seed) const
	{
		TArray<FJump> Out;
		const double Total = Path.Num() * Step;
		for (double At = 2500.0; At < Total - 4000.0;)
		{
			const float R = Hash01(At, Seed, 71);
			FJump J{ At, Out.Num() % 3 == 0 ? EJump::Roller : Out.Num() % 3 == 1 ? EJump::Table : EJump::Double, FMath::Lerp(Low, High, double(R)), 0.0 };
			J.Gap = J.Type == EJump::Roller ? 900.0 : J.H * (J.Type == EJump::Table ? 2.6 : 2.2);
			if (J.Type == EJump::Roller) J.H = FMath::Min(J.H, 110.0);
			const double End = At + Span(J) + 500.0;
			const int32 a = int32(At / Step), b = FMath::Min(Path.Num() - 1, int32(End / Step)), m = (a + b) / 2;
			const double Straight = FVector2D::DotProduct((Path[m] - Path[a]).GetSafeNormal(), (Path[b] - Path[m]).GetSafeNormal());
			if (Straight < 0.985) { At += 600.0; continue; }
			Out.Add(J);
			At = End + Every * (0.5 + R);
		}
		return Out;
	}

	void Gate(const FVector2D& P, const FVector2D& Dir, double Up, double Half, int32 Colour)
	{
		const FVector2D Side(-Dir.Y, Dir.X);
		const FVector Base(P, GroundAt(T, P.X, P.Y) + Up);
		const FVector A = Base + FVector(Side * Half, 0), B = Base - FVector(Side * Half, 0), H(0, 0, 420);
		MRMeshKit::Tube(Secs[PropMetal], A - FVector(0, 0, 60), A + H, 13.f, 13.f, 10, true);
		MRMeshKit::Tube(Secs[PropMetal], B - FVector(0, 0, 60), B + H, 13.f, 13.f, 10, true);
		MRMeshKit::Bar(Secs[Colour], A + H, B + H, 18.f, 95.f);
		MRMeshKit::Bar(Secs[PropWhite], A + H - FVector(0, 0, 62), B + H - FVector(0, 0, 62), 20.f, 12.f);
	}

	void Build()
	{
		auto At = [&](double X, double Y) { return Hub + FVector2D(X, Y); };
		const FVector2D West(-1, 0);
		const FVector2D Summit = At(22000, -22500);
		constexpr double Height = 1600.0;
		Hill(Summit, 1500.0, Height);
		// The way up, at 1 in 8.
		{
			TArray<FVector2D> Up = Curve({ Summit + FVector2D(700, 0), At(29000, -22500), At(37000, -22500) }, false);
			Trail(Up, 450.0, {}, Height, 13200.0, 0.0);
		}
		// 1. The Summit line: straight down, then six tables and doubles that keep growing.
		{
			TArray<FJump> J;
			double D = 7600.0;
			for (int32 i = 0; i < 9; ++i)
			{
				const double H = 170.0 + 36.0 * i;
				J.Add({ D, i % 3 == 2 ? EJump::Double : EJump::Table, H, H * (i % 3 == 2 ? 2.7 : 3.0) });
				D += Span(J.Last()) + 1500.0 + 170.0 * i;
			}
			Trail(Curve({ Summit - FVector2D(500, 0), At(14000, -22500), At(-16000, -22500), At(-48000, -22500) }, false), 480.0, J, Height, 6200.0, 0.0);
			Gate(Summit - FVector2D(900, 0), West, Height, 520.0, PropRed);
		}
		// 2. Flow: tall banked turns all the way to the bottom, with rollers between them.
		{
			TArray<FVector2D> C{ Summit + FVector2D(-400, -500), At(17000, -26800) };
			for (int32 i = 0; i < 13; ++i) C.Add(At(12600 - i * 4600.0, i % 2 ? -26900 : -31600));
			C.Add(At(-48000, -28500));
			const TArray<FVector2D> P = Curve(C, false);
			Trail(P, 330.0, Mixed(P, 700.0, 80.0, 130.0, 5), Height, 9000.0, 270.0);
			Gate(P[10], (P[14] - P[8]).GetSafeNormal(), Height, 400.0, PropBlue);
		}
		// 3. Big air: two of the largest gaps on the map. A motorbike clears them; a pedal bike rolls round.
		{
			const TArray<FJump> J{ { 9000.0, EJump::Double, 420.0, 1500.0 }, { 17000.0, EJump::Table, 480.0, 1900.0 }, { 26000.0, EJump::Double, 540.0, 2300.0 }, { 36500.0, EJump::Table, 420.0, 1500.0 }, { 44500.0, EJump::Roller, 260.0, 2600.0 }, { 48000.0, EJump::Roller, 260.0, 2600.0 } };
			Trail(Curve({ Summit + FVector2D(-300, 500), At(18000, -18600), At(12500, -15600), At(6000, -15500), At(-20000, -15500), At(-46000, -15500) }, false), 620.0, J, Height, 7600.0, 160.0);
			Gate(Summit + FVector2D(-520, 700), FVector2D(-0.74, 0.67), Height, 520.0, PropWhite);
		}
		// Where the lines end, and the gravel road back to the climb.
		Ribbon(Secs[Gravel], { At(-49500, -31000), At(-49500, -12300), At(-26600, -12300), At(37500, -12300) }, {}, 9.f, 6.f, T);
		Ribbon(Secs[Gravel], { At(37500, -10500), At(37500, -23500) }, {}, 9.f, 7.f, T);
		Ribbon(Secs[Gravel], { At(-26600, -8600), At(-26600, -12600) }, {}, 10.f, 7.f, T);
		// 4 and 5. Two long loops over the moor, west and east.
		{
			const TArray<FVector2D> W = Curve({ At(-50500, -24000), At(-60000, -30500), At(-71000, -29000), At(-74000, -17000), At(-64000, -9500), At(-73000, -1000), At(-68000, 9500), At(-55000, 11500), At(-47000, 3000), At(-51500, -8000) }, true);
			Trail(W, 300.0, Mixed(W, 2300.0, 110.0, 210.0, 9));
			const TArray<FVector2D> E = Curve({ At(40500, -23000), At(51000, -30500), At(65000, -31000), At(74500, -20500), At(66000, -11500), At(72500, -3500), At(60000, -500), At(50500, -5500), At(40500, -4500), At(39300, -17000) }, true);
			Trail(E, 300.0, Mixed(E, 2300.0, 120.0, 240.0, 12));
		}
		// 6. Half-pipe, and timber ramps in three sizes, each with its own landing.
		HalfPipe(At(43500, -12300), At(56500, -12300), 760.0, 330.0);
		for (int32 i = 0; i < 3; ++i)
		{
			const double H = 90.0 + 75.0 * i, Y = -11000.0 + i * 1050.0;
			const FVector2D From = At(30500, Y);
			Kicker(From, West, 420.0, H);
			Kicker(From + West * (H * 2.5 + H * 3.4), West, 520.0, H, true);
		}
		// Scattered trees and boulders, kept off everything ridden.
		for (int32 i = 0; i < 420; ++i)
		{
			const FVector2D P = At(FMath::Lerp(-79000.0, 79000.0, double(Hash01(i, 3, 51))), FMath::Lerp(-36500.0, 14000.0, double(Hash01(i, 7, 52))));
			bool bClear = FVector2D::DistSquared(P, Summit) > FMath::Square(5600.0);
			const FVector2D L = P - Hub;
			if (L.X > -37500 && L.X < 11500 && L.Y > -11500) bClear = false;                      // the original park
			if (L.X > -51500 && L.X < 38500 && L.Y > -33600 && L.Y < -11000) bClear = false;      // the downhill lines
			if (L.X > 26000 && L.X < 59000 && L.Y > -15000 && L.Y < -7500) bClear = false;        // ramps and half-pipe
			for (const AMRGeoWorld::FMapLine& Line : Lines)
			{
				if (!bClear) break;
				for (const FVector2f& Q : Line.Pts) if (FVector2D::DistSquared(FVector2D(Q), P) < FMath::Square(1500.0)) { bClear = false; break; }
			}
			if (!bClear) continue;
			const float R = Hash01(i, 11, 53);
			if (R < 0.6f) Tree(Secs, T, P, 0.75f + 0.5f * R);
			else MRMeshKit::Ellipsoid(Secs[Stone], At3(T, P, 20.f + 40.f * R), FVector(90 + 130 * R, 70 + 90 * R, 60 + 70 * R), FQuat(FVector::UpVector, R * 9.f), 8, 5);
		}
	}
};
