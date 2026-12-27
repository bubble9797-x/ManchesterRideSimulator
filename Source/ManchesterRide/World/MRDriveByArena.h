#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Components/SynthComponent.h"
#include "Sim/DriveBy.h"
#include <atomic>
#include "MRDriveByArena.generated.h"

class UInstancedStaticMeshComponent;
struct FStreamableHandle;

/** Synthesised Drive By sounds. */
UCLASS()
class UMRDriveBySound : public USynthComponent
{
	GENERATED_BODY()

public:
	enum ECue { Tool0=0, Hit=MRDrive::ToolCount, Clear, Hurt, Wave };
	void Cue(int32 Id) { Pending.fetch_or(1u<<Id); }

protected:
	virtual bool Init(int32& SampleRate) override;
	virtual int32 OnGenerateAudio(float* Out,int32 Count) override;

private:
	struct FVoice { float From=0,To=0,Length=0,Age=1,Noise=0,Gain=0,Phase=0; };
	std::atomic<uint32> Pending{0};
	FVoice Voices[6];
	int32 NextVoice=0;
	uint32 Seed=0x1234567;
	float Rate=48000, Low=0;
};

/**
 * The visible half of Drive By: draws MRDrive::FArena near the local rider. Spawned when the mode
 * starts and destroyed when it ends; meshes and materials load in the background after spawning
 * and nothing else holds them.
 */
UCLASS(NotPlaceable, Transient)
class AMRDriveByArena : public AActor
{
	GENERATED_BODY()

public:
	AMRDriveByArena();
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	void Step(float Dt,const FVector& Rider,const FVector& Velocity,bool bFocus,float Effects);
	/** Returns drones hit, or -1 if the tool was not ready. */
	int32 Fire(int32 Slot,const FVector& Eye,const FVector& Aim);
	void Restart();
	bool IsReady() const { return Batches.Num()>0; }

	MRDrive::FArena Sim;

private:
	struct FBit { FVector Pos,Vel; float Life; int32 Batch; };
	void BuildBatches();
	void Draw();
	void Burst(const FVector& At,int32 Batch,int32 Count);

	UPROPERTY() TArray<TObjectPtr<UInstancedStaticMeshComponent>> Batches;
	UPROPERTY() TObjectPtr<UMRDriveBySound> Sound;
	TSharedPtr<FStreamableHandle> Loading;
	TArray<TArray<FTransform>> Frames;
	TArray<FBit> Bits;
	float EffectScale=1, Clock=0;
	int32 HeardWave=0;
	float HeardShield=100;
};