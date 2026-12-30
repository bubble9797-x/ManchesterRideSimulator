// Standalone tests for the engine-independent riding simulation.
// Build (Windows, from a "x64 Native Tools" prompt or via Tests/SimTests/build_and_run.bat):
//   cl /std:c++17 /O2 /EHsc /I ..\..\Source\ManchesterRide\Sim SimTests.cpp ..\..\Source\ManchesterRide\Sim\*.cpp
//
// The harness mirrors what AMRRideVehicle does in Unreal: it keeps a body frame,
// samples wheel contacts with vertical rays from the hub mount points, and moves
// the body by the step result (slope-aligned when grounded, ballistic in the air).

#include "RideSim.h"
#include "TrickTracker.h"
#include "VehicleCatalog.h"
#include "GeoProjection.h"
#include "Stamina.h"
#include "RadioSynth.h"
#include "DriveBy.h"
#include "PlayMode.h"
#include "Heroes.h"
#include "Tuning.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>
#include <functional>
#include <set>
#include <string>

using namespace MRSim;

static int GFailures = 0;
static int GChecks = 0;
#define CHECK(cond, ...) do { ++GChecks; if (!(cond)) { ++GFailures; std::printf("  FAIL %s:%d: %s -- ", __FILE__, __LINE__, #cond); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

struct FGround
{
	std::function<float(float)> Height = [](float) { return 0.f; };
	std::function<ESurface(float)> Surface = [](float) { return ESurface::Asphalt; };
};

struct FHarness
{
	const FVehicleParams& P;
	FAssistSettings A;
	FEnvironment Env;
	FGround G;
	FRideState S;
	FTrickTracker Tricks;
	float X = 0.f, Z = 0.f; // rear contact (body origin) at full extension
	float Time = 0.f;
	float MaxPitch = -10.f, MinPitch = 10.f, MaxAirTime = 0.f, MaxLean = 0.f;
	bool  bEverCrashed = false, bEverAirborne = false;
	std::vector<FTrickEvent> Events;

	explicit FHarness(const FVehicleParams& InP) : P(InP)
	{
		FRideSimulator::InitState(P, S);
		Z = G.Height(0.f);
	}

	void MountPositions(float& RX, float& RZ, float& FX, float& FZ) const
	{
		const float Gp = S.GroundPitch;
		const float Wp = FRideSimulator::BodyWorldPitch(S);
		// Base (ground aligned) contact points
		const float BaseRX = X, BaseRZ = Z;
		const float BaseFX = X + std::cos(Gp) * P.Wheelbase, BaseFZ = Z + std::sin(Gp) * P.Wheelbase;
		float PivX, PivZ, CRX, CRZ, CFX, CFZ;
		if (S.Pitch >= 0.f)
		{
			PivX = BaseRX; PivZ = BaseRZ;
			CRX = PivX; CRZ = PivZ;
			CFX = PivX + std::cos(Wp) * P.Wheelbase; CFZ = PivZ + std::sin(Wp) * P.Wheelbase;
		}
		else
		{
			PivX = BaseFX; PivZ = BaseFZ;
			CFX = PivX; CFZ = PivZ;
			CRX = PivX - std::cos(Wp) * P.Wheelbase; CRZ = PivZ - std::sin(Wp) * P.Wheelbase;
		}
		// Mount = contact + body up * rest length
		RX = CRX - std::sin(Wp) * P.Rear.RestLength;  RZ = CRZ + std::cos(Wp) * P.Rear.RestLength;
		FX = CFX - std::sin(Wp) * P.Front.RestLength; FZ = CFZ + std::cos(Wp) * P.Front.RestLength;
	}

	FWheelContact Trace(float MX, float MZ, float MaxDist) const
	{
		FWheelContact C;
		const float H = G.Height(MX);
		const float D = MZ - H;
		C.bHit = D >= -0.5f && D <= MaxDist;
		C.Distance = std::max(0.f, D);
		const float Slope = (G.Height(MX + 0.05f) - G.Height(MX - 0.05f)) / 0.1f;
		C.NormalZ = 1.f / std::sqrt(1.f + Slope * Slope);
		C.Surface = G.Surface(MX);
		return C;
	}

	void Step(const FRiderInput& In, float Dt = 1.f / 120.f)
	{
		float RX, RZ, FX, FZ;
		MountPositions(RX, RZ, FX, FZ);
		const FWheelContact CR = Trace(RX, RZ, P.Rear.RestLength + 0.05f);
		const FWheelContact CF = Trace(FX, FZ, P.Front.RestLength + 0.05f);
		// Slope from the ground normals under the wheels that are actually touching
		// (the Unreal pawn does the same with its trace hit normals).
		auto SlopeAt = [this](float SX) { return std::atan((G.Height(SX + 0.05f) - G.Height(SX - 0.05f)) / 0.1f); };
		if (CR.bHit && CF.bHit) Env.SlopePitch = std::atan2(G.Height(FX) - G.Height(RX), std::max(0.1f, FX - RX));
		else if (CR.bHit) Env.SlopePitch = SlopeAt(RX);
		else if (CF.bHit) Env.SlopePitch = SlopeAt(FX);
		Env.bDrop = false;
		if (CR.bHit != CF.bHit && (CR.bHit ? FZ - G.Height(FX) - P.Front.RestLength : RZ - G.Height(RX) - P.Rear.RestLength) < 0.6f)
		{
			Env.bDrop = true;
			Env.DropPitch = std::atan2(G.Height(FX) - G.Height(RX), std::max(0.1f, FX - RX));
		}
		const FStepResult R = FRideSimulator::Step(P, A, In, CF, CR, Env, S, Dt);
		if (R.bTipFront) Z -= R.Tip * P.Wheelbase; // here the body turns about the rear contact
		if (!S.bAirborne && !R.bLanded)
		{
			X += R.Forward * std::cos(S.GroundPitch);
			Z += R.Forward * std::sin(S.GroundPitch) + R.Up;
		}
		else
		{
			X += R.Forward;
			Z += R.Up;
		}
		// Never sink through the ground (the Unreal pawn uses a swept collision box for this)
		// (origin is the contact point at full extension, so it legitimately sits up to
		// one suspension travel below the surface when compressed)
		const float Floor = std::min(G.Height(X), G.Height(X + P.Wheelbase)) - 1.5f * std::max(P.Front.Travel, P.Rear.Travel);
		if (Z < Floor) { Z = Floor; S.VerticalSpeed = std::max(S.VerticalSpeed, 0.f); }

		Tricks.Update(P, S, In, R, Dt);
		for (auto& E : Tricks.ConsumeEvents()) Events.push_back(E);
		Time += Dt;
		MaxPitch = std::max(MaxPitch, S.Pitch);
		MinPitch = std::min(MinPitch, S.Pitch);
		MaxAirTime = std::max(MaxAirTime, S.AirTime);
		MaxLean = std::max(MaxLean, std::fabs(S.Lean));
		bEverCrashed |= S.bCrashed;
		bEverAirborne |= S.bAirborne;
	}

	void Run(float Seconds, const FRiderInput& In)
	{
		const int N = static_cast<int>(Seconds * 120.f);
		for (int i = 0; i < N; ++i) Step(In);
	}

	// Launch at a given speed by settling at rest then setting speed (like a respawn).
	void Launch(float Speed)
	{
		Run(1.0f, FRiderInput());
		S.Speed = Speed;
	}

	/** How far each wheel hangs above the ground under it (m). */
	void Gaps(float& Rear, float& Front) const
	{
		float RX, RZ, FX, FZ;
		MountPositions(RX, RZ, FX, FZ);
		Rear = std::max(0.f, RZ - G.Height(RX) - P.Rear.RestLength);
		Front = std::max(0.f, FZ - G.Height(FX) - P.Front.RestLength);
	}

	bool HasEvent(ETrick T) const
	{
		for (auto& E : Events) if (E.Trick == T) return true;
		return false;
	}
};

static const FVehicleParams& V(const char* Id)
{
	const FVehicleEntry* E = FVehicleCatalog::Find(Id);
	if (!E) { std::printf("missing vehicle %s\n", Id); std::exit(2); }
	return E->Params;
}

static bool Finite(const FRideState& S)
{
	return std::isfinite(S.Speed) && std::isfinite(S.Pitch) && std::isfinite(S.Lean) && std::isfinite(S.VerticalSpeed);
}

#include "RideCondition.h"
#include "TrafficRules.h"
#include "TramSchedule.h"
#include "SignalPlan.h"
static void TestRest()
{
	std::printf("[rest] e-bike settles on its suspension\n");
	FHarness H(V("ebike_fullsus"));
	H.Run(3.f, FRiderInput());
	const float Sag = H.S.CompressionFront / H.P.Front.Travel;
	CHECK(!H.S.bAirborne && H.S.bFrontGrounded && H.S.bRearGrounded, "grounded F=%d R=%d", H.S.bFrontGrounded, H.S.bRearGrounded);
	CHECK(std::fabs(H.S.Speed) < 0.01f, "speed %.3f", H.S.Speed);
	CHECK(Sag > 0.15f && Sag < 0.40f, "front sag %.2f", Sag);
	CHECK(std::fabs(H.S.VerticalSpeed) < 0.05f, "vz %.3f", H.S.VerticalSpeed);
	CHECK(!H.bEverCrashed, "crashed");
}

static void TestKerbs()
{
	std::printf("[kerbs] stopping half way off a kerb, and riding on and off one, leaves no wheel in the air\n");
	for (const char* Id : { "ebike_fullsus", "bmx_street", "moto_sport1000", "escooter_commuter" })
	{
		// Front wheel over the edge, and stopped there.
		FHarness Half(V(Id));
		Half.Run(1.f, FRiderInput());
		const float Edge = Half.X + Half.P.Wheelbase * 0.6f;
		Half.G.Height = [Edge](float X) { return X < Edge ? 0.f : -0.16f; };
		Half.Run(2.f, FRiderInput());
		float Rear = 0.f, Front = 0.f;
		Half.Gaps(Rear, Front);
		CHECK(Front < 0.02f && Rear < 0.02f, "%s stopped off a kerb: front %.2f m, rear %.2f m in the air", Id, Front, Rear);
		CHECK(!Half.bEverCrashed && Finite(Half.S), "%s crashed at a kerb", Id);
		for (const float Speed : { 2.f, 5.f, 10.f })
			for (const float Rise : { -0.16f, -0.12f, 0.12f, 0.16f })
			{
				FHarness H(V(Id));
				H.G.Height = [Rise](float X) { return X < 4.f ? 0.f : X < 4.08f ? Rise * (X - 4.f) / 0.08f : Rise; };
				H.Launch(Speed);
				float Longest = 0.f, Hung = 0.f;
				for (int i = 0; i < 480; ++i)
				{
					H.S.Speed = std::max(H.S.Speed, H.S.bCrashed ? 0.f : Speed * 0.9f);
					H.Step(FRiderInput());
					H.Gaps(Rear, Front);
					Hung = std::max(Rear, Front) > 0.04f ? Hung + 1.f / 120.f : 0.f;
					Longest = std::max(Longest, Hung);
				}
				CHECK(!H.bEverCrashed && Finite(H.S), "%s crashed on a %.2f m kerb at %.0f m/s", Id, Rise, Speed);
				// A hop up a 16 cm ledge takes about half a second at speed. What must not happen is a bike that stays up.
				CHECK(Longest < 0.55f, "%s hung %.2f s over a %.2f m kerb at %.0f m/s", Id, Longest, Rise, Speed);
				CHECK(std::fabs(H.S.Pitch) < 0.03f && !H.S.bAirborne, "%s not level after a %.2f m kerb at %.0f m/s: pitch %.2f", Id, Rise, Speed, H.S.Pitch);
			}
	}
}

static void TestReverse()
{
	std::printf("[reverse] holding reverse from a standstill backs up at walking pace, stays upright\n");
	for (const char* Id : { "ebike_hardtail", "bmx_street", "moto_sport1000", "escooter_commuter" })
	{
		FHarness H(V(Id));
		H.Run(1.f, FRiderInput());
		FRiderInput In; In.Reverse = 1.f;
		H.Run(4.f, In);
		std::printf("    %-18s speed %.2f m/s\n", Id, H.S.Speed);
		CHECK(H.S.Speed < -0.8f && H.S.Speed > -2.2f, "%s reverse speed %.2f", Id, H.S.Speed);
		CHECK(!H.bEverCrashed && Finite(H.S), "%s crashed while reversing", Id);
		H.Run(3.f, FRiderInput()); // let go: rolls to a stop
		CHECK(std::fabs(H.S.Speed) < 0.3f, "%s still moving %.2f after releasing reverse", Id, H.S.Speed);
	}
}

static void TestEBikeAssist()
{
	std::printf("[ebike] pedal assist cuts out at 15.5 mph, battery drains\n");
	FHarness H(V("ebike_commuter"));
	FRiderInput In; In.Throttle = 1.f; In.AssistLevel = 3;
	H.Run(4.f, In);
	const float At4 = H.S.Speed;
	H.Run(26.f, In);
	std::printf("    speed after 4 s %.2f m/s, after 30 s %.2f m/s (%.1f mph), battery %.1f Wh\n", At4, H.S.Speed, H.S.Speed * 2.237f, H.S.BatteryWh);
	CHECK(At4 > 4.5f, "assist should give brisk acceleration, got %.2f", At4);
	CHECK(H.S.Speed > 6.5f && H.S.Speed < 10.f, "cruise %.2f", H.S.Speed);
	CHECK(H.S.BatteryWh < H.P.Powertrain.BatteryWh, "battery not drained");

	FHarness NoAssist(V("ebike_commuter"));
	FRiderInput Eco = In; Eco.AssistLevel = 0;
	NoAssist.Run(4.f, Eco);
	CHECK(NoAssist.S.Speed < At4, "eco %.2f should be slower than turbo %.2f", NoAssist.S.Speed, At4);
}

static void TestBraking()
{
	std::printf("[brakes] stopping distance and surfaces\n");
	auto StopDist = [](const char* Id, ESurface Surf, float Wet, float V0) {
		FHarness H(V(Id));
		H.G.Surface = [Surf](float) { return Surf; };
		H.Env.Wetness = Wet;
		H.Launch(V0);
		const float X0 = H.X;
		FRiderInput In; In.FrontBrake = 1.f; In.RearBrake = 1.f;
		for (int i = 0; i < 120 * 10 && H.S.Speed > 0.05f; ++i) H.Step(In);
		return H.X - X0;
	};
	const float Dry = StopDist("mtb_trail", ESurface::Asphalt, 0.f, 8.f);
	const float Wet = StopDist("mtb_trail", ESurface::Asphalt, 1.f, 8.f);
	const float Grass = StopDist("mtb_trail", ESurface::Grass, 0.f, 8.f);
	const float Mud = StopDist("road_bike", ESurface::Mud, 0.f, 8.f);
	std::printf("    MTB 8 m/s: dry %.2f m, wet %.2f m, grass %.2f m; road bike in mud %.2f m\n", Dry, Wet, Grass, Mud);
	CHECK(Dry > 3.f && Dry < 9.f, "dry %.2f", Dry);
	CHECK(Wet > Dry * 1.1f, "wet %.2f vs dry %.2f", Wet, Dry);
	CHECK(Grass > Dry * 1.2f, "grass %.2f vs dry %.2f", Grass, Dry);
	CHECK(Mud > Grass, "mud on slicks %.2f should be worst", Mud);

	CHECK(SurfaceGrip(ESurface::Asphalt, ETyre::Road, 0.f) > SurfaceGrip(ESurface::Asphalt, ETyre::Road, 1.f), "wet grip");
	CHECK(SurfaceGrip(ESurface::Mud, ETyre::Motocross, 0.f) > SurfaceGrip(ESurface::Mud, ETyre::Road, 0.f), "tyre affinity");
}

static void TestCasualWheelie()
{
	std::printf("[wheelie] casual assist: hold the button and ride it out\n");
	for (const char* Id : { "bmx_street", "mtb_trail", "ebike_hardtail", "dirt_mx250", "moto_naked700", "escooter_performance" })
	{
		FHarness H(V(Id));
		H.A.WheelieAssist = EWheelieAssist::Casual;
		H.Launch(5.f);
		FRiderInput In; In.Throttle = 0.35f; In.bWheelie = true;
		int InWheelie = 0, Samples = 0;
		for (int i = 0; i < 120 * 6; ++i)
		{
			H.Step(In);
			if (H.Time > 3.0f) { ++Samples; if (H.Tricks.IsWheelieActive()) ++InWheelie; }
		}
		const float Bp = WheelieBalanceAngle(H.P);
		const float HeldPitch = H.S.Pitch;
		FRiderInput Release; Release.Throttle = 0.2f;
		H.Run(3.f, Release);
		const float Frac = Samples ? static_cast<float>(InWheelie) / Samples : 0.f;
		std::printf("    %-22s balance pt %.2f rad, held at %.2f, in wheelie %.0f%%, crashed=%d, events=%zu\n",
			Id, Bp, HeldPitch, Frac * 100.f, H.bEverCrashed, H.Events.size());
		CHECK(!H.bEverCrashed, "%s crashed in casual mode", Id);
		CHECK(Frac > 0.9f, "%s only %.0f%% wheelie", Id, Frac * 100.f);
		CHECK(H.S.Pitch < 0.05f, "%s nose should come down on release (pitch %.2f)", Id, H.S.Pitch);
		CHECK(H.HasEvent(ETrick::Wheelie), "%s no wheelie scored", Id);
	}
	FHarness B(V("bmx_street"));
	B.Launch(4.f);
	FRiderInput Manual; Manual.bWheelie = true;
	B.Run(2.f, Manual);
	B.Run(2.f, FRiderInput());
	CHECK(B.HasEvent(ETrick::Manual), "unpowered BMX wheelie should score as a manual");
}

static void TestRealisticWheelie()
{
	std::printf("[wheelie] realistic: throttle wheelies on powerful bikes, loop-outs possible\n");
	FHarness Sport(V("moto_sport1000"));
	Sport.A.WheelieAssist = EWheelieAssist::Realistic;
	Sport.A.bAutoClutch = true;
	Sport.Launch(4.f);
	FRiderInput Full; Full.Throttle = 1.f; Full.Balance = 0.5f;
	Sport.Run(5.f, Full);
	std::printf("    RR1000 full throttle: max pitch %.2f rad, crashed=%d, speed %.1f m/s gear %d rpm %.0f\n",
		Sport.MaxPitch, Sport.bEverCrashed, Sport.S.Speed, Sport.S.Gear, Sport.S.EngineRpm);
	CHECK(Sport.MaxPitch > 0.15f, "superbike should lift the front under full throttle");

	FHarness Commuter(V("moto_commuter125"));
	Commuter.A.WheelieAssist = EWheelieAssist::Realistic;
	Commuter.Launch(4.f);
	Commuter.Run(4.f, Full);
	std::printf("    125 commuter full throttle: max pitch %.2f rad\n", Commuter.MaxPitch);
	CHECK(Commuter.MaxPitch < 0.05f, "125 should not power-wheelie without a clutch dump");

	// Clutch dump on the 125: rev it with the clutch in, then drop the clutch.
	FHarness Dump(V("moto_commuter125"));
	Dump.A.WheelieAssist = EWheelieAssist::Realistic;
	Dump.A.bAutoClutch = false;
	Dump.Launch(3.f);
	FRiderInput Rev; Rev.Throttle = 1.f; Rev.Clutch = 1.f; Rev.Balance = 1.f; Rev.bWheelie = true;
	Dump.Run(0.6f, Rev);
	FRiderInput Drop = Rev; Drop.Clutch = 0.f;
	Dump.Run(0.8f, Drop);
	std::printf("    125 clutch dump + weight back: max pitch %.2f rad\n", Dump.MaxPitch);
	CHECK(Dump.MaxPitch > 0.05f, "clutch dump should pop the front");

	FHarness Loop(V("bmx_street"));
	Loop.A.WheelieAssist = EWheelieAssist::Realistic;
	Loop.Launch(4.f);
	FRiderInput Yank; Yank.bWheelie = true; Yank.Balance = 1.f; Yank.Throttle = 1.f;
	Loop.Run(3.f, Yank);
	std::printf("    BMX realistic over-pull: crashed=%d max pitch %.2f\n", Loop.bEverCrashed, Loop.MaxPitch);
	CHECK(Loop.bEverCrashed, "over-pulling a BMX in realistic mode should loop out");

	FHarness Safe(V("bmx_street"));
	Safe.A.WheelieAssist = EWheelieAssist::Casual;
	Safe.Launch(4.f);
	Safe.Run(3.f, Yank);
	CHECK(!Safe.bEverCrashed, "casual mode must prevent loop-outs");
	FVehicleParams GuardParams = V("moto_sport1000");
	GuardParams.bRearFender = true;
	FHarness Guard(GuardParams);
	Guard.A.WheelieAssist = EWheelieAssist::Realistic;
	Guard.Launch(8.f);
	Guard.Run(4.f, Yank);
	CHECK(!Guard.bEverCrashed && Guard.MaxPitch > 1.f, "guard supports sustained scrape");
	Guard.Run(1.f, FRiderInput{});
	CHECK(!Guard.bEverCrashed, "scrape release stays upright");
	for (const auto& Bike : FVehicleCatalog::All())
	{
		if (!Bike.Params.bRearFender) continue;
		FHarness Auto(Bike.Params);
		Auto.Launch(8.f);
		FRiderInput Held; Held.bWheelie=true; Held.Throttle=.35f;
		Auto.Run(4.f,Held);
		CHECK(!Auto.bEverCrashed && Auto.S.bScraping, "%s button-only scrape", Bike.Id.c_str());
		Auto.Run(1.f,FRiderInput{});
		CHECK(!Auto.bEverCrashed && !Auto.S.bScraping && Auto.S.Pitch<.12f, "%s release", Bike.Id.c_str());
		FHarness Ride(Bike.Params);
		Ride.A.WheelieAssist = EWheelieAssist::Realistic;
		Ride.Launch(8.f);
		Ride.Run(3.f,Yank);
		Ride.Run(1.f,FRiderInput{});
		if (Ride.bEverCrashed || Ride.MaxPitch < 1.f) std::printf("guard failure %s\n", Bike.Id.c_str());
		CHECK(!Ride.bEverCrashed && Ride.MaxPitch >= 1.f, "catalogue scrape and release");
	}
}

static void TestStoppie()
{
	std::printf("[stoppie] hard front brake lifts the rear on a motocross bike\n");
	FHarness H(V("dirt_mx250"));
	H.A.WheelieAssist = EWheelieAssist::Balanced;
	H.A.bABS = true;
	H.Launch(12.f);
	FRiderInput In; In.FrontBrake = 1.f; In.Balance = -1.f;
	for (int i = 0; i < 120 * 4 && H.S.Speed > 0.1f; ++i) H.Step(In);
	std::printf("    min pitch %.2f rad, crashed=%d\n", H.MinPitch, H.bEverCrashed);
	CHECK(H.MinPitch < -0.05f, "expected a stoppie");
}

static void TestJumpAndHop()
{
	std::printf("[air] ramp jump and bunny hop\n");
	FHarness H(V("bmx_street"));
	H.A.WheelieAssist = EWheelieAssist::Casual;
	// Kicker: flat, 1.2 m rise over 2.5 m starting at x = 15, then a drop back to 0
	H.G.Height = [](float X) { return (X > 15.f && X < 17.5f) ? (X - 15.f) * 0.48f : 0.f; };
	H.Launch(8.5f);
	FRiderInput Coast;
	H.Run(5.f, Coast);
	std::printf("    kicker: max air %.2f s, crashed=%d, x=%.1f, events=%zu\n", H.MaxAirTime, H.bEverCrashed, H.X, H.Events.size());
	for (auto& E : H.Events) std::printf("      %s (+%d)\n", E.Label.c_str(), E.Points);
	CHECK(H.MaxAirTime > 0.4f, "should get air off the kicker");
	CHECK(!H.bEverCrashed, "casual landing assist should land it");
	CHECK(H.HasEvent(ETrick::Air), "air should score");

	FHarness Hop(V("bmx_street"));
	Hop.Launch(4.f);
	FRiderInput Press; Press.bHop = true;
	Hop.Run(0.2f, Press);
	Hop.Run(2.f, FRiderInput());
	std::printf("    bunny hop: air %.2f s, crashed=%d\n", Hop.MaxAirTime, Hop.bEverCrashed);
	CHECK(Hop.MaxAirTime > 0.3f, "hop air time %.2f", Hop.MaxAirTime);
	CHECK(!Hop.bEverCrashed, "hop crashed");
	CHECK(Hop.HasEvent(ETrick::BunnyHop), "hop not scored");

	FHarness Scoot(V("escooter_commuter"));
	Scoot.Launch(5.f);
	Scoot.Run(0.2f, Press);
	Scoot.Run(2.f, FRiderInput());
	CHECK(Scoot.MaxAirTime < Hop.MaxAirTime, "scooter hop should be smaller than BMX");

	FHarness Spin(V("bmx_street"));
	Spin.A.WheelieAssist = EWheelieAssist::Casual;
	Spin.G.Height = [](float X) { return (X > 15.f && X < 18.f) ? (X - 15.f) * 0.6f : 0.f; };
	Spin.Launch(10.f);
	FRiderInput Turn; Turn.Steer = 1.f;
	for (int i = 0; i < 120 * 6; ++i) Spin.Step(Spin.S.bAirborne ? Turn : Coast);
	std::printf("    kicker with spin input: events=%zu crashed=%d\n", Spin.Events.size(), Spin.bEverCrashed);
	for (auto& E : Spin.Events) std::printf("      %s (+%d)\n", E.Label.c_str(), E.Points);
}

static void TestCornering()
{
	std::printf("[corner] lean and yaw follow steering; grip limit\n");
	FHarness H(V("moto_naked700"));
	H.Launch(15.f);
	FRiderInput In; In.Steer = 0.4f; In.Throttle = 0.25f;
	H.Run(3.f, In);
	std::printf("    naked 15 m/s steer 0.4: lean %.2f rad yaw rate %.2f rad/s crashed=%d\n", H.S.Lean, H.S.YawRate, H.bEverCrashed);
	CHECK(H.S.Lean > 0.1f && H.S.YawRate > 0.05f, "should lean into the turn");
	CHECK(!H.bEverCrashed, "crashed in a moderate turn");

	FHarness Wet(V("road_bike"));
	Wet.Env.Wetness = 1.f;
	Wet.G.Surface = [](float) { return ESurface::Cobbles; };
	Wet.A.WheelieAssist = EWheelieAssist::Realistic;
	Wet.Launch(9.f);
	FRiderInput Hard; Hard.Steer = 1.f;
	Wet.Run(2.f, Hard);
	std::printf("    road bike on wet cobbles full lock at 9 m/s: crashed=%d\n", Wet.bEverCrashed);
}

static void TestSlide()
{
	std::printf("[slide] rear brake skid + steer on dirt\n");
	FHarness H(V("dirt_mx250"));
	H.G.Surface = [](float) { return ESurface::Dirt; };
	H.Launch(11.f);
	FRiderInput In; In.RearBrake = 1.f; In.Steer = 0.6f; In.Throttle = 0.f;
	float MaxLat = 0.f;
	for (int i = 0; i < 120 * 2; ++i) { H.Step(In); MaxLat = std::max(MaxLat, std::fabs(H.S.LateralSpeed)); }
	H.Run(3.f, FRiderInput());
	std::printf("    max lateral %.2f m/s, events=%zu\n", MaxLat, H.Events.size());
	CHECK(MaxLat > 1.f, "rear should step out");
	CHECK(H.HasEvent(ETrick::Slide), "slide not scored");
}

static void TestWholeCatalogue()
{
	std::printf("[catalogue] every vehicle: stable at rest, accelerates, no NaNs\n");
	std::printf("    %-22s %-17s %6s %8s %8s %6s\n", "id", "category", "mass", "v@10s", "v@40s", "sag");
	size_t Index = 0;
	for (const FVehicleEntry& E : FVehicleCatalog::All())
	{
		const bool bTuned = Index++ < 17; // print the hand-tuned reference vehicles; the generated lineup only on failure
		FHarness H(E.Params);
		H.Run(2.f, FRiderInput());
		const float Sag = E.Params.Front.Travel > 0.f ? H.S.CompressionFront / E.Params.Front.Travel : 0.f;
		const bool bRestOk = !H.S.bAirborne && std::fabs(H.S.Speed) < 0.01f;
		FRiderInput In; In.Throttle = 1.f; In.AssistLevel = 3;
		H.A.bAutoShift = true;
		H.Run(10.f, In);
		const float V10 = H.S.Speed;
		H.Run(30.f, In);
		const bool bBad = !bRestOk || !Finite(H.S) || H.S.Speed <= 4.f || H.S.Speed > E.Params.TopSpeed + 0.5f || H.bEverCrashed;
		if (bTuned || bBad)
			std::printf("    %-22s %-17s %6.0f %6.1f mph %6.1f mph %5.2f%s\n", E.Id.c_str(), FVehicleCatalog::CategoryName(E.Params.Category),
				E.Params.Mass, V10 * 2.237f, H.S.Speed * 2.237f, Sag, H.bEverCrashed ? "  CRASHED" : "");
		CHECK(bRestOk, "%s not stable at rest", E.Id.c_str());
		CHECK(Finite(H.S), "%s NaN state", E.Id.c_str());
		CHECK(H.S.Speed > 4.f, "%s too slow %.2f", E.Id.c_str(), H.S.Speed);
		CHECK(H.S.Speed <= E.Params.TopSpeed + 0.5f, "%s exceeds governor", E.Id.c_str());
		CHECK(!H.bEverCrashed, "%s crashed while accelerating in a straight line", E.Id.c_str());
	}
}

static void TestLineup()
{
	std::printf("[lineup] hundreds of vehicles, unique ids/names, every one holds a casual wheelie\n");
	const auto& All = FVehicleCatalog::All();
	int PerCat[8] = {};
	std::vector<std::string> Ids, Names;
	for (const FVehicleEntry& E : All)
	{
		Ids.push_back(E.Id); Names.push_back(E.DisplayName);
		++PerCat[static_cast<int>(E.Params.Category)];
	}
	std::sort(Ids.begin(), Ids.end()); std::sort(Names.begin(), Names.end());
	CHECK(std::adjacent_find(Ids.begin(), Ids.end()) == Ids.end(), "duplicate vehicle id");
	CHECK(std::adjacent_find(Names.begin(), Names.end()) == Names.end(), "duplicate vehicle name");
	CHECK(All.size() >= 400, "only %zu vehicles", All.size());
	std::printf("    %zu vehicles:", All.size());
	for (int c = 0; c < 8; ++c)
	{
		std::printf(" %s %d%s", FVehicleCatalog::CategoryName(static_cast<EVehicleCategory>(c)), PerCat[c], c < 7 ? "," : "\n");
		CHECK(PerCat[c] >= 20, "category %d has only %d vehicles", c, PerCat[c]);
	}

	int Failed = 0;
	for (const FVehicleEntry& E : All)
	{
		FHarness H(E.Params);
		H.A.WheelieAssist = EWheelieAssist::Casual;
		H.Launch(std::min(5.f, E.Params.TopSpeed * 0.6f));
		FRiderInput In; In.Throttle = 0.35f; In.bWheelie = true;
		int InWheelie = 0, Samples = 0;
		for (int i = 0; i < 120 * 6; ++i)
		{
			H.Step(In);
			if (H.Time > 3.0f) { ++Samples; if (H.Tricks.IsWheelieActive()) ++InWheelie; }
		}
		FRiderInput Release; Release.Throttle = 0.2f;
		H.Run(3.f, Release);
		const float Frac = Samples ? static_cast<float>(InWheelie) / Samples : 0.f;
		const bool Ok = !H.bEverCrashed && Frac > 0.9f && H.S.Pitch < 0.05f && Finite(H.S);
		if (!Ok)
		{
			++Failed;
			std::printf("    FAIL %-34s wheelie %3.0f%% crashed=%d pitch after release %.2f\n", E.Id.c_str(), Frac * 100.f, H.bEverCrashed, H.S.Pitch);
		}
	}
	CHECK(Failed == 0, "%d vehicles failed the casual wheelie check", Failed);
}

static void TestDeterminism()
{
	std::printf("[determinism] identical inputs give identical state (needed for net replay)\n");
	auto Run = []() {
		FHarness H(V("ebike_fullsus"));
		H.G.Height = [](float X) { return 0.3f * std::sin(X * 0.4f); };
		for (int i = 0; i < 1200; ++i)
		{
			FRiderInput In; In.Throttle = 0.6f + 0.4f * std::sin(i * 0.01f); In.Steer = std::sin(i * 0.02f) * 0.5f; In.bWheelie = (i / 200) % 2 == 0;
			H.Step(In);
		}
		return H.S;
	};
	const FRideState A = Run(), B = Run();
	CHECK(A.Speed == B.Speed && A.Pitch == B.Pitch && A.Lean == B.Lean && A.BatteryWh == B.BatteryWh, "non-deterministic");
}

static void TestGeo()
{
	std::printf("[geo] C++ projection matches the pipeline (Tools/geo_pipeline/geo.mjs)\n");
	const MRGeo::FEastNorth O = MRGeo::ToLocal({ MRGeo::OriginLat, MRGeo::OriginLon });
	CHECK(std::fabs(O.East) < 1e-6 && std::fabs(O.North) < 1e-6, "origin %.6f %.6f", O.East, O.North);
	// Reference printed by `node test_geo.mjs`: Piccadilly Gardens east=522.4793 north=181.4402
	const MRGeo::FEastNorth P = MRGeo::ToLocal({ 53.48099, -2.23697 });
	CHECK(std::fabs(P.East - 522.4793) < 0.001 && std::fabs(P.North - 181.4402) < 0.001, "Piccadilly %.4f %.4f", P.East, P.North);
	const MRGeo::FEastNorth W = MRGeo::ToLocal({ 53.54490, -2.63130 }); // Wigan
	const MRGeo::FLatLon Back = MRGeo::ToLatLon(W);
	CHECK(std::fabs(Back.Lat - 53.54490) < 1e-7 && std::fabs(Back.Lon + 2.63130) < 1e-7, "round trip %.8f %.8f", Back.Lat, Back.Lon);
	double UX, UY;
	MRGeo::LocalToUnreal(P, UX, UY);
	CHECK(UX > 0 && UY < 0, "Unreal axes: east = +X, north = -Y");
}

static void TestStamina()
{
	FStamina S;
	for(int I=0;I<600;++I) S.Tick(.5f,.1f);
	CHECK(S.Level==1 && S.CanSprint(),"steady riding never tires");
	for(int I=0;I<100;++I) S.Tick(1.f,.1f);
	CHECK(S.Level>.5f && S.Level<.75f && S.Power()==1.f,"ten hard seconds %.2f",S.Level);
	for(int I=0;I<300;++I) S.Tick(1.3f,.1f);
	CHECK(S.Level==0 && S.Winded && !S.CanSprint() && std::fabs(S.Power()-.55f)<.001f,"exhausted");
	S.Tick(0,1.f);
	CHECK(S.Level>0 && !S.CanSprint(),"still winded");
	for(int I=0;I<100;++I) S.Tick(0,.1f);
	CHECK(S.CanSprint() && S.Power()>.99f,"recovers at rest %.2f",S.Level);
	S.Tick(5,-1.f);
	CHECK(S.Level<=1 && S.Level>0,"bad delta ignored");
	auto Pedal=V("bmx_street"); auto Moto=Pedal;
	Pedal.Powertrain.Type=EPowertrain::Pedal; Moto.Powertrain.Type=EPowertrain::Combustion;
	FLocalRide Tired; Tired.Legs=.6f;
	FRiderInput A,B; A.Throttle=B.Throttle=1;
	Tired.Apply(Pedal,A); Tired.Apply(Moto,B);
	CHECK(std::fabs(A.Throttle-.6f)<.001f && B.Throttle==1,"only leg-powered vehicles tire");
}

static void TestLooseParts()
{
	using namespace MRSim;
	FPartWear W;
	for (int P=0;P<int(EPanel::Count);++P) CHECK(!W.Loose(EPanel(P)), "part %d fell off a new bike", P);
	CHECK(Soreness(0)==0 && Soreness(100)==1 && Soreness(6)<Soreness(12), "soreness");
	CHECK(NurseArm(1,0,0)==1 && NurseArm(1,5,0)==0 && NurseArm(1,0,.5f)==0 && NurseArm(.2f,0,0)==0, "a hurt arm still rides and brakes");
	W=FPartWear::Legacy(1);
	CHECK(W.Loose(EPanel::Mirror,1) && W.Loose(EPanel::Plate) && W.Loose(EPanel::Screen) && W.Loose(EPanel::Indicator,-1), "wrecked bike kept its small parts");
	CHECK(!W.Loose(EPanel::Tank) && !W.Loose(EPanel::Exhaust) && !W.Loose(EPanel::Lever,1), "a structural part came off");
	CHECK(WalkStep(1,0,0).Ahead==0 && WalkStep(1,0,0).Lift==0, "feet move while standing still");
	CHECK(WalkStep(0,2,0).Ahead>.9f && WalkStep(0,2,1).Ahead<.6f && WalkStep(0,2,1).Ahead>.4f, "a sore leg takes shorter steps");
	CHECK(WalkStep(4.71f,2,0).Lift>.9f && WalkStep(4.71f,2,1).Lift<.4f && WalkStep(1.57f,2,0).Lift==0, "feet lift only on the way forward");
	CHECK(FootGait(1.4f).Run==0 && FootGait(5.6f).Run==1 && FootGait(5.6f).Stride>FootGait(1.4f).Stride*1.8f, "running needs longer strides");
	CHECK(FootSpeed(true,false)>5 && FootSpeed(true,true)==FootSpeed(false,false), "a winded rider cannot sprint");
	FFootJump Leap; Leap.Start(); float Peak=0, Aloft=0; bool Down=false;
	while (!Down && Aloft<5) { Down=Leap.Tick(1/60.f,1,0); Peak=std::max(Peak,Leap.Height); Aloft+=1/60.f; }
	CHECK(Down && Peak>.7f && Peak<1.f && Aloft>.7f && Aloft<1.f && Leap.Height==0 && Leap.Landed==0, "jump %.2f m for %.2f s", Peak, Aloft);
	FFootJump Drop; Drop.Start(); Aloft=0; while (!Drop.Tick(1/60.f,1,-3) && Aloft<5) Aloft+=1/60.f;
	CHECK(Drop.Height==-3 && Aloft>1.2f && Aloft<1.6f, "a jump off a ledge lands below it");
	CHECK(LampOutput(0)==1 && LampOutput(.7f)>0 && LampOutput(.7f)<1 && LampOutput(1)==0, "headlight dims, then fails");
	FPartWear Nose; Nose.Front=1;
	CHECK(Nose.Panel(EPanel::Wheel,1)==1 && Nose.Panel(EPanel::Wheel,-1)==0, "a front impact buckles only the front wheel");
	CHECK(Nose.Panel(EPanel::Bars,1)>.5f && !Nose.Loose(EPanel::Bars,1) && !W.Loose(EPanel::Wheel,1), "bars bend but stay on");
	CHECK(TyreUse(0,false,false,60)==0 && TyreUse(20,false,false,60)<.001f, "tyres wear while parked or too fast when riding");
	CHECK(TyreUse(0,false,true,300)>.9f && TyreUse(10,true,false,1)>TyreUse(10,false,false,1)*50, "sliding must cost tread");
	FVehicleParams Fresh, Bald; FRiderInput Hands; FLocalRide New, Worn; Worn.Parts.Tyre=1;
	New.Apply(Fresh,Hands); Worn.Apply(Bald,Hands);
	CHECK(Bald.TyreGrip<Fresh.TyreGrip*.85f && Bald.TyreGrip>Fresh.TyreGrip*.75f, "worn tyre grip %.2f of %.2f", Bald.TyreGrip, Fresh.TyreGrip);
	FPartWear Left; Left.Left=1; Left.Front=.6f;
	CHECK(Left.Loose(EPanel::Mirror,-1) && !Left.Loose(EPanel::Mirror,1), "wrong mirror came off");
}

static void TestTuning()
{
	std::printf("[tuning] parts, conversion kits, and every combination stays rideable\n");
	auto Top = [](const FVehicleParams& P, bool* Bad = nullptr, float* Early = nullptr)
	{
		FHarness H(P);
		H.A.bAutoShift = true;
		FRiderInput In; In.Throttle = 1.f; In.AssistLevel = 3;
		H.Run(4.f, In);
		if (Early) *Early = H.S.Speed;
		H.Run(36.f, In);
		if (Bad) *Bad = H.bEverCrashed || !Finite(H.S) || H.S.Speed > P.TopSpeed + 0.5f;
		return H.S.Speed;
	};
	for (uint32_t C = 0; C < (1u << 15); C += 37) CHECK(FTune::FromCode(FTune::FromCode(C).Code()).Code() == FTune::FromCode(C).Code(), "code %u", C);
	FTune Wild; Wild.Power = 99; Wild.Kit = -4; Wild.Gearing = 7;
	CHECK(FTune::FromCode(Wild.Code()).Power == 3 && FTune::FromCode(Wild.Code()).Kit == 0 && FTune::FromCode(Wild.Code()).Gearing == 2, "out of range parts are clamped");

	std::set<int> Seen;
	int Kits = 0;
	for (const FVehicleEntry& E : FVehicleCatalog::All())
	{
		const FVehicleParams Same = ApplyTune(E.Params, FTune());
		CHECK(Same.Mass == E.Params.Mass && Same.TopSpeed == E.Params.TopSpeed && Same.Front.Stiffness == E.Params.Front.Stiffness && Same.LandingStrength == 1.f, "%s changed with no parts", E.Id.c_str());
		if (E.Params.Powertrain.Type != EPowertrain::Pedal)
		{
			FTune K; K.Kit = 3;
			CHECK(ApplyTune(E.Params, K).ConversionKit == 0 && ApplyTune(E.Params, K).Mass == E.Params.Mass, "%s took a bicycle kit", E.Id.c_str());
		}
		// The slow, full checks: the first four of each type cover every powertrain and frame.
		const int Cat = int(E.Params.Category);
		int Slot = 0;
		while (Slot < 4 && Seen.count(Cat * 10 + Slot)) ++Slot;
		if (Slot == 4) continue;
		Seen.insert(Cat * 10 + Slot);
		bool Bad = false;
		float Quick0 = 0, Quick1 = 0;
		const float Stock = Top(E.Params);
		FTune Full; Full.Power = Full.Suspension = Full.Tyres = Full.Brakes = Full.Weight = 3; Full.Gearing = 2;
		const float Fast = Top(ApplyTune(E.Params, Full), &Bad);
		CHECK(!Bad, "%s unsafe with every part", E.Id.c_str());
		CHECK(Fast > Stock * 1.04f, "%s no faster: %.1f to %.1f", E.Id.c_str(), Stock, Fast);
		FTune Low; Low.Gearing = 1; Low.Power = 1;
		Top(E.Params, nullptr, &Quick0); Top(ApplyTune(E.Params, Low), &Bad, &Quick1);
		CHECK(!Bad && Quick1 > Quick0, "%s no quicker off the line: %.1f to %.1f", E.Id.c_str(), Quick0, Quick1);
		if (!CanFitKit(E.Params)) continue;
		float Last = 0;
		for (int K = 1; K < int(EKit::Count); ++K)
		{
			FTune T; T.Kit = K;
			const FVehicleParams P = ApplyTune(E.Params, T);
			float Early = 0;
			const float V = Top(P, &Bad, &Early);
			CHECK(!Bad && P.ConversionKit == K, "%s kit %d unsafe", E.Id.c_str(), K);
			CHECK(Early > Quick0 || K == 1, "%s kit %d is slower away: %.1f against %.1f", E.Id.c_str(), K, Early, Quick0);
			CHECK(K < 3 || V > Last, "%s kit %d no faster than the one before", E.Id.c_str(), K);
			CHECK(K < 4 || V * 2.237f > 45.f, "%s extreme kit only reaches %.0f mph", E.Id.c_str(), V * 2.237f);
			Last = V;
			// Full throttle with the balance held must not throw a casual rider off.
			FHarness H(P);
			H.Launch(5.f);
			FRiderInput In; In.Throttle = 0.35f; In.bWheelie = true;
			H.Run(6.f, In);
			CHECK(!H.bEverCrashed && Finite(H.S), "%s kit %d loops out", E.Id.c_str(), K);
			++Kits;
		}
	}
	std::printf("    %d kit fittings ridden\n", Kits);

	// Better suspension survives a drop that throws the standard bike.
	const FVehicleEntry* Hard = FVehicleCatalog::Find("ebike_hardtail");
	CHECK(Hard != nullptr, "default bike missing");
	if (Hard)
	{
		auto Survives = [&](int Level, float Metres)
		{
			FTune T; T.Suspension = Level;
			const FVehicleParams P = ApplyTune(Hard->Params, T);
			FHarness H(P);
			H.G.Height = [Metres](float X) { return X < 12.f ? Metres : 0.f; };
			H.Z = Metres;
			H.Launch(6.f);
			FRiderInput In; In.Throttle = 0.3f;
			H.Run(5.f, In);
			return !H.bEverCrashed;
		};
		float Drop0 = 0, Drop3 = 0;
		for (float M = 0.5f; M < 8.f; M += 0.25f) { if (Survives(0, M)) Drop0 = M; if (Survives(3, M)) Drop3 = M; }
		std::printf("    biggest drop ridden out: standard %.2f m, best suspension %.2f m\n", Drop0, Drop3);
		CHECK(Drop3 > Drop0 * 1.3f, "suspension %.2f m to %.2f m", Drop0, Drop3);
	}
}

static void TestPlayModes()
{
	using namespace MRSim;
	int Combat=0;
	for (const EPlayMode M : { EPlayMode::FreeRoam, EPlayMode::TimedRoute, EPlayMode::DriveBy, EPlayMode::Online, EPlayMode::Heroes, EPlayMode::DriveByOnline })
	{
		const FPlayRules R=RulesFor(M);
		const bool Guns=M==EPlayMode::DriveBy || M==EPlayMode::DriveByOnline;
		CHECK(R.Powers==(M==EPlayMode::Heroes), "powers in mode %d", int(M));
		CHECK(R.Crowd==(M==EPlayMode::Heroes || M==EPlayMode::DriveBy), "NPC gun in mode %d", int(M));
		CHECK(!R.Crowd || !R.Dismount, "getting off in mode %d", int(M));
		CHECK(!R.Powers || (!R.Records && !R.Condition && !R.Trainer), "powers must not touch riding progress");
		Combat+=R.Combat;
		CHECK(R.Combat==Guns, "combat in mode %d", int(M));
		CHECK(!Guns || !R.Dismount, "getting off in Drive By");
		CHECK(!R.Combat || !R.Records, "combat must not write riding records");
	}
	const FPlayRules Online=RulesFor(EPlayMode::Online), Timed=RulesFor(EPlayMode::TimedRoute);
	CHECK(Combat==2, "combat modes %d", Combat);
	const FPlayRules Duel=RulesFor(EPlayMode::DriveByOnline);
	CHECK(!Duel.Trainer && !Duel.Travel && !Duel.FreeCamera && !Duel.Crowd && !Duel.Condition, "Drive By against riders allows solo systems");
	CHECK(Online.Travel, "online free roam has fast travel");
	CHECK(!Online.Trainer && !Online.FreeCamera && !Online.Condition, "online allows solo systems");
	CHECK(!Timed.Trainer && !Timed.Travel && !Timed.FreeCamera, "timed route allows shortcuts");
}

static void TestHeroes()
{
	using namespace MRHero;
	std::printf("[heroes] an even cast, fair fights and a match that ends\n");
	std::set<std::string> Names, Moves;
	int Villains = 0;
	for (int I = 0; I < Count; ++I)
	{
		const FHero& H = Hero(I);
		Villains += H.Villain;
		CHECK(Names.insert(H.Name).second, "%s twice", H.Name);
		CHECK(H.Health >= 100 && H.Speed >= 5 && H.Jump >= 2, "%s has no chance", H.Name);
		CHECK(H.Powers[0].Damage > 0 && H.Powers[0].Wait < 1, "%s has no quick attack", H.Name);
		for (const FPower& P : H.Powers) CHECK(Moves.insert(P.Name).second && P.Cost <= 100 && P.Wait > 0, "%s: %s", H.Name, P.Name);
	}
	CHECK(Villains == PerSide && Count == 2 * PerSide, "%d villains of %d", Villains, Count);

	// Everyone against everyone, standing in reach: no fight is instant or endless, nobody always wins.
	int Wins[Count] = {}, Fights = 0;
	float Quickest = 1e9f, Longest = 0;
	for (int A = 0; A < Count; ++A) for (int B = 0; B < Count; ++B)
	{
		if (Hero(A).Villain == Hero(B).Villain) continue;
		const FHero* Who[2] = { &Hero(A), &Hero(B) };
		FState S[2]; S[0].Reset(*Who[0]); S[1].Reset(*Who[1]);
		float T = 0;
		for (; T < 120 && S[0].Alive() && S[1].Alive(); T += .05f)
			for (int N = 0; N < 2; ++N)
			{
				S[N].Tick(*Who[N], .05f);
				const int P = Choose(*Who[N], S[N], 2.5f, 1);
				if (S[N].Use(*Who[N], P)) S[1 - N].Hurt(Who[N]->Powers[P].Damage);
				CHECK(S[N].Energy >= 0 && S[N].Energy <= 100 && S[N].Health <= Who[N]->Health, "%s broke a limit", Who[N]->Name);
			}
		CHECK(T > 2.f && T < 60.f, "%s against %s took %.1f s", Who[0]->Name, Who[1]->Name, T);
		Quickest = std::min(Quickest, T); Longest = std::max(Longest, T);
		++Fights; ++Wins[S[0].Alive() ? A : B];
	}
	for (int I = 0; I < Count; ++I) CHECK(Wins[I] > 0 && Wins[I] < 2 * PerSide, "%s won %d of %d", Hero(I).Name, Wins[I], 2 * PerSide);
	std::printf("    %d duels, %.1f to %.1f s\n", Fights, Quickest, Longest);

	const FHero& H = Hero(0);
	FState S; S.Reset(H);
	CHECK(S.Use(H, 0) && !S.Use(H, 0), "a power ignored its wait");
	CHECK(!S.Use(H, 7) && !S.Use(H, -1), "no such power");
	S.Hurt(1e6f);
	CHECK(!S.Alive() && !S.Use(H, 1) && !S.Hurt(5), "the fallen keep fighting");
	FMatch M;
	for (int I = 0; I < WinScore + 5; ++I) M.Down(true);
	CHECK(M.Over() && M.HeroesWon() && M.Score[0] == WinScore, "a match must stop at its score");
}

static void TestGunMods()
{
	using namespace MRDrive;
	std::printf("[gun parts] every part changes the gun and none is simply better\n");
	for (int T = 0; T < ToolCount; ++T)
	{
		const FTool& Base = Tool(T);
		const FTool Same = Fit(Base, 0);
		CHECK(Same.Damage == Base.Damage && Same.Wait == Base.Wait && Same.Cost == Base.Cost && Same.Cone == Base.Cone && Same.Range == Base.Range, "%s changed with no parts", Base.Name);
		for (int Slot = 0; Slot < GunSlots; ++Slot) for (int P = 1; P < GunParts; ++P)
		{
			const FTool F = Fit(Base, WithPart(0, Slot, P));
			const bool Better = F.Damage > Base.Damage || F.Wait < Base.Wait || F.Cost < Base.Cost || F.Cone > Base.Cone || F.Range > Base.Range || F.Targets > Base.Targets || F.Slow > Base.Slow;
			const bool Worse = F.Damage < Base.Damage || F.Wait > Base.Wait || F.Cost > Base.Cost || F.Cone < Base.Cone || F.Range < Base.Range;
			CHECK(Better && Worse, "%s %s has no trade-off", Base.Name, PartName(Slot, P));
		}
		for (int Code = 0; Code < 64; ++Code)
		{
			const FTool F = Fit(Base, Code);
			CHECK(F.Damage > 0 && F.Wait > .05f && F.Cost > 0 && F.Cost <= 100 && F.Range > 5 && F.Targets >= Base.Targets, "%s parts %d", Base.Name, Code);
			CHECK(F.Damage / F.Wait < 2.6f * Base.Damage / Base.Wait, "%s parts %d is far too strong", Base.Name, Code);
		}
	}
	FArena A; A.Mods[0] = WithPart(0, 0, 1);
	FDrone D; D.Type = EDrone::Guard; D.Health = 4; D.Pos = { Tool(0).Range * 1.1, 0, 1 };
	A.Drones.push_back(D);
	CHECK(A.Fire(0, { 0, 0, 1 }, { 1, 0, 0 }) == 1, "a long barrel must reach further");
	CHECK(PartOf(WithPart(WithPart(0, 2, 3), 0, 1), 2) == 3, "parts share a slot");
}

static void TestDriveBy()
{
	using namespace MRDrive;
	CHECK(Brace(0).Reach==1 && Brace(0).Tuck==0 && Brace(30).Reach<.8f && Brace(30).Shake>Brace(10).Shake, "tool hold must change with speed");
	CHECK(Brace(200).Reach==Brace(30).Reach && Brace(-30).Tuck==Brace(30).Tuck, "tool hold is limited");
	const FVec Rider{0,0,1}, Still{0,0,0}, East{1,0,0};
	auto Place=[&](FArena& A,EDrone Type,FVec At){ FDrone D; D.Type=Type; D.Health=DroneHealth(Type); D.Pos=At; A.Drones.push_back(D); };

	// Each tool: in front hits, behind misses (except Nova), out of range misses.
	for (int I=0;I<ToolCount;++I)
	{
		const FTool& T=Tool(I);
		FArena Front; Place(Front,EDrone::Guard,{T.Range*.8,0,1});
		CHECK(Front.Fire(I,Rider,East)==1, "%s missed a drone ahead", T.Name);
		CHECK(Front.Cooldown==T.Wait && std::fabs(Front.Charge-(100-T.Cost))<.01f, "%s cost", T.Name);
		CHECK(Front.Fire(I,Rider,East)==-1, "%s ignored its cooldown", T.Name);
		FArena Behind; Place(Behind,EDrone::Guard,{-T.Range*.8,0,1});
		CHECK(Behind.Fire(I,Rider,East)==(T.Cone>=180?1:0), "%s behind", T.Name);
		FArena Far; Place(Far,EDrone::Guard,{T.Range+2,0,1});
		CHECK(Far.Fire(I,Rider,East)==0, "%s out of range", T.Name);
	}
	// Single-target tools pick the drone nearest the reticle. Arc jumps to a neighbour outside its cone.
	FArena Pick; Place(Pick,EDrone::Scout,{20,1.2,1}); Place(Pick,EDrone::Scout,{40,0,1});
	CHECK(Pick.Fire(0,Rider,East)==1 && Pick.Drones.size()==1 && Pick.Drones[0].Pos.X==20, "pulse picked the wrong drone");
	FArena Jump; Place(Jump,EDrone::Guard,{25,0,1}); Place(Jump,EDrone::Guard,{25,12,1}); Place(Jump,EDrone::Guard,{25,40,1});
	CHECK(Jump.Fire(3,Rider,East)==2, "arc chain");
	FArena Cold; Place(Cold,EDrone::Guard,{25,0,1}); Cold.Fire(4,Rider,East);
	CHECK(Cold.Drones.size()==1 && Cold.Drones[0].Slowed>3, "frost did not slow");
	// Empty charge refuses; assists do not.
	FArena Empty; Empty.Charge=1; Place(Empty,EDrone::Scout,{10,0,1});
	CHECK(Empty.Fire(0,Rider,East)==-1, "fired without charge");
	Empty.Assist.FullCharge=true;
	CHECK(Empty.Fire(0,Rider,East)==1, "full charge assist");
	// Unlocks: only Pulse and Wave to begin with, and cycling skips locked tools both ways.
	FArena New;
	CHECK(New.Unlocked(0,0) && New.Unlocked(1,0) && !New.Unlocked(2,0) && !New.Unlocked(5,0), "starting tools");
	CHECK(New.Cycle(1,1,0)==0 && New.Cycle(0,-1,0)==1, "cycle reached a locked tool");
	CHECK(New.Unlocked(5,Tool(5).Unlock), "career unlock");
	New.Assist.AllTools=true; CHECK(New.Unlocked(5,0) && New.Cycle(0,-1,0)==5, "unlock assist");
	// Focus runs out, needs to recover, then works again.
	FArena Slow; int Used=0;
	for (int I=0;I<400;++I) { Slow.Drones.clear(); Slow.Rest=9; Used+=Slow.Focusing(true); Slow.Tick(.02f,Rider,Still,true); }
	CHECK(Used>80 && Used<250, "focus ticks %d", Used);

	// Whole runs at town and open-road speed: drones keep up, stay above the road, numbers stay bounded.
	for (const double Speed : { 0.0, 13.0, 40.0 })
	{
		FArena A(77);
		A.Assist.Shielded=true;
		FVec Me{0,0,1};
		const FVec V{Speed,0,0};
		size_t Drones=0,Orbs=0; double Worst=0,Low=99; int Fired=0;
		for (int I=0;I<60*90;++I)
		{
			Me=Me+V*(1/60.);
			A.Tick(1/60.f,Me,V,false);
			Drones=std::max(Drones,A.Drones.size()); Orbs=std::max(Orbs,A.Orbs.size());
			for (const auto& D:A.Drones) { Worst=std::max(Worst,(D.Pos-Me).Size()); Low=std::min(Low,D.Pos.Z-Me.Z); }
			if (I%40==0 && !A.Drones.empty()) Fired+=A.Fire(0,Me,A.Drones[0].Pos-Me)>0;
		}
		CHECK(A.Wave>=4 && Fired>20 && A.Cleared>10, "speed %.0f: wave %d fired %d cleared %d", Speed, A.Wave, Fired, A.Cleared);
		CHECK(Drones<=size_t(FArena::MostDrones) && Orbs<=size_t(FArena::MostOrbs), "speed %.0f: %d drones %d orbs", Speed, int(Drones), int(Orbs));
		CHECK(Worst<80 && Low>=1.49, "speed %.0f: furthest %.1f m lowest %.1f m", Speed, Worst, Low);
		CHECK(A.Shield==100 && !A.Over, "shield assist");
	}
	// Without the assist a parked rider is eventually worn down, and an ended run does nothing more.
	// Wave 1 is an unarmed warm-up; hunters arrive with wave 2.
	FArena Calm(5);
	for (int I=0;I<60*60;++I) Calm.Tick(1/60.f,Rider,Still,false);
	CHECK(Calm.Wave==1 && Calm.Shield==100, "first wave attacked");
	FArena Lose(5); Lose.Wave=1;
	for (int I=0;I<60*400 && !Lose.Over;++I) Lose.Tick(1/60.f,Rider,Still,false);
	CHECK(Lose.Over && Lose.Drones.empty() && Lose.Orbs.empty(), "run did not end: wave %d shield %.0f", Lose.Wave, Lose.Shield);
	CHECK(Lose.Fire(0,Rider,East)==-1, "fired after the end");
}

static void TestRadio()
{
	using namespace MRRadio;
	constexpr float Dt=1.f/24000.f;
	std::set<std::string> Titles;
	for(int St=1;St<=StationCount;++St)
	for(int Tr=0;Tr<TrackCount;++Tr)
	{
		const auto& Info=Station(St);
		CHECK(Titles.insert(Info.Tracks[Tr].Title).second,"duplicate title");
		FSynth Synth; Synth.Request(St,Tr);
		double Sum=0; float Peak=0; bool Finite=true;
		for(int I=0;I<24000*12;++I)
		{
			const float X=Synth.Next(Dt,1.f);
			Finite&=std::isfinite(X); Peak=std::max(Peak,std::fabs(X)); Sum+=X*X;
		}
		const double Rms=std::sqrt(Sum/(24000*12));
		CHECK(Finite && Peak<.95f && Rms>.03 && Rms<.35,"%s / %s peak %.2f rms %.3f",Info.Name,Info.Tracks[Tr].Title,Peak,Rms);
		CHECK(Synth.PlayingStation()==St && Synth.PlayingTrack()==Tr,"plays what was asked for");
	}
	FSynth Synth; Synth.Request(1,0);
	float Last=0, Jump=0;
	auto Run=[&](double Seconds,float Gain){ for(int I=0;I<int(24000*Seconds);++I){ const float X=Synth.Next(Dt,Gain); Jump=std::max(Jump,std::fabs(X-Last)); Last=X; } };
	Run(6,1); Jump=0;
	Synth.Request(4,2); Run(3,1);
	CHECK(Synth.PlayingStation()==4 && Synth.PlayingTrack()==2 && Jump<.45f,"smooth station change, step %.2f",Jump);
	Run(3,0);
	CHECK(Last==0,"pause is silent");
	Run(2,1);
	CHECK(Synth.PlayingStation()==4 && Synth.PlayingTrack()==2,"resume keeps the track");
	Synth.Request(0,0); Run(2,1);
	CHECK(Synth.PlayingStation()==0 && Last==0,"radio off");
	// A finished track moves on by itself and the game's repeated request does not pull it back.
	FSynth Auto; Auto.Request(3,0);
	const double Length=FSynth::TrackBars*4*60./Station(3).Tracks[0].Tempo;
	for(int I=0;I<int(8000*(Length+3));++I) { if(I%512==0) Auto.Request(3,0); Auto.Next(1.f/8000,1); }
	CHECK(Auto.PlayingTrack()==1,"next track follows, got %d",Auto.PlayingTrack());
	// Helmet filters
	auto Gain=[](auto&& F,float Hz){ double In=0,Out=0; for(int I=0;I<24000;++I){ const float X=std::sin(6.2831853f*Hz*I/24000); const float Y=F(X); if(I>4000){In+=X*X;Out+=Y*Y;} } return std::sqrt(Out/In); };
	FHelmetMuffle M1,M2,M3; FHelmetSpeaker H1,H2;
	CHECK(Gain([&](float X){return M1.Next(X,Dt,1);},120)>.8 && Gain([&](float X){return M2.Next(X,Dt,1);},6000)<.3,"helmet muffles treble");
	CHECK(std::fabs(Gain([&](float X){return M3.Next(X,Dt,0);},6000)-1)<.001,"filter off is transparent");
	CHECK(Gain([&](float X){return H1.Next(X,Dt);},50)<.4 && Gain([&](float X){return H2.Next(X,Dt);},1200)>.8,"helmet speaker band");
}
static void DebugTrace(const char* Id, bool bKicker)
{
	FHarness H(V(Id));
	FRiderInput In;
	if (bKicker)
	{
		H.G.Height = [](float X) { return (X > 15.f && X < 17.5f) ? (X - 15.f) * 0.48f : 0.f; };
		H.Launch(8.5f);
	}
	for (int i = 0; i < 120 * 6; ++i)
	{
		if (i == 240 && !bKicker) In.Throttle = 1.f;
		H.Step(In);
		if (i % (bKicker ? 6 : 24) == 0)
			std::printf("t=%.2f x=%.2f v=%.2f vz=%.2f z=%.3f cF=%.3f cR=%.3f NF=%.0f NR=%.0f air=%d pitch=%.2f rpm=%.0f gear=%d clutch=%.2f F=%.0f\n",
				H.Time, H.X, H.S.Speed, H.S.VerticalSpeed, H.Z, H.S.CompressionFront, H.S.CompressionRear, H.S.LoadFront, H.S.LoadRear,
				H.S.bAirborne, H.S.Pitch, H.S.EngineRpm, H.S.Gear, H.S.ClutchEngage, H.S.DriveForce);
	}
}

int main(int Argc, char** Argv)
{
	if (Argc > 2 && std::string(Argv[1]) == "trace") { DebugTrace(Argv[2], Argc > 3 && std::string(Argv[3]) == "kicker"); return 0; }
	if (Argc==2 && std::string(Argv[1])=="stunt-catalog")
	{
		std::printf("// Generated by SimTests stunt-catalog.\npackage main\nvar stuntFit = map[string]string{\n");
		for (const auto& E:FVehicleCatalog::All())
		{
			using C=EVehicleCategory;
			const C Cat=E.Params.Category;
			const char* Fit=Cat==C::EScooter?"deck":Cat==C::BMX?"light":
				(Cat==C::DirtBike||Cat==C::EBike||Cat==C::MountainBike||Cat==C::DownhillBike)?"dirt":"seat";
			std::printf("\"%s\":\"%s\",\n",E.Id.c_str(),Fit);
		}
		std::printf("}\n");
		return 0;
	}
	{
		FHarness H(FVehicleCatalog::All().front().Params);
		H.S.bRearGrounded=true; H.S.bFrontGrounded=false; H.S.Pitch=.6f; H.S.Speed=8.f;
		FRiderInput Input{};
		Input.bOneHand=true;
		for(int i=0;i<40;++i) H.Tricks.Update(H.P,H.S,Input,{},.01f);
		Input.bOneHand=false; Input.bNoHand=true;
		H.Tricks.Update(H.P,H.S,Input,{},.01f);
		int Recorded=0;
		for(const auto& Event:H.Tricks.ConsumeEvents()) if(Event.Trick==ETrick::OneHand) ++Recorded;
		CHECK(Recorded==1,"direct gesture switch recorded %d times",Recorded);
		for(int i=0;i<40;++i) H.Tricks.Update(H.P,H.S,Input,{},.01f);
		H.S.bCrashed=true;
		H.Tricks.Update(H.P,H.S,Input,{},.01f);
		H.S.bCrashed=false; Input.bNoHand=false;
		H.Tricks.Update(H.P,H.S,Input,{},.01f);
		int Stale=0;
		for(const auto& Event:H.Tricks.ConsumeEvents()) if(Event.Trick==ETrick::NoHand) ++Stale;
		CHECK(Stale==0,"gesture scored after crash %d times",Stale);
		H.Tricks.CancelRun();
		CHECK(!H.Tricks.IsWheelieActive() && H.Tricks.ComboCount()==0,"respawn retained a combo");
	}
	{
		auto Base=FVehicleCatalog::All().front().Params;
		auto Bike=Base;
#if SINGLE_PLAYER_OFFLINE
		{
			FAssistSettings Saved;
			Saved.WheelieAssist=EWheelieAssist::Realistic;
			Saved.bLandingAssist=false;
			FLocalRide Trainer;
			Trainer.StuntHelp=Trainer.Drift=true;
			const auto Assisted=Trainer.Assists(Saved);
			CHECK(Assisted.WheelieAssist==EWheelieAssist::Casual && Assisted.bLandingAssist,"stunt overrides");
			CHECK(Saved.WheelieAssist==EWheelieAssist::Realistic && !Saved.bLandingAssist && !Saved.bPowerSlide,"no profile edits");
			FHarness Drift(V("ebike_hardtail")), Normal(V("ebike_hardtail"));
			Drift.A=Assisted;
			Drift.Launch(6); Normal.Launch(6);
			FRiderInput Corner; Corner.Steer=.35f; Corner.Throttle=.6f;
			Drift.Run(.12f,Corner); Normal.Run(.12f,Corner);
			CHECK(Drift.S.bRearSliding && !Normal.S.bRearSliding && Drift.S.LateralSpeed<0,"drift only on selected mode");
			Drift.A=FLocalRide{}.Assists(Saved);
			Drift.Run(.5f,{});
			CHECK(!Drift.S.bRearSliding && std::abs(Drift.S.LateralSpeed)<.01f && !Drift.A.bLandingAssist,"reset restores normal riding");
		}
#endif
		FRiderInput Input{}; Input.Throttle=1;
		FLocalRide Local; Local.Parts=FPartWear::Legacy(.8f); Local.Alignment=-1; Local.Apply(Bike,Input);
		CHECK(Input.Steer<0 && Input.Throttle<1 && Bike.TyreGrip<Base.TyreGrip,"wear handling");
		CHECK(Bike.Front.Stiffness<Base.Front.Stiffness && Bike.MaxBrakeForceFront<Base.MaxBrakeForceFront,"wear suspension");
		Local={}; Bike=Base; Input={}; Local.Apply(Bike,Input);
		CHECK(Input.Steer==0 && Bike.TyreGrip==Base.TyreGrip && Bike.Mass==Base.Mass,"repair");
		FPartWear Front,Rear,Side,Landing;
		Front.Record({18,0,0,true}); Rear.Record({-18,0,0,true});
		Side.Record({18,0,-1}); Landing.Record({0,-18,0});
		CHECK(Front.Front>Front.Rear && Rear.Rear>Rear.Front,"directional axle damage");
		CHECK(Side.Body>Front.Body && Landing.Rear>Side.Rear,"side and landing damage");
		CHECK(Rear.Drive>Front.Drive,"drivetrain location");
		CHECK(Side.Left>Side.Right && Side.Panel(EPanel::Mirror,-1)>Side.Panel(EPanel::Mirror,1),"mirror damage follows impact side");
		CHECK(Side.Panel(EPanel::Lever,-1)>Side.Panel(EPanel::Lever,1),"lever damage follows impact side");
		CHECK(Front.Panel(EPanel::Screen)>Rear.Panel(EPanel::Screen),"screen front impact");
		CHECK(Rear.Panel(EPanel::Plate)>Front.Panel(EPanel::Plate),"plate rear impact");
		for(int index=0;index<int(EPanel::Count);++index)
		{
			CHECK(FPartWear{}.Panel(EPanel(index))==0,"clean panel");
			CHECK(std::abs(FPartWear::Legacy(1).Panel(EPanel(index))-1)<.0001f,"full damage");
		}
		CHECK(FPartWear::Legacy(1.4f).Average()==1 && FPartWear::Legacy(-1).Average()==0,"legacy clamping");
		for(int n=0;n<30;++n) Front.Record({30,0,0,true});
		CHECK(Front.Average()==1.f,"wear saturation");
		Local.Parts={1,0,0,0}; Bike=Base; Input={}; Input.Throttle=1; Local.Apply(Bike,Input);
		CHECK(Bike.MaxBrakeForceFront<Base.MaxBrakeForceFront && Bike.MaxBrakeForceRear==Base.MaxBrakeForceRear &&
			Bike.Rear.Stiffness==Base.Rear.Stiffness && Input.Throttle==1,"front only damage");
		Local.Parts={0,0,0,1}; Bike=Base; Input={}; Input.Throttle=1; Local.Apply(Bike,Input);
		CHECK(Input.Throttle<1 && Bike.TyreGrip==Base.TyreGrip && Bike.Front.Stiffness==Base.Front.Stiffness,"drive only damage");
		CHECK(ImpactWear(24,0)>ImpactWear(4,0) && Recover(4,60,2)==2 && Recover(1,120,1)==0,"recovery");
	}
	{
		using namespace MRCity;
		const FRoad Street{(2u<<8)|(55u<<16)|(20u<<24)};
		const FRoad Dual{1u|(2u<<3)|(70u<<16)|(10u<<24)};
		CHECK(Street.Offset(false)==137.5f && Street.Offset(true)==365,"UK lane and pavement centres");
		CHECK(Dual.Offset(false)==175 && Dual.Cruise(false)<448,"one way width and signed speed");
		float lane=0;
		const FRoad Wide{90u<<16}, Narrow{65u<<16};
		CHECK(Wide.TrafficLane(-1,true,true,lane) && lane==300,"bus uses left strip");
		CHECK(Wide.TrafficLane(-1,true,false,lane) && lane==0,"general traffic beside bus strip");
		CHECK(Wide.TrafficLane(-1,false,false,lane) && lane==300,"opposite traffic keeps left");
		CHECK(!Narrow.TrafficLane(1,false,false,lane) && Narrow.TrafficLane(1,true,false,lane),"reverse bus only restriction");
		CHECK(Dual.TrafficLane(-1,true,false,lane) && lane==-150,"one way bypass");
		CHECK(Street.TrafficLane(0,true,false,lane) && lane==Street.Offset(false),"unmarked street unchanged");
		CHECK(FRoad{1}.Offset(false)==0 && FRoad{0}.Cruise(true)==720,"legacy road defaults");
		// M60 as the map has it: three lanes, 15.25 m with its hard shoulder, 70 mph. Then a slip road of one lane and one of two.
		const FRoad M60{1u|(3u<<3)|(8u<<8)|(153u<<16)|(70u<<24)}, Slip{1u|(1u<<3)|(8u<<8)|(70u<<16)}, Slip2{1u|(2u<<3)|(8u<<8)|(70u<<16)};
		CHECK(M60.Motorway() && Slip.Motorway() && !Dual.Motorway() && !M60.Sunk() && FRoad{M60.Flags|(1u<<31)}.Sunk(),"motorway and underpass flags");
		CHECK(M60.Cruise(false)==2700 && M60.Cruise(true)==2350 && Slip.Cruise(false)==1500 && FRoad{M60.Flags|(1u<<31)}.Cruise(false)==2700,"motorway speeds");
		CHECK(M60.MotorwayLane(0)>M60.MotorwayLane(1) && M60.MotorwayLane(1)>M60.MotorwayLane(2),"the slow lane is on the left");
		CHECK(M60.MotorwayLane(0)==365 && M60.MotorwayLane(1)==0 && M60.MotorwayLane(2)==-365 && M60.MotorwayLane(0)+182+200<M60.Width()*.5f,"in the middle of the carriageway, clear of its edge");
		CHECK(Slip.MotorwayLane(0)==0 && Slip2.MotorwayLane(0)==175 && Slip2.MotorwayLane(1)==-175,"slip road lanes fit the road");
		CHECK(M60.MotorwayLane(2)==M60.MotorwayLane(5) && Slip.MotorwayLane(0)==Slip.MotorwayLane(2),"no lane that is not there");
		CHECK(M60.Rank()<Slip.Rank() && Slip.Rank()<=FRoad{0}.Rank(),"slip roads give way to the motorway");
		const FApproach Enter{1,2,520,1}, Circle{1,0,850,2}, Equal{1,2,520,2}, Remote{3,0,50,3};
		CHECK(Enter.YieldsTo(Circle) && !Circle.YieldsTo(Enter),"give way to circulating traffic");
		CHECK(Equal.YieldsTo(Enter) && !Enter.YieldsTo(Equal),"stable merge order");
		CHECK(StepAside(500,30,900)>40 && StepAside(500,-30,900)>40, "in the way of a rider");
		CHECK(StepAside(-50,0,900)==0 && StepAside(500,200,900)==0 && StepAside(500,0,150)==0 && StepAside(2000,0,900)==0, "no danger");
		for (float Side=0; Side<190; Side+=10) CHECK(Side+StepAside(400,Side,900)>=130, "still in the way at %.0f cm", Side);
		CHECK(ExitBlocked(200,0,470) && !ExitBlocked(200,600,470) && !ExitBlocked(700,0,470), "junction exit");
		CHECK(!Enter.YieldsTo(Remote) && ApproachSpeed(-10,800)==0 && ApproachSpeed(200,800)<800,"junction distance and stop");
	}
	{
		using namespace MRCity;
		for (const bool Two : {false,true}) for (int Junction : {0,7,2041})
		{
			const FSignalPlan Plan{Junction,Two};
			bool Safe=true,Order=true,Walked=false;
			int Greens[2]={0,0};
			for (int i=0;i<int(Plan.Cycle()*20);++i)
			{
				const double T=1000+i*.05;
				for (int Phase=0;Phase<2;++Phase)
				{
					const auto Now=Plan.Light(Phase,T),Next=Plan.Light(Phase,T+.05);
					Greens[Phase]+=Now==ELight::Green;
					if (Now!=Next) Order=Order && (int(Now)+1)%4==int(Next);
					// Nobody else may move, on foot or on wheels, unless this approach is on red.
					if (Now!=ELight::Red) Safe=Safe && Plan.Light(1-Phase,T)==ELight::Red && Plan.WalkTime(T)==0;
				}
				Walked=Walked || Plan.WalkTime(T)>0;
				// Anyone who set off with enough time is across before a green.
				if (const float Left=Plan.WalkTime(T); Left>0) for (float D=0;D<Left;D+=.5f)
					Safe=Safe && Plan.Light(0,T+D)!=ELight::Green && Plan.Light(1,T+D)!=ELight::Green;
			}
			CHECK(Safe,"junction %d conflicting signals",Junction);
			CHECK(Order,"junction %d light sequence",Junction);
			CHECK(Walked && Greens[0]>0 && (Greens[1]>0)==Two,"junction %d serves every movement",Junction);
		}
		CHECK(MustStop(ELight::Red,500,900) && MustStop(ELight::RedAmber,10,0) && !MustStop(ELight::Green,10,900),"stop on red");
		CHECK(MustStop(ELight::Amber,2000,900) && !MustStop(ELight::Amber,300,900),"amber stopping distance");
		CHECK(!MustStop(ELight::Red,-200,300),"clear the junction once past the line");
		// Drive at every speed and distance into an amber. Nobody may cross the line after it turns red.
		bool Obeyed=true;
		const FSignalPlan Site{0,false};
		const double AmberAt=FSignalPlan::Ready+Site.GreenFor(0);
		for (float Step : {.05f,.1f}) for (float Cruise=100;Cruise<=1200;Cruise+=50) for (float Gap=0;Gap<4000;Gap+=35)
		{
			float D=Gap,Speed=Cruise;
			for (double T=AmberAt;T<AmberAt+12 && D>0;T+=Step)
			{
				const auto Light=Site.Light(0,T);
				const float Want=MustStop(Light,D,Speed)?ApproachSpeed(D-40,Cruise):Cruise;
				const float Rate=Want==0?1500.f:Want<Speed?900.f:265.f;
				Speed+=std::clamp(Want-Speed,-Rate*Step,Rate*Step);
				D-=Speed*Step;
				if (D<=0 && Light==ELight::Red) Obeyed=false;
			}
		}
		CHECK(Obeyed,"crossed the line on red after an amber");
	}
	{
		using namespace MRCity;
		const FTramSchedule Service{109000,63523};
		const float Arrival=Service.Duration(Service.Stop);
		CHECK(Service.Position(0)==0 && Service.Position(Service.TripTime()+1)==Service.Length,"tram terminals");
		CHECK(Service.Position(Arrival+1)==Service.Stop && Service.Position(Arrival+11)==Service.Stop,"scheduled dwell");
		CHECK(Service.Position(Arrival+13)>Service.Stop && Service.Position(Arrival-1)<Service.Stop,"station approach and departure");
		bool Valid=true;
		for (int i=0;i<1600;i++)
		{
			const auto Step=Service.Position((i+1)*.1f)-Service.Position(i*.1f);
			Valid=Valid && Step>=0 && Step<90.1f;
		}
		CHECK(Valid && Service.Interval(0)==0 && Service.Interval(1)>Service.Interval(3),"tram speed and frequency");
		const FTramSchedule Two{109000,13000,71500};
		const float First=Two.Duration(Two.Stop), Second=First+Two.Dwell+Two.Duration(Two.Second-Two.Stop);
		CHECK(Two.Position(First+6)==Two.Stop && Two.Position(Second+6)==Two.Second,"both tram platforms served");
		CHECK(Two.Position(Second-1)<Two.Second && Two.Position(Second+13)>Two.Second,"second tram arrival and departure");
		bool Smooth=true;
		for (int i=0;i<Two.TripTime()*10;++i)
		{
			const float Step=Two.Position((i+1)*.1f)-Two.Position(i*.1f);
			Smooth=Smooth && Step>=0 && Step<90.1f;
		}
		CHECK(Smooth && Two.Position(Two.TripTime()+1)==Two.Length,"two-stop tram speed and terminus");
		const FTramLine Same(109000,{13000,71500}), Long(900000,{45000,135000,225000,400000,860000});
		bool Equal=std::abs(Same.TripTime()-Two.TripTime())<.01f, Steady=true;
		for (int i=0;i<Two.TripTime()*10;++i) Equal=Equal && std::abs(Same.Position(i*.1f)-Two.Position(i*.1f))<1.f;
		CHECK(Equal,"a line with two stops keeps the old timetable");
		for (int i=0;i<Long.TripTime()*10;++i)
		{
			const float Step=Long.Position((i+1)*.1f)-Long.Position(i*.1f);
			Steady=Steady && Step>-.1f && Step<90.6f;
		}
		CHECK(Steady && Long.Position(-5)==0 && Long.Position(Long.TripTime()+1)==Long.Length,"long line speed and terminals");
		bool Served=true;
		for (size_t i=0;i<Long.Stops.size();++i) Served=Served && std::abs(Long.Position(Long.Arrivals[i]+6)-Long.Stops[i])<.5f;
		CHECK(Served,"every stop of a long line is served");
	}
	{
		auto FreeFall=[](float Scale){
			const auto& Bike=FVehicleCatalog::All().front().Params;
			FRideState State{};
			FRideSimulator::InitState(Bike,State);
			State.bAirborne=true;
			State.bFrontGrounded=State.bRearGrounded=false;
			FEnvironment Env{}; Env.GravityScale=Scale;
			FRideSimulator::Step(Bike,FAssistSettings{},FRiderInput{},FWheelContact{},FWheelContact{},Env,State,.01f);
			return State.VerticalSpeed;
		};
		CHECK(FreeFall(1)<0 && std::abs(FreeFall(.5f)*2-FreeFall(1))<.0001f,"vehicle gravity multiplier");
		CHECK(FreeFall(0)==FreeFall(.25f) && FreeFall(100)==FreeFall(2),"bounded gravity multiplier");
	}
	TestRest();
	TestEBikeAssist();
	TestKerbs();
	TestReverse();
	TestBraking();
	TestCasualWheelie();
	TestRealisticWheelie();
	TestStoppie();
	TestJumpAndHop();
	TestCornering();
	TestSlide();
	TestWholeCatalogue();
	TestLineup();
	struct FRow { const char* Name; const char* Base; const char* Id; };
	const FRow Roster[] = {
#include "Roster.inl"
	};
	static_assert(sizeof(Roster) / sizeof(Roster[0]) == 166, "requested bike count");
	std::set<std::string> RequestedIds;
	for (const auto& Row : Roster) {
		int N = 0;
		const FVehicleEntry* Bike = nullptr;
		for (const auto& E : FVehicleCatalog::All()) {
			if (E.DisplayName == Row.Name) { ++N; Bike = &E; }
		}
		CHECK(N == 1, "%s appeared %d times", Row.Name, N);
		if (!Bike) continue;
		CHECK(RequestedIds.insert(Bike->Id).second && FVehicleCatalog::Find(Bike->Id) == Bike,
			"%s ambiguous model/livery lookup", Row.Name);
		CHECK(Bike->Params.bRearFender, "%s missing guard", Row.Name);
		FHarness Burn(Bike->Params);
		Burn.Run(1.f,{});
		FRiderInput Both; Both.Throttle = Both.FrontBrake = 1.f;
		Burn.Run(1.f,Both);
		CHECK(Burn.S.bBurnout && Burn.S.Speed == 0.f, "%s burnout", Row.Name);
		Both.FrontBrake = 0.f;
		Burn.Run(1.f,Both);
		CHECK(!Burn.S.bBurnout && Burn.S.Speed > 1.f, "%s drive out", Row.Name);
		FHarness Jump(Bike->Params);
		Jump.Run(1.f,{});
		FRiderInput Charge; Charge.bHop = true;
		Jump.Run(0.6f,Charge);
		Jump.Run(2.f,{});
		CHECK(Jump.MaxAirTime > 0.6f && !Jump.bEverCrashed && !Jump.S.bAirborne,
			"%s jump %.2f",Row.Name,Jump.MaxAirTime);
	}
	for (const auto& E : FVehicleCatalog::All()) {
		if (!E.Params.bRearFender) continue;
		FHarness H(E.Params);
		H.Launch(8.f);
		FRiderInput Lift;
		Lift.bStand = true; Lift.bWheelie = true; Lift.Balance = 1.f; Lift.Throttle = 0.3f;
		H.Run(2.f,Lift);
		float Tip = H.Z + E.Params.Wheelbase*(0.82f*std::cos(H.S.Pitch)-0.38f*std::sin(H.S.Pitch));
		CHECK(!H.bEverCrashed && std::fabs(Tip)<0.03f, "%s gap %.3f pitch %.2f", E.Id.c_str(),Tip,H.S.Pitch);
		for (float Grade : {-0.08f, 0.08f}) {
			FHarness Hill(E.Params);
			Hill.G.Height = [Grade](float X) { return Grade * X; };
			Hill.S.GroundPitch = std::atan(Grade);
			Hill.Launch(8.f);
			Hill.Run(2.f,Lift);
			const float Angle = FRideSimulator::BodyWorldPitch(Hill.S);
			const float TipX = Hill.X - E.Params.Wheelbase*(0.38f*std::cos(Angle)+0.82f*std::sin(Angle));
			const float TipZ = Hill.Z + E.Params.Wheelbase*(0.82f*std::cos(Angle)-0.38f*std::sin(Angle));
			const float Gap = (TipZ - Hill.G.Height(TipX)) / std::sqrt(1.f + Grade*Grade);
			CHECK(!Hill.bEverCrashed && Hill.S.bRearGrounded && Hill.S.Pitch > 0.8f && std::fabs(Gap)<0.03f,
				"%s grade %.2f gap %.3f pitch %.2f", E.Id.c_str(), Grade, Gap, Hill.S.Pitch);
		}
		FHarness Braking = H;
		Lift.RearBrake = 1.f;
		Braking.Run(0.75f,Lift);
		CHECK(!Braking.bEverCrashed && Braking.S.Pitch < 0.05f && std::fabs(Braking.S.PitchRate) < 0.05f,
			"%s brake recovery %.2f rate %.2f", E.Id.c_str(), Braking.S.Pitch, Braking.S.PitchRate);
		H.Run(3.f,{});
		CHECK(!H.bEverCrashed && H.S.Pitch<0.05f, "%s recovery", E.Id.c_str());
	}
	TestDeterminism();
	TestGeo();
	TestStamina();
	TestRadio();
	TestLooseParts();
	TestPlayModes();
	TestTuning();
	TestDriveBy();
	TestGunMods();
	TestHeroes();
	std::printf("\n%d checks, %d failures\n", GChecks, GFailures);
	return GFailures == 0 ? 0 : 1;
}
