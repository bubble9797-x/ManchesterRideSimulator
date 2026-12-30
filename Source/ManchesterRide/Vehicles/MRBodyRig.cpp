#include "Vehicles/MRBodyRig.h"

#include "Components/CapsuleComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "PhysicsEngine/PhysicsConstraintComponent.h"
#include "ProceduralMeshComponent.h"
#include "World/MREffects.h"

namespace
{
	using J = EMRRiderJoint;
	// In EMRRiderSeg order. Dimensions are for a 178 cm person and scaled to the one at hand.
	struct FLink { J A, B; int32 Parent; float Radius, Mass, Swing, Side, Twist, Tear; int32 Bones; };
	const FLink Links[] = {
		{ J::Pelvis, J::Chest, -1, 15, 32, 0, 0, 0, 1e9f, 0 },
		{ J::Neck, J::Head, 0, 5, 2, 24, 20, 24, 3400, 1 },
		{ J::Head, J::HeadTop, 1, 11, 5, 28, 20, 32, 1e9f, 0 },
		{ J::ShL, J::ElbowL, 0, 5, 2.4f, 85, 75, 50, 2500, 1 }, { J::ShR, J::ElbowR, 0, 5, 2.4f, 85, 75, 50, 2500, 1 },
		{ J::ElbowL, J::WristL, 3, 4, 1.6f, 65, 5, 10, 2100, 2 }, { J::ElbowR, J::WristR, 4, 4, 1.6f, 65, 5, 10, 2100, 2 },
		{ J::WristL, J::HandL, 5, 4, .7f, 28, 25, 20, 2000, 2 }, { J::WristR, J::HandR, 6, 4, .7f, 28, 25, 20, 2000, 2 },
		{ J::HipL, J::KneeL, 0, 8, 8, 62, 38, 28, 3000, 1 }, { J::HipR, J::KneeR, 0, 8, 8, 62, 38, 28, 3000, 1 },
		{ J::KneeL, J::AnkleL, 9, 6, 4, 65, 5, 7, 2300, 2 }, { J::KneeR, J::AnkleR, 10, 6, 4, 65, 5, 7, 2300, 2 },
		{ J::AnkleL, J::ToeL, 11, 5, 1, 26, 14, 12, 2100, 2 }, { J::AnkleR, J::ToeR, 12, 5, 1, 26, 14, 12, 2100, 2 }
	};
	static_assert(UE_ARRAY_COUNT(Links) == int32(EMRRiderSeg::Count));
}

int32 FMRBodyRig::ParentOf(int32 Piece) { return Links[Piece].Parent; }
float FMRBodyRig::TearSpeed(int32 Piece) { return Links[Piece].Tear; }

void FMRBodyRig::Clear()
{
	for (UPhysicsConstraintComponent* Joint : Joints) if (Joint) Joint->DestroyComponent();
	for (UCapsuleComponent* Part : Bodies) if (Part) Part->DestroyComponent();
	for (UProceduralMeshComponent* Wound : Wounds) if (Wound) Wound->DestroyComponent();
	Joints.Reset(); Bodies.Reset(); Wounds.Reset(); Offsets.Reset();
	Lost.Reset(); Broken.Reset(); Bleeding.Reset();
	Time = Drip = 0.f;
}

bool FMRBodyRig::Begin(AActor* Owner, const FMRRiderPose& Pose, float Scale, const FVector& Velocity, const FVector& Spin)
{
	Clear();
	Body = Owner;
	Size = Scale;
	for (const FLink& L : Links)
	{
		const int32 I = Bodies.Num();
		const FVector A = Pose.Joint[int32(L.A)], B = Pose.Joint[int32(L.B)];
		const FVector Axis = (B - A).GetSafeNormal(), Centre = (A + B) * .5;
		auto* Part = NewObject<UCapsuleComponent>(Owner);
		Part->InitCapsuleSize(L.Radius * Scale, FMath::Max(double(L.Radius * Scale), (B - A).Size() * .5));
		Part->SetWorldLocationAndRotation(Centre, FRotationMatrix::MakeFromZ(Axis).ToQuat());
		Part->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		Part->SetCollisionObjectType(ECC_PhysicsBody);
		Part->SetCollisionResponseToAllChannels(ECR_Ignore);
		Part->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Block);
		Part->SetCollisionResponseToChannel(ECC_WorldDynamic, ECR_Block);
		Part->SetCollisionResponseToChannel(ECC_PhysicsBody, ECR_Block);
		Part->SetLinearDamping(.12f);
		Part->SetAngularDamping(1.8f);
		Part->SetNotifyRigidBodyCollision(true);
		Part->RegisterComponent();
		Bodies.Add(Part);
		Part->SetMassOverrideInKg(NAME_None, L.Mass, true);
		Part->SetUseCCD(true);
		Part->SetSimulatePhysics(true);
		if (!Part->IsSimulatingPhysics()) { Clear(); return false; }
		Offsets.Add(Pose.Seg[I].GetRelativeTransform(Part->GetComponentTransform()));
		Part->SetPhysicsLinearVelocity(Velocity + FVector::CrossProduct(Spin, Centre - Pose.Joint[0]));
		Part->SetPhysicsAngularVelocityInRadians(Spin);
		if (L.Parent < 0) continue;
		auto* Joint = NewObject<UPhysicsConstraintComponent>(Owner);
		// Swing 1 follows the current bend plane on elbows and knees.
		const FVector ParentAxis = Bodies[L.Parent]->GetUpVector();
		Joint->SetWorldLocationAndRotation(A, FRotationMatrix::MakeFromXY(Axis, ParentAxis).ToQuat());
		Joint->SetDisableCollision(true);
		Joint->SetLinearXLimit(LCM_Locked, 0);
		Joint->SetLinearYLimit(LCM_Locked, 0);
		Joint->SetLinearZLimit(LCM_Locked, 0);
		Joint->SetAngularSwing1Limit(ACM_Limited, L.Swing);
		Joint->SetAngularSwing2Limit(ACM_Limited, L.Side);
		Joint->SetAngularTwistLimit(ACM_Limited, L.Twist);
		Joint->SetAngularDriveMode(EAngularDriveMode::SLERP);
		Joint->SetOrientationDriveSLERP(true);
		Joint->SetAngularVelocityDriveSLERP(true);
		Joint->SetAngularDriveParams(160.f, 18.f, 1200.f);
		Joint->RegisterComponent();
		Joint->SetConstrainedComponents(Bodies[L.Parent], NAME_None, Part, NAME_None);
		Joints.Add(Joint);
	}
	return true;
}

void FMRBodyRig::Tick(float DeltaSeconds, const TArray<TObjectPtr<USceneComponent>>& Pieces)
{
	if (!IsActive()) return;
	const float Previous = Time;
	Time += DeltaSeconds;
	// Muscles brace for a moment, then go loose.
	if (Previous < .32f && Time >= .32f)
		for (UPhysicsConstraintComponent* Joint : Joints) Joint->SetAngularDriveParams(0.f, 6.f, 200.f);
	for (int32 I = 0; I < Bodies.Num() && I < Pieces.Num(); ++I)
		if (Pieces[I]) Pieces[I]->SetWorldTransform(Offsets[I] * Bodies[I]->GetComponentTransform());
	Drip -= DeltaSeconds;
	if (Bleeding.IsEmpty() || Drip > 0.f) return;
	Drip = .035f;
	AMREffects* Fx = Body.IsValid() ? AMREffects::Get(Body.Get()) : nullptr;
	const float Beat = .35f + .65f * FMath::Square(FMath::Sin(Time * 7.5f));
	for (FBleed& B : Bleeding)
	{
		B.Left -= .035f;
		if (Fx && B.On.IsValid())
			Fx->Bleed(B.On->GetComponentTransform().TransformPosition(B.At), B.On->GetComponentTransform().TransformVectorNoScale(B.Way) * (260.f * B.Strength * Beat * FMath::Min(1.f, B.Left)), B.Strength > .6f ? 2 : 1);
	}
	Bleeding.RemoveAllSwap([](const FBleed& B) { return B.Left <= 0.f || !B.On.IsValid(); });
}

void FMRBodyRig::Push(const FVector& From, float Speed)
{
	for (UCapsuleComponent* Part : Bodies)
	{
		const FVector Way = Part->GetComponentLocation() - From;
		const float Near = 1.f / (1.f + float(Way.SizeSquared()) / 90000.f);
		Part->SetPhysicsLinearVelocity((Way.GetSafeNormal() + FVector(0, 0, .55)) * Speed * Near, true);
		Part->SetPhysicsAngularVelocityInRadians(FMath::VRand() * 9.f * Near, true);
	}
}

bool FMRBodyRig::Sever(int32 Piece, const TArray<TObjectPtr<USceneComponent>>& Pieces, const FVector& Kick)
{
	if (!Bodies.IsValidIndex(Piece) || !Pieces.IsValidIndex(Piece) || Links[Piece].Parent < 0 || Links[Piece].Tear > 1e8f || Lost.Contains(Piece)) return false;
	const FLink& L = Links[Piece];
	UCapsuleComponent* Part = Bodies[Piece];
	const FVector Way = Part->GetUpVector(), At = Part->GetComponentLocation() - Way * Part->GetScaledCapsuleHalfHeight();
	Joints[Piece - 1]->BreakConstraint();
	Lost.Add(Piece);
	const float R = L.Radius * Size * 1.02f;
	// The stump on the body, and the end of the piece that came off.
	AddWound(Pieces[L.Parent], At + Way * (L.Parent ? .5f : 5.f) * Size, Way, R, L.Bones, false);
	AddWound(Pieces[Piece], At + Way * R * .35f, -Way, R, L.Bones, false);
	Part->AddImpulse(Kick, NAME_None, true);
	if (AMREffects* Fx = Body.IsValid() ? AMREffects::Get(Body.Get()) : nullptr)
	{
		Fx->Bleed(At, Way * 260. + Kick * .3, 26);
		Fx->Burst(AMREffects::Flesh, At, Way * 180. + Kick * .3, 240.f, 7, 3.6f, 1.6f);
		Fx->Play(UMREffectSound::Splat, At);
		Fx->Play(UMREffectSound::Crack, At, .7f);
	}
	return true;
}

bool FMRBodyRig::Fracture(int32 Piece, const TArray<TObjectPtr<USceneComponent>>& Pieces, const FVector& At, const FVector& Out)
{
	if (!Bodies.IsValidIndex(Piece) || !Pieces.IsValidIndex(Piece) || Piece < 3 || Broken.Contains(Piece) || Broken.Num() >= 5) return false;
	Broken.Add(Piece);
	AddWound(Pieces[Piece], At, Out, Links[Piece].Radius * Size * .62f, 1, true);
	if (AMREffects* Fx = Body.IsValid() ? AMREffects::Get(Body.Get()) : nullptr)
	{
		Fx->Bleed(At, Out * 220., 14);
		Fx->Play(UMREffectSound::Crack, At, .8f);
	}
	return true;
}

void FMRBodyRig::AddWound(USceneComponent* On, const FVector& At, const FVector& Way, float R, int32 Bones, bool bOpen)
{
	AActor* Owner = Body.Get();
	if (!Owner || !On) return;
	using namespace MRMeshKit;
	enum { Muscle, Deep, Fat, Bone, Marrow, Tendon, Vein, Parts };
	FMRMeshSection S[Parts];
	// Built around the origin with the wound facing +X.
	const FVector X = FVector::ForwardVector;
	const FQuat Face = FRotationMatrix::MakeFromZ(X).ToQuat();
	auto Round = [](float Angle, float Radius) { return FVector(0., FMath::Cos(Angle) * Radius, FMath::Sin(Angle) * Radius); };
	auto Rand = [](float A, float B) { return FMath::FRandRange(A, B); };
	Ellipsoid(S[Deep], FVector::ZeroVector, FVector(R * .97f, R * .97f, R * .34f), Face, 20, 10);
	Torus(S[Fat], FVector::ZeroVector, X, R * .9f, R * .09f, 28, 8);
	// Bundles of muscle, cut at different lengths.
	const int32 Bundles = bOpen ? 5 : 8;
	for (int32 K = 0; K < Bundles; ++K)
	{
		const float A = 2.f * PI * K / Bundles + Rand(-.2f, .2f);
		Ellipsoid(S[K % 3 ? Muscle : Deep], Round(A, R * .58f) + X * R * Rand(.10f, .30f), FVector(R * .25f, R * .22f, R * Rand(.22f, .42f)), Face, 10, 7);
	}
	// Torn edge.
	for (int32 K = 0; K < 13; ++K)
	{
		const float A = 2.f * PI * K / 13.f + Rand(-.12f, .12f);
		Tube(S[K % 2 ? Muscle : Fat], Round(A, R * .90f), Round(A, R * Rand(.86f, 1.12f)) + X * R * Rand(.16f, .5f), R * .10f, R * .015f, 5);
	}
	// Bone: a splintered shaft with marrow inside.
	for (int32 K = 0; K < Bones; ++K)
	{
		const FVector Off = Bones > 1 ? Round(K ? PI * .5f : -PI * .5f, R * .32f) : FVector::ZeroVector;
		const float Br = R * (Bones > 1 ? (K ? .15f : .20f) : .27f), Len = R * (bOpen ? Rand(1.5f, 2.1f) : Rand(.75f, 1.25f));
		const FVector Tip = Off + X * Len + Round(Rand(0.f, 6.28f), R * (bOpen ? .55f : .08f));
		Tube(S[Bone], Off - X * R * .3f, Tip, Br, Br * .92f, 14);
		const FVector Run = (Tip - Off).GetSafeNormal();
		Ellipsoid(S[Marrow], Tip, FVector(Br * .62f, Br * .62f, Br * .18f), FRotationMatrix::MakeFromZ(Run).ToQuat(), 10, 6);
		for (int32 N = 0; N < 5; ++N)
		{
			const FVector Rim = Tip + FRotationMatrix::MakeFromX(Run).TransformVector(Round(2.f * PI * N / 5.f, Br * .74f));
			Tube(S[Bone], Rim - Run * Br * .4f, Rim + Run * Br * Rand(.4f, 1.7f), Br * .3f, Br * .02f, 5);
		}
	}
	// Tendons hang out and curl; veins are thinner and darker.
	for (int32 K = 0; K < (bOpen ? 3 : 6); ++K)
	{
		const float A = Rand(0.f, 6.28f), Len = R * Rand(.9f, 2.3f), Curl = Rand(-.9f, .9f);
		TArray<FVector> Line;
		for (int32 N = 0; N <= 6; ++N)
		{
			const float T = N / 6.f;
			Line.Add(Round(A + Curl * T * T, R * (.45f + .28f * T)) + X * Len * (T - .32f * T * T));
		}
		PathTube(S[Tendon], Line, R * Rand(.045f, .085f), 6);
		if (K < 3)
		{
			for (FVector& P : Line) P = FVector(P.X * .7, -P.Z * .8, P.Y * .8);
			PathTube(S[Vein], Line, R * .035f, 5);
		}
	}
	auto* Mesh = NewObject<UProceduralMeshComponent>(Owner);
	Mesh->SetupAttachment(On);
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->RegisterComponent();
	Mesh->SetWorldLocationAndRotation(At, FRotationMatrix::MakeFromX(Way).ToQuat());
	Mesh->ComponentTags.Add(TEXT("Wound"));
	static TWeakObjectPtr<UMaterialInterface> Surface;
	if (!Surface.IsValid()) Surface = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/MR/Materials/M_MRSurface.M_MRSurface"));
	struct FWet { FLinearColor Colour; float Rough; };
	const FWet Looks[Parts] = {
		{ { .34f, .022f, .022f }, .24f }, { { .13f, .006f, .008f }, .16f }, { { .62f, .36f, .13f }, .35f }, { { .80f, .72f, .55f }, .42f },
		{ { .30f, .05f, .045f }, .3f }, { { .74f, .55f, .46f }, .22f }, { { .10f, .008f, .045f }, .2f } };
	for (int32 K = 0; K < Parts; ++K)
	{
		Mesh->CreateMeshSection_LinearColor(K, S[K].V, S[K].T, S[K].N, {}, {}, {}, false);
		if (!Surface.IsValid()) continue;
		auto* Mat = UMaterialInstanceDynamic::Create(Surface.Get(), Owner);
		Mat->SetVectorParameterValue(TEXT("Color"), Looks[K].Colour);
		Mat->SetScalarParameterValue(TEXT("Metallic"), 0.f);
		Mat->SetScalarParameterValue(TEXT("Roughness"), Looks[K].Rough);
		Mat->SetScalarParameterValue(TEXT("Emissive"), 0.f);
		Mesh->SetMaterial(K, Mat);
	}
	Wounds.Add(Mesh);
	Bleeding.Add({ On, On->GetComponentTransform().InverseTransformPosition(At), On->GetComponentTransform().InverseTransformVectorNoScale(Way), bOpen ? 3.f : 6.f, bOpen ? .4f : 1.f });
}
