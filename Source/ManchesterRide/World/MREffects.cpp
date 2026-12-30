#include "World/MREffects.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Core/MRGameInstance.h"
#include "Core/MRSaveGame.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	constexpr int32 MostBits = 700, MostStains = 220, MostBeams = 40;
	struct FEffectLook { FLinearColor Colour; float Rough, Shine, Gravity, Drag; };
	const FEffectLook EffectLooks[AMREffects::KindCount] = {
		{ { .30f, .004f, .006f }, .12f, 0.f, 980.f, .1f },   // blood
		{ { .24f, .02f, .022f }, .25f, 0.f, 980.f, .1f },    // flesh
		{ { 1.f, .30f, .03f }, .9f, 9.f, -260.f, 2.6f },     // fire
		{ { 1.f, .52f, .10f }, .9f, 14.f, 620.f, .3f },      // ember
		{ { .045f, .045f, .05f }, 1.f, 0.f, -210.f, 2.2f },  // smoke
		{ { 1.f, .95f, .8f }, .5f, 12.f, 500.f, .4f },       // spark
		{ { .30f, .27f, .23f }, 1.f, 0.f, 60.f, 2.8f },      // dust
		{ { .10f, .55f, 1.f }, .4f, 9.f, 0.f, 1.f },         // beam colours
		{ { 1.f, .12f, .10f }, .4f, 9.f, 0.f, 1.f },
		{ { .55f, 1.f, .12f }, .4f, 9.f, 0.f, 1.f },
		{ { .70f, .20f, 1.f }, .4f, 9.f, 0.f, 1.f },
		{ { 1.f, .72f, .15f }, .4f, 9.f, 0.f, 1.f },
		{ { .85f, .95f, 1.f }, .4f, 9.f, 0.f, 1.f },
		{ { .13f, .002f, .003f }, .16f, 0.f, 0.f, 0.f },     // stain
	};
}

void UMREffectSound::Cue(ECue Id, float Volume)
{
	Asked[Id].store(FMath::Clamp(Volume, 0.f, 1.f));
}

bool UMREffectSound::Init(int32& SampleRate)
{
	NumChannels = 1;
	Rate = float(SampleRate);
	return true;
}

int32 UMREffectSound::OnGenerateAudio(float* Out, int32 Count)
{
	// From Hz, to Hz, seconds, noise share, gain, brightness of the noise
	static const float Cues[CueCount][6] = {
		{ 95, 28, 1.9f, .72f, .95f, .06f }, { 170, 60, .22f, .8f, .5f, .16f }, { 900, 180, .09f, .75f, .5f, .5f }, { 420, 70, .20f, .8f, .6f, .42f },
		{ 1700, 240, .26f, .25f, .34f, .7f }, { 130, 48, .17f, .6f, .75f, .14f }, { 260, 620, .38f, .92f, .28f, .12f } };
	for (int32 I = 0; I < CueCount; ++I)
		if (const float Volume = Asked[I].exchange(0.f); Volume > 0.f)
			Voices[Next++ % UE_ARRAY_COUNT(Voices)] = { I, 0.f, Volume, 0.f, 0.f };
	for (int32 N = 0; N < Count; ++N)
	{
		float Sum = 0;
		for (FVoice& V : Voices)
		{
			const float* C = Cues[V.Id];
			if (V.Age >= C[2]) continue;
			const float T = V.Age / C[2];
			V.Age += 1.f / Rate;
			V.Phase = FMath::Frac(V.Phase + FMath::Lerp(C[0], C[1], FMath::Sqrt(T)) / Rate);
			Seed = Seed * 1664525u + 1013904223u;
			V.Low += (int32(Seed) * (1.f / 2147483648.f) - V.Low) * FMath::Lerp(C[5], C[5] * .3f, T);
			const float Hiss = V.Low * FMath::Min(4.f, .8f / FMath::Sqrt(C[5]));
			Sum += FMath::Lerp(FMath::Sin(2 * PI * V.Phase), Hiss, C[3]) * C[4] * V.Gain * FMath::Pow(1 - T, 2.2f) * FMath::Min(1.f, V.Age * 900);
		}
		Out[N] = FMath::Tanh(Sum * 1.4f) * .85f;
	}
	return Count;
}

AMREffects::AMREffects()
{
	PrimaryActorTick.bCanEverTick = true;
	SetReplicates(false);
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Sound = CreateDefaultSubobject<UMREffectSound>(TEXT("Sound"));
	Sound->bAllowSpatialization = false;
	Sound->SetupAttachment(RootComponent);
	Flash = CreateDefaultSubobject<UPointLightComponent>(TEXT("Flash"));
	Flash->SetupAttachment(RootComponent);
	Flash->SetUsingAbsoluteLocation(true);
	Flash->SetLightColor(FLinearColor(1.f, .55f, .22f));
	Flash->SetAttenuationRadius(4500.f);
	Flash->SetCastShadows(false);
	Flash->SetVisibility(false);
	static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereFinder(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderFinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> PaintFinder(TEXT("/Game/MR/Materials/M_MRCity.M_MRCity"));
	Sphere = SphereFinder.Object;
	Cube = CubeFinder.Object;
	Cylinder = CylinderFinder.Object;
	Paint = PaintFinder.Object;
}

AMREffects* AMREffects::Get(const UObject* Context)
{
	UWorld* World = Context ? Context->GetWorld() : nullptr;
	if (!World || World->GetNetMode() == NM_DedicatedServer || World->bIsTearingDown) return nullptr;
	for (TActorIterator<AMREffects> It(World); It; ++It) return *It;
	FActorSpawnParameters Spawn;
	Spawn.ObjectFlags |= RF_Transient;
	return World->SpawnActor<AMREffects>(Spawn);
}

int32 AMREffects::InjuryLevel(const UObject* Context)
{
	const UWorld* World = Context ? Context->GetWorld() : nullptr;
	const UMRGameInstance* Game = World ? World->GetGameInstance<UMRGameInstance>() : nullptr;
	const UMRSaveGame* Profile = Game ? Game->GetProfile() : nullptr;
	return Profile ? FMath::Clamp(Profile->Injuries, 0, 2) : 2;
}

void AMREffects::BeginPlay()
{
	Super::BeginPlay();
	for (int32 K = 0; K < KindCount; ++K)
	{
		auto* C = NewObject<UInstancedStaticMeshComponent>(this);
		C->SetMobility(EComponentMobility::Movable);
		C->SetStaticMesh(K == Stain ? Cylinder : K == Flesh || K == Ember || K >= Glow0 ? Cube : Sphere);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetCanEverAffectNavigation(false);
		C->SetCastShadow(K == Flesh || K == Smoke);
		C->SetupAttachment(RootComponent);
		C->RegisterComponent();
		if (auto* M = Paint ? C->CreateDynamicMaterialInstance(0, Paint) : nullptr)
		{
			M->SetVectorParameterValue(TEXT("Color"), EffectLooks[K].Colour);
			M->SetScalarParameterValue(TEXT("Roughness"), EffectLooks[K].Rough);
			M->SetScalarParameterValue(TEXT("Emissive"), EffectLooks[K].Shine);
		}
		Batches.Add(C);
	}
	Frames.SetNum(KindCount);
	Sound->Start();
}

void AMREffects::EndPlay(const EEndPlayReason::Type Reason)
{
	Sound->Stop();
	Super::EndPlay(Reason);
}

void AMREffects::Burst(EKind Kind, const FVector& At, const FVector& Velocity, float Spread, int32 Count, float Size, float Life)
{
	for (int32 I = 0; I < Count && Bits.Num() < MostBits; ++I)
	{
		const float Left = Life * FMath::FRandRange(.55f, 1.f);
		Bits.Add({ At, Velocity + FMath::VRand() * Spread * FMath::FRandRange(.2f, 1.f), Left, Left, Size * FMath::FRandRange(.5f, 1.25f), uint8(Kind) });
	}
}

void AMREffects::Bleed(const FVector& At, const FVector& Velocity, int32 Count)
{
	if (InjuryLevel(this) > 0) Burst(Blood, At, Velocity, 90.f + .35f * Velocity.Size(), Count, 3.2f, 3.f);
}

void AMREffects::Blast(const FVector& At, float Size)
{
	Burst(Fire, At, FVector(0, 0, 260) * Size, 1250.f * Size, 60, 95.f * Size, .75f);
	Burst(Smoke, At, FVector(0, 0, 420) * Size, 760.f * Size, 34, 120.f * Size, 2.6f);
	Burst(Ember, At, FVector(0, 0, 520) * Size, 1500.f * Size, 46, 9.f * Size, 1.7f);
	Burst(Dust, At - FVector(0, 0, 40), FVector::ZeroVector, 1100.f * Size, 26, 60.f * Size, 1.5f);
	Flash->SetWorldLocation(At + FVector(0, 0, 90));
	FlashLeft = FlashFull = .5f;
	FlashPower = 260000.f * Size;
	Play(UMREffectSound::Boom, At, 1.f);
	if (APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0))
	{
		const float Near = PC->PlayerCameraManager ? FMath::GetMappedRangeValueClamped(FVector2f(500.f, 5000.f), FVector2f(1.f, 0.f), float(FVector::Dist(At, PC->PlayerCameraManager->GetCameraLocation()))) : 0.f;
		if (Near > 0.f) PC->PlayDynamicForceFeedback(Near, .45f, true, true, true, true);
	}
}

void AMREffects::Beam(EKind Kind, const FVector& From, const FVector& To, float Width, float Life)
{
	if (Beams.Num() < MostBeams) Beams.Add({ From, To, Life, Life, Width, uint8(Kind) });
}

void AMREffects::Play(UMREffectSound::ECue Id, const FVector& At, float Volume)
{
	const APlayerCameraManager* View = UGameplayStatics::GetPlayerCameraManager(this, 0);
	const double Far = View ? FVector::Dist(At, View->GetCameraLocation()) : 0.;
	const float Loud = Volume / (1.f + FMath::Square(float(Far) / (Id == UMREffectSound::Boom ? 6000.f : 1800.f)));
	if (Loud > .02f) Sound->Cue(Id, Loud);
}

int32 AMREffects::CountOf(EKind Kind) const
{
	int32 N = 0;
	for (const FBit& B : Bits) N += B.Kind == Kind;
	return N;
}

void AMREffects::AddStain(const FVector& At, const FVector& Normal, float Size)
{
	const FTransform Mark(FRotationMatrix::MakeFromZX(Normal, FMath::VRand()).ToQuat(), At + Normal * FMath::FRandRange(.35f, .7f), FVector(Size * FMath::FRandRange(.6f, 1.3f), Size, .4f) * .01f);
	if (Stains.Num() < MostStains) Stains.Add(Mark);
	else { Stains[NextStain] = Mark; NextStain = (NextStain + 1) % MostStains; }
	bStainsMoved = true;
}

void AMREffects::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const float Dt = FMath::Min(DeltaSeconds, .05f);
	if (FlashLeft > 0.f)
	{
		FlashLeft -= Dt;
		Flash->SetVisibility(FlashLeft > 0.f);
		Flash->SetIntensity(FlashPower * FMath::Square(FMath::Max(0.f, FlashLeft / FlashFull)));
	}
	FCollisionQueryParams Query(SCENE_QUERY_STAT(MREffects), false);
	int32 Traces = 0;
	for (int32 I = Bits.Num() - 1; I >= 0; --I)
	{
		FBit& B = Bits[I];
		const FEffectLook& Look = EffectLooks[B.Kind];
		B.Life -= Dt;
		B.Vel.Z -= Look.Gravity * Dt;
		B.Vel *= FMath::Exp(-Look.Drag * Dt);
		const FVector Next = B.Pos + B.Vel * Dt;
		// Wet bits leave a mark where they land; only a share is traced each frame.
		if ((B.Kind == Blood || B.Kind == Flesh) && B.Vel.Z < 0.f && Traces < 60)
		{
			++Traces;
			FHitResult Hit;
			if (GetWorld()->LineTraceSingleByChannel(Hit, B.Pos, Next + B.Vel.GetSafeNormal() * 4.f, ECC_Visibility, Query))
			{
				AddStain(Hit.ImpactPoint, Hit.ImpactNormal, B.Size * FMath::FRandRange(2.5f, 6.5f));
				if (B.Kind == Flesh) { B.Vel = FVector::ZeroVector; B.Pos = Hit.ImpactPoint; B.Kind = Flesh; B.Life = FMath::Min(B.Life, .05f); }
				else B.Life = 0.f;
			}
		}
		B.Pos = Next;
		if (B.Life <= 0.f) Bits.RemoveAtSwap(I, 1, EAllowShrinking::No);
	}
	for (FBeam& B : Beams) B.Life -= Dt;
	Beams.RemoveAllSwap([](const FBeam& B) { return B.Life <= 0.f; });

	for (auto& F : Frames) F.Reset();
	for (const FBit& B : Bits)
	{
		const float T = B.Life / B.Full;
		const bool bPuff = B.Kind == Fire || B.Kind == Smoke || B.Kind == Dust;
		const float Size = B.Size * (bPuff ? FMath::Sin(PI * FMath::Clamp(FMath::Sqrt(1.f - T) * .92f + .08f, 0.f, 1.f)) : FMath::Min(1.f, T * 3.f));
		const bool bStreak = !bPuff && B.Kind != Flesh && B.Vel.SizeSquared() > 10000.;
		Frames[B.Kind].Emplace(bStreak ? B.Vel.Rotation().Quaternion() : FQuat::Identity, B.Pos, FVector(bStreak ? Size * 1.9f : Size, Size, Size) * .01f);
	}
	for (const FBeam& B : Beams)
	{
		const FVector Way = B.To - B.From;
		const float W = B.Width * FMath::Sqrt(FMath::Max(0.f, B.Life / B.Full));
		Frames[B.Kind].Emplace(Way.Rotation().Quaternion(), (B.From + B.To) * .5, FVector(Way.Size(), W, W) * .01);
	}
	for (int32 K = 0; K < KindCount; ++K)
	{
		if (K == Stain && !bStainsMoved) continue;
		UInstancedStaticMeshComponent* C = Batches[K];
		const TArray<FTransform>& F = K == Stain ? Stains : Frames[K];
		const int32 Had = C->GetInstanceCount();
		if (F.Num() > Had) C->AddInstances(TArray<FTransform>(F.GetData() + Had, F.Num() - Had), false, true);
		else for (int32 N = Had - 1; N >= F.Num(); --N) C->RemoveInstance(N);
		if (F.Num()) C->BatchUpdateInstancesTransforms(0, F, true, true, true);
	}
	bStainsMoved = false;
}
