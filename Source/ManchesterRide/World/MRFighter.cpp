#include "World/MRFighter.h"

#include "Components/CapsuleComponent.h"
#include "EngineUtils.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"
#include "Sim/RideCondition.h"
#include "UObject/ConstructorHelpers.h"

AMRFighter::AMRFighter()
{
	PrimaryActorTick.bCanEverTick = true;
	SetReplicates(false);
	Body = CreateDefaultSubobject<UCapsuleComponent>(TEXT("Body"));
	Body->InitCapsuleSize(28.f, 60.f); // clear of the ground, so kerbs and steps do not block it
	Body->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	Body->SetCollisionObjectType(ECC_Pawn);
	Body->SetCollisionResponseToAllChannels(ECR_Ignore);
	Body->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Block);
	Body->SetCollisionResponseToChannel(ECC_WorldDynamic, ECR_Block);
	RootComponent = Body;
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> SurfaceFinder(TEXT("/Game/MR/Materials/M_MRSurface.M_MRSurface"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> SkinFinder(TEXT("/Game/MR/Materials/M_MRSkin.M_MRSkin"));
	Surface = SurfaceFinder.Object;
	Skin = SkinFinder.Object;
}

void AMRFighter::EndPlay(const EEndPlayReason::Type Reason)
{
	Rig.Clear();
	Super::EndPlay(Reason);
}

void AMRFighter::MakeCivilian(int32 Seed)
{
	Mind.Initialize(Seed);
	FStyle S;
	S.Look = FMRRiderLook::Random(Seed);
	S.Look.TopStyle = uint8(TArray<int32>{ 0, 1, 1, 5, 5 }[Mind.RandRange(0, 4)]);
	const auto& Palette = FMRRiderLook::Palette();
	S.Top = Palette[Mind.RandRange(0, Palette.Num() - 1)];
	HeroId = -1;
	State = MRHero::FState();
	State.Health = 2.f;
	Build(S);
}

void AMRFighter::MakeHero(int32 Index)
{
	HeroId = FMath::Clamp(Index, 0, MRHero::Count - 1);
	const MRHero::FHero& H = GetHero();
	auto Colour = [](const MRHero::FColour& C) { return FLinearColor(C.R, C.G, C.B); };
	FStyle S;
	S.bHero = true;
	S.Look.HeightCm = uint8(H.Height); S.Look.Body = uint8(H.Body); S.Look.SkinTone = uint8(H.Skin);
	S.Look.HairStyle = uint8(H.Hair); S.Look.HairColour = uint8(H.HairColour); S.Look.TopStyle = 2; // close-fitting
	S.Look.Backpack = 0;
	S.Top = Colour(H.Suit); S.Mask = Colour(H.Trim); S.Glow = Colour(H.Glow);
	S.Extras = H.Extras;
	Mind.Initialize(Index * 77 + 5);
	State.Reset(H);
	Build(S);
}

void AMRFighter::Build(const FStyle& Style)
{
	using namespace MRMeshKit;
	Rig.Clear();
	for (UProceduralMeshComponent* M : Meshes) if (M) M->DestroyComponent();
	for (USceneComponent* P : Pieces) if (P) P->DestroyComponent();
	Meshes.Reset(); Pieces.Reset();
	FMRRiderMesh Mesh = MRBuildRiderMesh(Style.Look, Style.bHero);
	Dims = Mesh.D;
	const float K = Dims.Height / 178.f;

	// No riding helmet: hair for strangers and open faces, a cowl or mask for the costumed.
	FMRRiderPart& Head = Mesh.Seg[int32(EMRRiderSeg::Head)];
	for (const EMRRiderMat M : { EMRRiderMat::Helmet, EMRRiderMat::Visor, EMRRiderMat::Strap }) Head[M] = FMRMeshSection();
	const bool bCowl = (Style.Extras & MRHero::Cowl) != 0;
	auto Ball = [&](EMRRiderMat M, const FVector& C, const FVector& R) { Ellipsoid(Head[M], C * K, R * K, FQuat::Identity, 22, 14); };
	if (bCowl)
	{
		Ball(EMRRiderMat::Helmet, { -2.4f, 0, 11.4f }, { 11.f, 9.3f, 10.4f });
		Ball(EMRRiderMat::Helmet, { 5.4f, 0, 14.6f }, { 5.2f, 7.6f, 3.4f }); // brow
	}
	else if (Style.Look.HairStyle > 0)
	{
		Ball(EMRRiderMat::Hair, { -2.6f, 0, 12.4f }, { 10.4f, 8.9f, 9.2f });
		Ball(EMRRiderMat::Hair, { 4.6f, 0, 18.2f }, { 5.4f, 6.8f, 2.9f }); // fringe
		if (Style.Look.HairStyle == 3 || Style.Look.HairStyle == 5) Ball(EMRRiderMat::Hair, { -6.8f, 0, 2.f }, { 4.6f, 7.8f, 12.f });
		if (Style.Look.HairStyle == 4) Ball(EMRRiderMat::Hair, { -13.f, 0, 8.f }, { 3.4f, 3.2f, 10.f });
		if (Style.Look.HairStyle == 6) Ball(EMRRiderMat::Hair, { -2.6f, 0, 15.f }, { 13.6f, 13.2f, 12.4f });
		if (Style.Look.HairStyle == 7) for (int32 I = 0; I < 7; ++I) Ball(EMRRiderMat::Hair, { 7.f - I * 3.f, 0, 22.f - FMath::Abs(I - 2.5f) * .9f }, { 2.4f, 1.4f, 4.2f });
	}
	FMRRiderPart& Torso = Mesh.Seg[int32(EMRRiderSeg::Torso)];
	const float T = Dims.Torso;
	if (Style.bHero)
	{
		// A mask across the eyes, an emblem on the chest, a belt, and trim on the forearms and shins.
		if (!bCowl) Torus(Head[EMRRiderMat::Helmet], FVector(1.2f, 0, 10.2f) * K, FVector::UpVector, 8.5f * K, 1.9f * K, 30, 10, .95f);
		if (Style.Extras & MRHero::Goggles)
			for (const float Side : { -1.f, 1.f })
			{
				Tube(Head[EMRRiderMat::Strap], FVector(7.4f, Side * 3.6f, 10.3f) * K, FVector(12.2f, Side * 3.8f, 10.3f) * K, 3.1f * K, 2.8f * K, 18);
				Disc(Head[EMRRiderMat::HiVis], FVector(12.3f, Side * 3.8f, 10.3f) * K, FVector::ForwardVector, 0, 2.4f * K, .5f * K, 18);
			}
		const FVector Chest(13.2f * K * (Style.Look.Body == 2 ? 1.12f : 1.f), 0, T * .74f);
		Disc(Torso[EMRRiderMat::HiVis], Chest, FVector(1, 0, .12f).GetSafeNormal(), 0, 4.2f * K, 1.3f * K, 6 + HeroId % 5 * 2);
		Torus(Torso[EMRRiderMat::Reflect], Chest, FVector(1, 0, .12f).GetSafeNormal(), 5.4f * K, .8f * K, 30, 8);
		if (Style.Extras & MRHero::Pauldrons)
			for (const float Side : { -1.f, 1.f })
			{
				const FVector At(0, Side * (Dims.ShoulderHalf + 3.f * K), T + 3.f * K);
				Ellipsoid(Torso[EMRRiderMat::Reflect], At, FVector(10.f, 8.4f, 6.4f) * K, FRotator(0, 0, Side * 16.f).Quaternion(), 18, 9);
				Torus(Torso[EMRRiderMat::HiVis], At + FVector(0, 0, .6f), FVector(0, Side * .3f, 1).GetSafeNormal(), 9.4f * K, .7f * K, 24, 6);
			}
		if (Style.Extras & MRHero::Ring) // a broken halo of light behind the shoulders
			for (int32 I = 0; I < 9; ++I)
			{
				const float A0 = FMath::DegreesToRadians(-126.f + I * 28.f), A1 = A0 + FMath::DegreesToRadians(20.f);
				TArray<FVector> Arc;
				for (int32 N = 0; N <= 4; ++N) { const float A = FMath::Lerp(A0, A1, N / 4.f); Arc.Add(FVector(-19.f * K, FMath::Sin(A) * 33.f * K, T * .86f + FMath::Cos(A) * 33.f * K)); }
				PathTube(Torso[EMRRiderMat::HiVis], Arc, 1.5f * K, 8);
			}
		if (Style.Extras & MRHero::Tanks)
			for (const float Side : { -1.f, 1.f })
			{
				const FVector A(-17.f * K, Side * 7.f * K, T * .32f), B = A + FVector(0, 0, T * .52f);
				Tube(Torso[EMRRiderMat::Reflect], A, B, 5.6f * K, 5.6f * K, 18);
				Ellipsoid(Torso[EMRRiderMat::Reflect], B, FVector(5.6f, 5.6f, 3.4f) * K, FQuat::Identity, 16, 8);
				Torus(Torso[EMRRiderMat::HiVis], (A + B) * .5f, FVector::UpVector, 5.8f * K, .7f * K, 20, 6);
				PathTube(Torso[EMRRiderMat::Strap], { B + FVector(0, 0, 3.f * K), B + FVector(4.f * K, Side * 8.f * K, 9.f * K), FVector(4.f * K, Side * Dims.ShoulderHalf, T + 2.f * K) }, 1.1f * K, 8);
			}
		if (Style.Extras & MRHero::Horns)
			for (const float Side : { -1.f, 1.f })
				PathTube(Head[EMRRiderMat::Reflect], { FVector(2.f, Side * 7.f, 17.f) * K, FVector(4.f, Side * 13.f, 21.f) * K, FVector(9.f, Side * 15.f, 27.f) * K, FVector(15.f, Side * 12.f, 31.f) * K }, 1.9f * K, 10);
		if (Style.Extras & MRHero::Spines)
			for (int32 I = 0; I < 7; ++I)
			{
				const FVector A(-11.f * K, (I % 2 ? 1.f : -1.f) * (2.f + I % 3 * 3.2f) * K, T * (.36f + .1f * I));
				Tube(Torso[EMRRiderMat::Reflect], A, A + FVector(-15.f, (I % 2 ? 4.f : -4.f), 9.f) * K, 3.4f * K, .3f * K, 7);
			}
		if (Style.Extras & MRHero::Wire)
			for (const float Side : { -1.f, 1.f })
				PathTube(Torso[EMRRiderMat::HiVis], { FVector(12.f, Side * 4.f, T / K * .72f) * K, FVector(11.f, Side * 11.f, T / K * .60f) * K, FVector(8.f, Side * 14.f, T / K * .36f) * K, FVector(9.f, Side * 9.f, T / K * .10f) * K }, .55f * K, 6);
		if (Style.Extras & MRHero::Scarf)
		{
			Torus(Torso[EMRRiderMat::Helmet], FVector(0, 0, T + 4.f * K), FVector::UpVector, 8.6f * K, 3.2f * K, 26, 10, .8f);
			for (const float Side : { -1.f, 1.f })
				for (int32 I = 0; I < 6; ++I) Box(Torso[EMRRiderMat::Helmet], FVector(-13.f - I * 1.8f, Side * (3.4f + I * .5f), T / K - 1.f - I * 6.6f) * K, FRotator(12.f, Side * 6.f, 0).Quaternion(), FVector(.45f, 3.4f, 3.9f) * K);
		}
		if (Style.Extras & MRHero::Cape)
		{
			// Hangs from the shoulders in soft folds; both sides are modelled.
			constexpr int32 Rows = 12, Cols = 14;
			auto At = [&](int32 R, int32 C, float Off)
			{
				const float V = float(R) / Rows, U = float(C) / Cols * 2.f - 1.f;
				const float Wide = FMath::Lerp(17.f, 32.f, FMath::Sqrt(V)), Fold = FMath::Sin(U * 11.f + V) * 2.4f * V;
				return FVector(-12.f - 13.f * V * V + Fold - Off, U * Wide, T / K + 2.f - V * 104.f) * K;
			};
			for (const float Side : { 1.f, -1.f })
			{
				FMRMeshSection& S = Torso[EMRRiderMat::Helmet];
				const int32 Base = S.V.Num();
				for (int32 R = 0; R <= Rows; ++R) for (int32 C = 0; C <= Cols; ++C)
				{
					S.V.Add(At(R, C, Side * .4f));
					const FVector Du = At(R, FMath::Min(C + 1, Cols), 0) - At(R, FMath::Max(C - 1, 0), 0), Dv = At(FMath::Min(R + 1, Rows), C, 0) - At(FMath::Max(R - 1, 0), C, 0);
					FVector N = FVector::CrossProduct(Du, Dv).GetSafeNormal();
					if (N.X * Side > 0) N = -N;
					S.N.Add(N);
				}
				for (int32 R = 0; R < Rows; ++R) for (int32 C = 0; C < Cols; ++C)
				{
					const int32 A = Base + R * (Cols + 1) + C, Next = A + Cols + 1;
					for (const FIntVector& F : { FIntVector(A, A + 1, Next), FIntVector(A + 1, Next + 1, Next) })
					{
						const bool bFlip = FVector::DotProduct(FVector::CrossProduct(S.V[F.Y] - S.V[F.Z], S.V[F.X] - S.V[F.Z]), S.N[F.X]) < 0;
						S.T.Append({ F.X, bFlip ? F.Z : F.Y, bFlip ? F.Y : F.Z });
					}
				}
			}
		}
		for (const EMRRiderSeg Seg : { EMRRiderSeg::ForearmL, EMRRiderSeg::ForearmR, EMRRiderSeg::ShinL, EMRRiderSeg::ShinR })
		{
			const bool bArm = Seg == EMRRiderSeg::ForearmL || Seg == EMRRiderSeg::ForearmR;
			const float L = bArm ? Dims.Forearm : Dims.Shin, R = (bArm ? 4.8f : 6.4f) * K;
			for (const float U : { .34f, .52f, .70f }) Torus(Mesh.Seg[int32(Seg)][EMRRiderMat::HiVis], FVector(L * U, 0, 0), FVector::ForwardVector, R, .5f * K, 20, 6);
		}
	}

	const auto& Palette = FMRRiderLook::Palette();
	const FLinearColor SkinTone = FMRRiderLook::SkinTones()[Style.Look.SkinTone], HairTone = FMRRiderLook::HairColours()[Style.Look.HairColour];
	// One material per look, shared by every piece.
	UMaterialInstanceDynamic* Mats[int32(EMRRiderMat::Count)] = {};
	auto MaterialFor = [&](EMRRiderMat M) -> UMaterialInstanceDynamic*
	{
		UMaterialInstanceDynamic*& Mat = Mats[int32(M)];
		if (Mat) return Mat;
		const bool bSkin = (M == EMRRiderMat::Skin || M == EMRRiderMat::Lips) && Skin;
		Mat = UMaterialInstanceDynamic::Create(bSkin ? Skin : Surface, this);
		FLinearColor C(.02f, .02f, .022f); float Metal = 0, Rough = .7f, Shine = 0;
		switch (M)
		{
		case EMRRiderMat::Skin: C = SkinTone; Rough = .55f; break;
		case EMRRiderMat::Lips: C = SkinTone * FLinearColor(.85f, .55f, .55f); Rough = .4f; break;
		case EMRRiderMat::Eye: C = FLinearColor(.8f, .78f, .74f); Rough = .2f; break;
		case EMRRiderMat::Iris: C = FLinearColor(.035f, .022f, .012f); Rough = .1f; break;
		case EMRRiderMat::Hair: C = HairTone; Rough = .65f; break;
		case EMRRiderMat::Beard: C = FMath::Lerp(SkinTone, HairTone * .6f, .45f); Rough = .8f; break;
		case EMRRiderMat::Top: C = Style.Top; Rough = Style.bHero ? .42f : .8f; break;
		case EMRRiderMat::Accent: C = Style.bHero ? Style.Mask : Palette[Style.Look.Accent]; Rough = .55f; break;
		case EMRRiderMat::Legs: C = Style.bHero ? Style.Top * .55f : Palette[Style.Look.Legs]; Rough = .8f; break;
		case EMRRiderMat::Gloves: C = Style.bHero ? Style.Mask : SkinTone; Rough = .5f; break;
		case EMRRiderMat::Shoes: C = Style.bHero ? Style.Mask : Palette[Style.Look.Shoes]; Rough = .5f; break;
		case EMRRiderMat::Helmet: C = Style.Mask; Rough = .5f; break;
		case EMRRiderMat::HiVis: C = Style.bHero ? Style.Glow : FLinearColor(.85f, .95f, .05f); Shine = Style.bHero ? 3.2f : .1f; break;
		case EMRRiderMat::Reflect: C = Style.bHero ? FMath::Lerp(Style.Mask, FLinearColor(.5f, .5f, .52f), .35f) : FLinearColor(.7f, .7f, .72f); Metal = .75f; Rough = .3f; break;
		case EMRRiderMat::Bag: C = Palette[Style.Look.Accent]; break;
		default: break;
		}
		if (bSkin) Mat->SetScalarParameterValue(TEXT("Pattern"), M == EMRRiderMat::Lips ? 1.f : 0.f);
		Mat->SetVectorParameterValue(TEXT("Color"), C);
		Mat->SetScalarParameterValue(TEXT("Metallic"), Metal);
		Mat->SetScalarParameterValue(TEXT("Roughness"), Rough);
		Mat->SetScalarParameterValue(TEXT("Emissive"), Shine);
		return Mat;
	};
	for (int32 I = 0; I < int32(EMRRiderSeg::Count); ++I)
	{
		auto* Piece = NewObject<USceneComponent>(this);
		Piece->SetupAttachment(RootComponent);
		Piece->RegisterComponent();
		Pieces.Add(Piece);
		if (!Mesh.Seg[I].NumTris()) continue;
		auto* C = NewObject<UProceduralMeshComponent>(this);
		C->SetupAttachment(Piece);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->RegisterComponent();
		int32 Section = 0;
		for (int32 M = 0; M < int32(EMRRiderMat::Count); ++M)
		{
			const FMRMeshSection& S = Mesh.Seg[I].S[M];
			if (S.T.IsEmpty()) continue;
			C->CreateMeshSection_LinearColor(Section, S.V, S.T, S.N, {}, {}, {}, false);
			C->SetMaterial(Section++, MaterialFor(EMRRiderMat(M)));
		}
		Meshes.Add(C);
	}
	Pose(0.f);
}

FVector AMRFighter::GetChest() const
{
	return Rig.IsActive() ? Rig.Bodies[0]->GetComponentLocation() : LastPose.Joint[int32(EMRRiderJoint::Chest)] - FVector(0, 0, 12);
}
FVector AMRFighter::GetHand() const { return LastPose.Joint[int32(EMRRiderJoint::HandR)]; }

void AMRFighter::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const float Dt = FMath::Min(DeltaSeconds, .05f);
	if (Rig.IsActive()) { Rig.Tick(Dt, Pieces); if (IsHero()) State.Tick(GetHero(), 0.f); return; }
	if (IsHero()) State.Tick(GetHero(), Dt); else Wander(Dt);
	if (bRemote) Drift(Dt); else Move(Dt);
	Pose(Dt);
}

FMRFightPose AMRFighter::GetPose() const
{
	FMRFightPose P;
	P.At = IsDown() ? GetChest() : GetActorLocation();
	P.Velocity = IsDown() ? FVector::ZeroVector : Velocity;
	P.Yaw = float(Aim.Yaw); P.Pitch = float(FRotator::NormalizeAxis(Aim.Pitch));
	P.Flags = (bGrounded ? FMRFightPose::Grounded : 0) | (bFlying ? FMRFightPose::Flying : 0) | (bSprint ? FMRFightPose::Sprinting : 0) | (bArmed ? FMRFightPose::Armed : 0);
	P.Health = IsDown() || !IsHero() ? 0 : uint8(FMath::Clamp(FMath::CeilToInt(State.Health / GetHero().Health * 100.f), 1, 100));
	return P;
}

void AMRFighter::Follow(const FMRFightPose& P)
{
	if (P.Serial == Told.Serial) return;
	Told = P;
	ToldAge = 0.f;
	if (P.Health == 0)
	{
		if (!IsDown()) Fall(FVector(0, 0, 250), .3f, GetChest()); // the news of it is on its way, or came before we did
		return;
	}
	if (IsDown()) Rise(P.At - FVector(0, 0, Middle), P.Yaw);
	State.Health = GetHero().Health * P.Health * .01f;
	Aim = FRotator(P.Pitch, P.Yaw, 0.f);
	bSprint = (P.Flags & FMRFightPose::Sprinting) != 0;
	bArmed = (P.Flags & FMRFightPose::Armed) != 0;
	bFlying = (P.Flags & FMRFightPose::Flying) != 0;
	const bool bWas = bGrounded;
	bGrounded = (P.Flags & FMRFightPose::Grounded) != 0;
	if (bGrounded && !bWas) Landed = 0.f;
	bFaceAim = true;
	Velocity = P.Velocity;
}

void AMRFighter::Drift(float Dt)
{
	if (Dt <= 0.f || !Told.Serial) return;
	ToldAge += Dt;
	const FVector From = GetActorLocation(), Goal = Told.At + Told.Velocity * FMath::Min(ToldAge, .2f);
	SetActorLocation(FVector::DistSquared(From, Goal) > FMath::Square(1500.) ? Goal : FMath::VInterpTo(From, Goal, Dt, 14.f));
	SetActorRotation(FMath::RInterpTo(GetActorRotation(), FRotator(0, Aim.Yaw, 0), Dt, 14.f));
	StepFeet(float(Velocity.Size2D()) / 100.f, Dt);
}

void AMRFighter::Jump()
{
	if (IsDown()) return;
	if (!bGrounded) { if (IsHero() && GetHero().Fly > 0) SetFlying(!bFlying); return; }
	Velocity.Z = FMath::Sqrt(2.f * 1700.f * 100.f * (IsHero() ? GetHero().Jump : .5f));
	bGrounded = false;
}

void AMRFighter::SetFlying(bool bOn)
{
	bFlying = bOn && IsHero() && GetHero().Fly > 0 && !IsDown();
	if (bFlying) { bGrounded = false; Velocity.Z = FMath::Max(Velocity.Z, 260.); }
}

void AMRFighter::Move(float Dt)
{
	if (Dt <= 0.f) return;
	const float Speed = 100.f * (IsHero() ? (bFlying ? GetHero().Fly * (bSprint ? 1.f : .55f) : GetHero().Speed * (bSprint ? 1.f : .5f)) : MRSim::FootSpeed(bSprint, false));
	const FVector Goal = Want.GetClampedToMaxSize(1.) * Speed;
	const FVector From = GetActorLocation();
	if (bFlying) Velocity = FMath::VInterpTo(Velocity, Goal, Dt, 3.6f);
	else
	{
		const FVector Flat = FMath::VInterpTo(FVector(Velocity.X, Velocity.Y, 0), FVector(Goal.X, Goal.Y, 0), Dt, bGrounded ? 9.f : 1.8f);
		Velocity = FVector(Flat.X, Flat.Y, bGrounded ? 0. : FMath::Max(-6000., Velocity.Z - 1700. * Dt));
	}
	FHitResult Hit;
	const FVector Step = Velocity * Dt;
	AddActorWorldOffset(Step, true, &Hit);
	if (Hit.bStartPenetrating) AddActorWorldOffset(FVector(Hit.Normal.X, Hit.Normal.Y, FMath::Max(0., Hit.Normal.Z)) * (Hit.PenetrationDepth + 1.f));
	else if (Hit.bBlockingHit)
	{
		// Thrown into a wall hard enough to hurt.
		const float Slam = -FVector::DotProduct(Velocity, Hit.Normal);
		Velocity = FVector::VectorPlaneProject(Velocity, Hit.Normal);
		AddActorWorldOffset(FVector::VectorPlaneProject(Step * (1.f - Hit.Time), Hit.Normal), true);
		if (Slam > 2600.f) Hurt(IsHero() ? Slam / 260.f : 9.f, Hit.ImpactPoint, FVector::ZeroVector);
		if (IsDown()) return;
	}
	FHitResult Below;
	FCollisionQueryParams Query(SCENE_QUERY_STAT(MRFighter), false, this);
	const FVector Here = GetActorLocation();
	const float Feet = Here.Z - Middle;
	const bool bGround = GetWorld()->LineTraceSingleByChannel(Below, FVector(Here.X, Here.Y, Feet + 60.f), FVector(Here.X, Here.Y, Feet - 60.f), ECC_Visibility, Query);
	const bool bWas = bGrounded;
	if (bGround && Velocity.Z <= 0. && Below.ImpactPoint.Z > Feet - (bGrounded ? 45.f : 2.f))
	{
		const float Fell = -Velocity.Z;
		SetActorLocation(FVector(Here.X, Here.Y, FMath::Max(Below.ImpactPoint.Z, Feet - (bWas ? 500.f * Dt : 1e6f)) + Middle));
		Velocity.Z = 0.f;
		if (bFlying && Want.Z < -.2f) bFlying = false;
		if (!bFlying) bGrounded = true;
		if (!bWas && !bFlying)
		{
			Landed = 0.f;
			if (!IsHero() && Fell > 1500.f) { Fall(FVector::ZeroVector, Fell / 700.f, Below.ImpactPoint); return; }
			if (IsHero() && Fell > 1700.f)
				if (AMREffects* Fx = AMREffects::Get(this)) { Fx->Burst(AMREffects::Dust, Below.ImpactPoint, FVector(0, 0, 60), 420.f, 10, 34.f, .9f); Fx->Play(UMREffectSound::Punch, Below.ImpactPoint, .7f); }
		}
	}
	else bGrounded = false;
	const float Face = bFaceAim ? Aim.Yaw : Velocity.SizeSquared2D() > 900. ? float(Velocity.Rotation().Yaw) : GetActorRotation().Yaw;
	SetActorRotation(FMath::RInterpTo(GetActorRotation(), FRotator(0, Face, 0), Dt, IsHero() ? 14.f : 7.f));
	StepFeet(float(FVector::Dist2D(From, GetActorLocation())) / 100.f / Dt, Dt);
}

void AMRFighter::StepFeet(float Pace, float Dt)
{
	// Long bounding strides at inhuman speed, never a blur of legs.
	if (bGrounded) Phase = FMath::Fmod(Phase + FMath::Min(Pace / MRSim::FootGait(Pace).Stride, 3.4f) * Dt * 2.f * PI, 2.f * PI);
}

void AMRFighter::Pose(float Dt)
{
	Landed = FMath::Min(1.f, Landed + Dt * 4.f);
	Swing = FMath::Min(1.f, Swing + Dt * 3.6f);
	FlyBlend = FMath::FInterpTo(FlyBlend, bFlying ? 1.f : 0.f, Dt, 6.f);
	Reach = FMath::FInterpTo(Reach, bArmed ? 1.f : 0.f, Dt, 12.f);
	const float H = Dims.Height, Pace = FMath::Min(GetPace(), 7.f), Going = FMath::Clamp(Pace / 1.2f, 0.f, 1.f);
	const auto Gait = MRSim::FootGait(Pace);
	const float Air = !bGrounded && !bFlying ? 1.f : 0.f, Crouch = .13f * FMath::Sin(PI * Landed) * (1.f - Air);
	const float Leg = Dims.Thigh + Dims.Shin + Dims.AnkleH;
	const float Fast = FlyBlend * FMath::Clamp(float(Velocity.Size()) / 1500.f, 0.f, 1.f); // lying along the line of flight
	FMRRiderTargets T;
	FVector Hip(0, 0, Leg * (.975f - .05f * Gait.Run - Gait.Bounce * Going * FMath::Abs(FMath::Cos(Phase)) - Crouch));
	T.TorsoBias = Gait.Lean * Going + .6f * Crouch + .12f * FMath::Sin(PI * Swing) * (Swing < 1.f);
	T.PoseLean = 1.22f; T.PoseWeight = Fast;
	T.HeadPitch = -.5f * Fast;
	T.BodyRoll = .04f * Gait.Run * FMath::Sin(Phase);
	T.KneeOut = .04f;
	const FVector Look = GetActorRotation().UnrotateVector(Aim.Vector());
	T.HeadYaw = bFaceAim ? FMath::Clamp(FMath::Atan2(float(Look.Y), float(Look.X)), -1.f, 1.f) : 0.f;
	const float Idle = FMath::Sin(GetWorld()->GetTimeSeconds() * 1.7f + HeroId) * (1.f - Going);
	for (int32 S = 0; S < 2; ++S)
	{
		const float Side = S ? 1.f : -1.f;
		const auto Stride = MRSim::WalkStep(Phase + (S ? PI : 0.f), Pace, 0.f);
		const float Ahead = FMath::Lerp(Gait.Reach * Stride.Ahead, S ? -.12f : .15f, Air), Lift = FMath::Lerp(Gait.Lift * Stride.Lift, S ? .09f : .17f, Air);
		const FVector Ground(Dims.FootBall * .6f + H * Ahead, Side * (Dims.HipHalf + 2.f), 1.f + H * Lift);
		const FVector Hang = Hip + FVector(-.05f * H - (S ? .07f : 0.f) * H, Side * (Dims.HipHalf + 1.f), -Leg * (S ? .86f : .97f));
		const FVector Trail = Hip + FVector(-Leg * (S ? .97f : .90f), Side * (Dims.HipHalf + 1.f), S ? 2.f : -10.f);
		T.FootBall[S] = FMath::Lerp(Ground, FMath::Lerp(Hang, Trail, Fast), FlyBlend);
		T.FootPitch[S] = FMath::Lerp(FMath::Lerp((.35f + .45f * Gait.Run) * Stride.Lift, .5f, Air), 1.3f, FlyBlend);
		const float Arm = -Stride.Ahead;
		const FVector Loose(3.f + Gait.Swing * H * Arm, Side * (Dims.ShoulderHalf + 6.f), Dims.Torso - (Dims.UpperArm + Dims.Forearm + Dims.Hand) * .95f + 5.f * FMath::Abs(Stride.Ahead) + Idle);
		const FVector Pump(16.f + .14f * H * Arm, Side * (Dims.ShoulderHalf - 2.f), Dims.Torso * .52f + .09f * H * Arm);
		const FVector Balance(14.f, Side * (Dims.ShoulderHalf + 30.f), Dims.Torso * .8f);
		// Frightened people run with their hands up.
		const FVector Fright(12.f, Side * (Dims.ShoulderHalf + 7.f), Dims.Torso * 1.32f + 4.f * FMath::Sin(Phase * 2.f + S));
		FVector Hand = FMath::Lerp(FMath::Lerp(Loose, Pump, Gait.Elbow), Balance, Air);
		if (Panic > 0.f) Hand = FMath::Lerp(Hand, Fright, FMath::Min(1.f, Panic));
		const FVector Fly = FMath::Lerp(Balance * FVector(.4, 1., .8), S ? FVector(Dims.Torso * 1.75f, 9.f, 14.f) : FVector(-Leg * .10f, -Dims.ShoulderHalf - 6.f, -4.f), Fast);
		Hand = FMath::Lerp(Hand, Fly, FlyBlend);
		const FVector Shoulder(4.f, Side * Dims.ShoulderHalf, Dims.Torso);
		if (S == 1) Hand = FMath::Lerp(Hand, Shoulder + Look * (Dims.UpperArm + Dims.Forearm) * .88f, Reach);
		if (S == SwingArm && Swing < 1.f)
		{
			// Draw back, drive through, recover.
			const float Out = Swing < .22f ? -Swing / .22f * .45f : FMath::Sin((Swing - .22f) / .78f * PI);
			Hand = FMath::Lerp(Hand, Shoulder + Look * (Dims.UpperArm + Dims.Forearm) * (.25f + .72f * Out) + FVector(0, -Side * 9.f * FMath::Max(0.f, Out), 0), FMath::Min(1.f, Swing * 8.f) * (1.f - FMath::Square(Swing)));
		}
		T.Grip[S] = Hip + Hand;
	}
	T.Hip = Hip;
	T.HeadHint = Hip + FVector(3.f + 2.f * Going + 10.f * Gait.Run, 0, Dims.Torso + Dims.Neck + 12.f);
	FMRRiderPose Local;
	MRSolveRiderPose(Dims, T, Local);
	const FTransform Frame(GetActorRotation(), GetActorLocation() - FVector(0, 0, Middle));
	for (int32 I = 0; I < int32(EMRRiderSeg::Count); ++I)
	{
		LastPose.Seg[I] = Local.Seg[I] * Frame;
		if (Pieces.IsValidIndex(I) && Pieces[I]) Pieces[I]->SetWorldTransform(LastPose.Seg[I]);
	}
	for (int32 I = 0; I < int32(EMRRiderJoint::Count); ++I) LastPose.Joint[I] = Frame.TransformPosition(Local.Joint[I]);
	LastPose.Eye = Frame.TransformPosition(Local.Eye);
}

void AMRFighter::Wander(float Dt)
{
	Panic = FMath::Max(0.f, Panic - Dt * .12f);
	Think -= Dt;
	const FVector Ahead = FRotator(0, Yaw, 0).Vector();
	FHitResult Hit;
	FCollisionQueryParams Query(SCENE_QUERY_STAT(MRFighterLook), false, this);
	if (Think <= 0.f)
	{
		Think = Mind.FRandRange(1.8f, 5.f);
		if (Panic <= 0.f) Yaw += Mind.FRandRange(-75.f, 75.f);
		Want = Panic > 0.f || Mind.FRand() < .78f ? FRotator(0, Yaw, 0).Vector() : FVector::ZeroVector; // sometimes just stands there
	}
	if (!Want.IsNearlyZero() && GetWorld()->LineTraceSingleByChannel(Hit, GetActorLocation(), GetActorLocation() + Ahead * 170.f, ECC_Visibility, Query))
	{
		Yaw = float(FVector::VectorPlaneProject(Ahead, Hit.Normal).Rotation().Yaw) + Mind.FRandRange(-20.f, 20.f);
		if (FMath::Abs(FVector::DotProduct(Ahead, Hit.Normal)) > .8f) Yaw += 110.f;
		Want = FRotator(0, Yaw, 0).Vector();
	}
	bSprint = Panic > .1f;
}

void AMRFighter::Scare(UWorld* World, const FVector& From, float Range)
{
	for (TActorIterator<AMRFighter> It(World); It; ++It)
	{
		AMRFighter* P = *It;
		const FVector Away = P->GetActorLocation() - From;
		if (P->IsHero() || P->IsDown() || Away.SizeSquared() > FMath::Square(Range)) continue;
		P->Panic = 1.6f;
		P->Yaw = float(Away.Rotation().Yaw) + P->Mind.FRandRange(-30.f, 30.f);
		P->Want = FRotator(0, P->Yaw, 0).Vector();
		P->Think = 3.f;
	}
}

void AMRFighter::Hurt(float Damage, const FVector& Point, const FVector& Push)
{
	if (IsDown()) return;
	++Hits;
	if (bRemote)
	{
		// Their game decides what it does to them; this one only shows it.
		if (AMREffects* Fx = AMREffects::Get(this); Fx && Damage >= 6.f) Fx->Bleed(Point, Push * .25f + FVector(0, 0, 120), 5);
		if (OnStruck) OnStruck(Damage, Point, Push);
		return;
	}
	if (Damage >= (IsHero() ? 6.f : .5f))
		if (AMREffects* Fx = AMREffects::Get(this)) Fx->Bleed(Point, Push * .25f + FVector(0, 0, 120), IsHero() ? 5 : 9);
	const float Before = State.Health;
	const bool bGuard = State.Guarding > 0.f;
	if (State.Hurt(Damage)) Fall(Push, Damage / FMath::Max(1.f, IsHero() ? 24.f : 2.f) - Before * .01f, Point);
	else if (!Push.IsNearlyZero()) Knock(Push * (bGuard ? .2f : .55f));
}

void AMRFighter::Fall(const FVector& Push, float Overkill, const FVector& Point)
{
	if (IsDown() || Pieces.IsEmpty()) return;
	State.Health = 0.f;
	bFlying = false;
	Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	const FVector Lift = Push.IsNearlyZero() ? FVector::ZeroVector : Push + FVector(0, 0, FMath::Min(420., 90. + Push.Size() * .25));
	const FVector Turn = FVector::CrossProduct(FVector::UpVector, Push.GetSafeNormal()) * FMath::Min(7., Push.Size() / 180.) + FMath::VRand() * .8;
	if (!Rig.Begin(this, LastPose, Dims.Height / 178.f, Velocity * .7 + Lift, Turn)) return;
	const int32 Level = AMREffects::InjuryLevel(this);
	if (Level < 2) return;
	// The piece nearest the blow goes first; a heavier one takes more with it.
	TArray<int32> Order;
	for (int32 I = 1; I < Rig.Bodies.Num(); ++I) Order.Add(I);
	Order.Sort([&](int32 A, int32 B) { return FVector::DistSquared(Rig.Bodies[A]->GetComponentLocation(), Point) < FVector::DistSquared(Rig.Bodies[B]->GetComponentLocation(), Point); });
	int32 Tear = Overkill > 2.4f ? 6 : Overkill > 1.4f ? 3 : Overkill > .85f ? 1 : 0;
	for (const int32 I : Order)
		if (Tear > 0 && Rig.Sever(I, Pieces, Push * .4 + FMath::VRand() * 260.)) --Tear;
	for (int32 I = 0; I < Order.Num() && I < 4 && Overkill > .4f; ++I)
		if (!Rig.Lost.Contains(Order[I]) && FMath::FRand() < .6f && Rig.Fracture(Order[I], Pieces, Rig.Bodies[Order[I]]->GetComponentLocation() - Push.GetSafeNormal() * 4., (-Push.GetSafeNormal() + FMath::VRand() * .5).GetSafeNormal())) break;
}

void AMRFighter::Rise(const FVector& Ground, float InYaw)
{
	Rig.Clear();
	if (IsHero()) State.Reset(GetHero()); else { State = MRHero::FState(); State.Health = 2.f; }
	Velocity = FVector::ZeroVector;
	bFlying = bGrounded = false;
	Swing = Landed = 1.f;
	LastHitBy = nullptr;
	Body->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	Yaw = InYaw;
	SetActorLocationAndRotation(Ground + FVector(0, 0, Middle + 3.f), FRotator(0, InYaw, 0), false, nullptr, ETeleportType::TeleportPhysics);
	Pose(0.f);
}

int32 AMRFighter::Strike(UWorld* World, const FMRStrike& S)
{
	if (!World) return 0;
	if (const auto* Sender = Cast<AMRFighter>(S.By); Sender && Sender->bRemote) return 0; // their game works out who they hit
	struct FFound { AMRFighter* Who; FVector At; double Far; };
	TArray<FFound> Found;
	const FVector Way = S.Way.GetSafeNormal();
	const double Limit = FMath::Cos(FMath::DegreesToRadians(FMath::Min(180.f, S.Cone)));
	for (TActorIterator<AMRFighter> It(World); It; ++It)
	{
		AMRFighter* P = *It;
		if (P == S.By || P->IsDown() || (S.Side >= 0 && P->GetSide() == S.Side)) continue;
		// The nearest of the body's joints to the line of the strike.
		FVector Best = P->GetChest();
		double Score = -2.;
		for (const FVector& J : P->LastPose.Joint)
		{
			const FVector To = J - S.From;
			const double Far = To.Size();
			if (Far > S.Range + 20.) continue;
			const double Facing = S.bRound || Far < 60. ? 1. - Far * 1e-6 : FMath::Cos(FMath::Max(0., FMath::Acos(FMath::Clamp(FVector::DotProduct(To, Way) / Far, -1., 1.)) - FMath::Atan2(12., Far)));
			if (Facing > Score) { Score = Facing; Best = J; }
		}
		if (Score < (S.bRound ? -1. : Limit)) continue;
		FHitResult Wall;
		FCollisionQueryParams Query(SCENE_QUERY_STAT(MRStrike), false, S.By);
		if (World->LineTraceSingleByChannel(Wall, S.From, Best, ECC_Visibility, Query) && FVector::DistSquared(Wall.ImpactPoint, Best) > 900.) continue;
		Found.Add({ P, Best, FVector::Dist(S.From, Best) });
	}
	Found.Sort([](const FFound& A, const FFound& B) { return A.Far < B.Far; });
	int32 N = 0;
	for (const FFound& F : Found)
	{
		if (N >= S.Most) break;
		++N;
		const float Fade = S.bRound ? 1.f - .55f * float(F.Far) / FMath::Max(1.f, S.Range) : 1.f;
		const FVector Out = S.bRound ? ((F.At - S.From).GetSafeNormal2D() + FVector(0, 0, .45)).GetSafeNormal() : Way;
		F.Who->LastHitBy = const_cast<AActor*>(S.By);
		F.Who->Hurt(S.Damage * Fade, F.At, Out * S.Force * Fade);
	}
	if (S.Damage > 0.f) Scare(World, S.From, 2600.f);
	return N;
}

AMRFighter* AMRFighter::SpawnCivilian(UWorld* World, const FVector& Ground, float InYaw)
{
	if (!World) return nullptr;
	int32 N = 0;
	AMRFighter* Oldest = nullptr;
	for (TActorIterator<AMRFighter> It(World); It; ++It)
	{
		if (It->IsHero() || It->IsActorBeingDestroyed()) continue;
		++N;
		if (!Oldest || It->CreationTime < Oldest->CreationTime) Oldest = *It;
	}
	if (N >= MostCivilians && Oldest) Oldest->Destroy();
	FActorSpawnParameters Spawn;
	Spawn.ObjectFlags |= RF_Transient;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	auto* P = World->SpawnActor<AMRFighter>(Ground + FVector(0, 0, Middle + 3.f), FRotator(0, InYaw, 0), Spawn);
	if (!P) return nullptr;
	P->Yaw = InYaw;
	P->MakeCivilian(FMath::Rand());
	if (AMREffects* Fx = AMREffects::Get(World))
	{
		Fx->Burst(AMREffects::Spark, Ground + FVector(0, 0, 90), FVector(0, 0, 60), 260.f, 14, 5.f, .5f);
		Fx->Burst(AMREffects::Dust, Ground + FVector(0, 0, 20), FVector(0, 0, 40), 180.f, 6, 28.f, .6f);
		Fx->Play(UMREffectSound::Whoosh, Ground, .8f);
	}
	return P;
}

void AMRFighter::ClearCivilians(UWorld* World)
{
	if (World) for (TActorIterator<AMRFighter> It(World); It; ++It) if (!It->IsHero()) It->Destroy();
}

bool AMRFighter::UsePower(int32 Index, bool bEcho)
{
	if (!IsHero() || IsDown() || Index < 0 || Index > 2 || (!bEcho && !State.Use(GetHero(), Index))) return false;
	if (OnPower && !bEcho) OnPower(Index);
	const MRHero::FPower& P = GetHero().Powers[Index];
	AMREffects* Fx = AMREffects::Get(this);
	const FVector Way = Aim.Vector(), From = GetChest() + FVector(0, 0, 18);
	const auto Colour = [&]() -> AMREffects::EKind
	{
		const auto& G = GetHero().Glow;
		return G.B > .9f ? (G.R > .8f ? AMREffects::Glow5 : G.R > .5f ? AMREffects::Glow3 : AMREffects::Glow0) : G.G > .9f ? AMREffects::Glow2 : G.G > .5f ? AMREffects::Glow4 : AMREffects::Glow1;
	}();
	FMRStrike S;
	S.By = this; S.Side = GetSide();
	S.From = From; S.Way = Way;
	S.Range = P.Range * 100.f; S.Cone = P.Cone;
	S.Damage = P.Damage; S.Force = P.Force * 100.f;
	// Where the aim meets the world.
	FHitResult Hit;
	FCollisionQueryParams Query(SCENE_QUERY_STAT(MRPower), false, this);
	const bool bWall = GetWorld()->LineTraceSingleByChannel(Hit, From, From + Way * S.Range, ECC_Visibility, Query);
	FVector End = bWall ? Hit.ImpactPoint : From + Way * S.Range;
	Swing = 1.f;
	switch (P.Kind)
	{
	case MRHero::EKind::Beam:
	case MRHero::EKind::Pull:
	{
		double Near = FVector::Dist(From, End);
		if (P.Kind == MRHero::EKind::Pull) { S.Force *= -1.f; }
		AMRFighter* Target = nullptr;
		for (TActorIterator<AMRFighter> It(GetWorld()); It; ++It)
			if (*It != this && !It->IsDown() && It->GetSide() != S.Side)
			{
				const FVector To = It->GetChest() - From;
				if (To.Size() < Near + 60. && FVector::DotProduct(To.GetSafeNormal(), Way) > FMath::Cos(FMath::DegreesToRadians(P.Cone) + FMath::Atan2(30., To.Size()))) { Near = To.Size(); Target = *It; }
			}
		if (Target) End = Target->GetChest();
		Strike(GetWorld(), S);
		if (Fx)
		{
			Fx->Beam(Colour, GetHand(), End, P.Kind == MRHero::EKind::Pull ? 5.f : 8.f, .16f);
			Fx->Burst(AMREffects::Spark, End, FVector(0, 0, 90), 260.f, 5, 4.f, .35f);
			Fx->Play(UMREffectSound::Zap, From, .8f);
		}
		break;
	}
	case MRHero::EKind::Swing:
		SwingArm = 1 - SwingArm;
		Swing = .12f;
		S.Most = 4;
		{
			const int32 N = Strike(GetWorld(), S);
			if (Fx) Fx->Play(N ? UMREffectSound::Punch : UMREffectSound::Whoosh, From, N ? 1.f : .5f);
			if (Fx && P.Range > 8.f) for (int32 I = 0; I < 5; ++I) Fx->Beam(Colour, From, From + (Way + FMath::VRand() * .22).GetSafeNormal() * S.Range * .8f, 5.f, .2f);
		}
		break;
	case MRHero::EKind::Slam:
		S.bRound = true; S.Most = 20;
		Strike(GetWorld(), S);
		if (Fx)
		{
			const FVector Feet = GetActorLocation() - FVector(0, 0, Middle - 10.f);
			for (int32 I = 0; I < 26; ++I) { const FVector Out = FRotator(0, I * 360.f / 26.f, 0).Vector(); Fx->Beam(Colour, Feet + Out * 60., Feet + Out * S.Range + FVector(0, 0, 30), 11.f, .42f); }
			Fx->Burst(AMREffects::Dust, Feet, FVector(0, 0, 90), 1000.f, 22, 60.f, 1.1f);
			Fx->Play(UMREffectSound::Boom, From, .8f);
		}
		break;
	case MRHero::EKind::Bomb:
		S.From = End - Way * 30.; S.bRound = true; S.Range = P.Cone * 100.f; S.Most = 20;
		Strike(GetWorld(), S);
		if (Fx) { Fx->Beam(Colour, GetHand(), End, 6.f, .22f); Fx->Blast(S.From, FMath::Clamp(P.Cone / 9.f, .4f, 1.f)); }
		break;
	case MRHero::EKind::Dash:
	{
		// Straight through, stopping short of walls.
		const FVector Flat = FVector(Way.X, Way.Y, bFlying ? Way.Z : 0.).GetSafeNormal();
		const FVector Start = GetActorLocation();
		FHitResult Stop;
		FCollisionShape Shape = FCollisionShape::MakeSphere(26.f);
		const FVector Goal = Start + Flat * S.Range;
		const bool bStop = GetWorld()->SweepSingleByChannel(Stop, Start, Goal, FQuat::Identity, ECC_Visibility, Shape, Query);
		S.Way = Flat; S.Most = 6;
		Strike(GetWorld(), S);
		const FVector Arrive = bStop ? Stop.Location - Flat * 20. : Goal;
		if (!bRemote) { SetActorLocation(Arrive); Velocity = Flat * GetHero().Speed * 100.; }
		if (Fx) { for (int32 I = 0; I < 5; ++I) Fx->Beam(Colour, Start + FVector(0, 0, I * 28 - 60), Arrive + FVector(0, 0, I * 28 - 60), 7.f, .3f); Fx->Play(UMREffectSound::Whoosh, Start); }
		break;
	}
	case MRHero::EKind::Guard:
		if (Fx) { for (int32 I = 0; I < 18; ++I) Fx->Burst(Colour, GetActorLocation(), FRotator(0, I * 20.f, 0).Vector() * 260. + FVector(0, 0, 200), 60.f, 1, 8.f, .7f); Fx->Play(UMREffectSound::Zap, From, .6f); }
		break;
	}
	return true;
}
