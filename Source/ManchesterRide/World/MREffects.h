#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Components/SynthComponent.h"
#include <atomic>
#include "MREffects.generated.h"

class UInstancedStaticMeshComponent;
class UPointLightComponent;

/** Synthesised bangs and thuds, placed in the world by loudness only. */
UCLASS()
class UMREffectSound : public USynthComponent
{
	GENERATED_BODY()

public:
	enum ECue { Boom, Splat, Crack, Shot, Zap, Punch, Whoosh, CueCount };
	void Cue(ECue Id, float Volume);

protected:
	virtual bool Init(int32& SampleRate) override;
	virtual int32 OnGenerateAudio(float* Out, int32 Count) override;

private:
	struct FVoice { int32 Id = 0; float Age = 1e9f, Gain = 0, Phase = 0, Low = 0; };
	std::atomic<float> Asked[CueCount] = {};
	FVoice Voices[8];
	int32 Next = 0;
	uint32 Seed = 0x2545F491;
	float Rate = 48000;
};

/**
 * Short-lived things anyone can throw into the world: blood and its stains, explosions, sparks and
 * beams. One per world, local only, never replicated. Shared by crashes, Drive By and Heroes.
 */
UCLASS(NotPlaceable, Transient)
class MANCHESTERRIDE_API AMREffects : public AActor
{
	GENERATED_BODY()

public:
	enum EKind { Blood, Flesh, Fire, Ember, Smoke, Spark, Dust, Glow0, Glow1, Glow2, Glow3, Glow4, Glow5, Stain, KindCount };

	AMREffects();
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void Tick(float DeltaSeconds) override;

	/** The world's effects, made on first use. Null on a dedicated server. */
	static AMREffects* Get(const UObject* Context);
	/** The player's choice: 0 none, 1 blood only, 2 everything. */
	static int32 InjuryLevel(const UObject* Context);

	/** Bits thrown from a point. Velocities in cm/s, sizes in cm. */
	void Burst(EKind Kind, const FVector& At, const FVector& Velocity, float Spread, int32 Count, float Size, float Life);
	void Bleed(const FVector& At, const FVector& Velocity, int32 Count);
	void Blast(const FVector& At, float Size);
	void Beam(EKind Kind, const FVector& From, const FVector& To, float Width, float Life);
	void Play(UMREffectSound::ECue Id, const FVector& At, float Volume = 1.f);
	int32 CountOf(EKind Kind) const;
	int32 NumStains() const { return Stains.Num(); }

private:
	struct FBit { FVector Pos, Vel; float Life, Full, Size; uint8 Kind; };
	struct FBeam { FVector From, To; float Life, Full, Width; uint8 Kind; };
	void AddStain(const FVector& At, const FVector& Normal, float Size);

	UPROPERTY(Transient) TArray<TObjectPtr<UInstancedStaticMeshComponent>> Batches;
	UPROPERTY(Transient) TObjectPtr<UMREffectSound> Sound;
	UPROPERTY(Transient) TObjectPtr<UPointLightComponent> Flash;
	UPROPERTY() TObjectPtr<class UStaticMesh> Sphere;
	UPROPERTY() TObjectPtr<class UStaticMesh> Cube;
	UPROPERTY() TObjectPtr<class UStaticMesh> Cylinder;
	UPROPERTY() TObjectPtr<class UMaterialInterface> Paint;
	TArray<FBit> Bits;
	TArray<FBeam> Beams;
	TArray<FTransform> Stains;
	TArray<TArray<FTransform>> Frames;
	int32 NextStain = 0;
	float FlashLeft = 0, FlashFull = 1, FlashPower = 0;
	bool bStainsMoved = false;
};
