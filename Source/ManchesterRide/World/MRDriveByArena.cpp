#include "World/MRDriveByArena.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/AssetManager.h"
#include "Engine/StaticMesh.h"
#include "Engine/StreamableManager.h"
#include "Materials/MaterialInstanceDynamic.h"

namespace
{
	const FSoftObjectPath SpherePath(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	const FSoftObjectPath CubePath(TEXT("/Engine/BasicShapes/Cube.Cube"));
	const FSoftObjectPath PaintPath(TEXT("/Game/MR/Materials/M_MRCity.M_MRCity"));
	enum { DroneDark, Scout, Guard, Hunter, Orb, White, BatchCount };

	MRDrive::FVec Metres(const FVector& V) { return {V.X*.01,V.Y*.01,V.Z*.01}; }
	FVector Cm(const MRDrive::FVec& V) { return FVector(V.X,V.Y,V.Z)*100; }
}

bool UMRDriveBySound::Init(int32& SampleRate)
{
	NumChannels=1;
	Rate=float(SampleRate);
	return true;
}

int32 UMRDriveBySound::OnGenerateAudio(float* Out,int32 Count)
{
	// From Hz, to Hz, seconds, noise share, gain
	static const float Cues[][5]={
		{980,320,.13f,.1f,.30f},{420,90,.32f,.65f,.34f},{1900,1500,.30f,.02f,.28f},
		{700,1500,.20f,.35f,.26f},{1500,700,.24f,.4f,.22f},{240,45,.70f,.5f,.48f},
		{1250,1700,.07f,0,.20f},{620,1240,.30f,0,.26f},{190,70,.32f,.5f,.40f},{440,660,.45f,0,.22f}};
	static_assert(UE_ARRAY_COUNT(Cues)==Wave+1,"one row per cue");
	const uint32 Asked=Pending.exchange(0);
	for(int32 I=0;I<=Wave;++I) if(Asked&(1u<<I))
	{
		const float* C=Cues[I];
		Voices[NextVoice++%UE_ARRAY_COUNT(Voices)]={C[0],C[1],C[2],0,C[3],C[4],0};
	}
	for(int32 N=0;N<Count;++N)
	{
		float Sum=0;
		for(FVoice& V:Voices)
		{
			if(V.Age>=V.Length) continue;
			const float T=V.Age/V.Length;
			V.Age+=1/Rate;
			V.Phase=FMath::Frac(V.Phase+FMath::Lerp(V.From,V.To,T)/Rate);
			Seed=Seed*1664525u+1013904223u;
			const float Hiss=int32(Seed)*(1.f/2147483648.f);
			const float Tone=FMath::Sin(2*PI*V.Phase)+.3f*FMath::Sin(4*PI*V.Phase);
			Sum+=FMath::Lerp(Tone,Hiss,V.Noise)*V.Gain*FMath::Square(1-T)*FMath::Min(1.f,V.Age*400);
		}
		Low+=(Sum-Low)*.45f;
		Out[N]=FMath::Clamp(Low,-.9f,.9f);
	}
	return Count;
}

AMRDriveByArena::AMRDriveByArena()
{
	PrimaryActorTick.bCanEverTick=false;
	SetReplicates(false);
	RootComponent=CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Sound=CreateDefaultSubobject<UMRDriveBySound>(TEXT("Sound"));
	Sound->bAllowSpatialization=false;
	Sound->SetupAttachment(RootComponent);
}

void AMRDriveByArena::BeginPlay()
{
	Super::BeginPlay();
	Restart();
	Sound->Start();
	Loading=UAssetManager::GetStreamableManager().RequestAsyncLoad({SpherePath,CubePath,PaintPath},
		FStreamableDelegate::CreateUObject(this,&AMRDriveByArena::BuildBatches));
}

void AMRDriveByArena::EndPlay(const EEndPlayReason::Type Reason)
{
	Sound->Stop();
	if(Loading) { Loading->CancelHandle(); Loading.Reset(); }
	Super::EndPlay(Reason);
}

void AMRDriveByArena::Restart()
{
	const auto Kept=Sim;
	Sim=MRDrive::FArena(uint32(FMath::Rand())+1);
	Sim.Assist=Kept.Assist;
	FMemory::Memcpy(Sim.Mods,Kept.Mods,sizeof(Sim.Mods));
	Bits.Reset();
	HeardWave=0; HeardShield=100;
}

void AMRDriveByArena::BuildBatches()
{
	auto* Sphere=Cast<UStaticMesh>(SpherePath.ResolveObject());
	auto* Cube=Cast<UStaticMesh>(CubePath.ResolveObject());
	auto* Paint=Cast<UMaterialInterface>(PaintPath.ResolveObject());
	if(!Sphere || !Cube || !Paint) { UE_LOG(LogTemp,Warning,TEXT("Drive By assets are missing")); return; }
	const FLinearColor Colours[BatchCount]={{.02f,.025f,.03f},{.05f,.75f,.9f},{1.f,.45f,.05f},{.9f,.08f,.5f},{1.f,.15f,.35f},{.9f,.95f,1.f}};
	const float Glow[BatchCount]={0,.35f,.35f,.45f,4.f,6.f};
	for(int32 I=0;I<BatchCount;++I)
	{
		auto* C=NewObject<UInstancedStaticMeshComponent>(this);
		C->SetMobility(EComponentMobility::Movable);
		C->SetStaticMesh(I==DroneDark || I==White?Cube:Sphere);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetCanEverAffectNavigation(false);
		C->SetCastShadow(I<Orb);
		C->SetupAttachment(RootComponent);
		C->RegisterComponent();
		if(auto* M=C->CreateDynamicMaterialInstance(0,Paint))
		{
			M->SetVectorParameterValue(TEXT("Color"),Colours[I]);
			M->SetScalarParameterValue(TEXT("Roughness"),.35f);
			M->SetScalarParameterValue(TEXT("Emissive"),Glow[I]);
		}
		Batches.Add(C);
	}
	Frames.SetNum(BatchCount);
}

void AMRDriveByArena::Burst(const FVector& At,int32 Batch,int32 Count)
{
	Count=FMath::RoundToInt(Count*EffectScale);
	for(int32 I=0;I<Count && Bits.Num()<160;++I)
		Bits.Add({At,FMath::VRand()*FMath::FRandRange(150.f,650.f),FMath::FRandRange(.35f,.8f),Batch});
}

int32 AMRDriveByArena::Fire(int32 Slot,const FVector& Eye,const FVector& Aim)
{
	const auto Before=Sim.Drones;
	const int32 Hits=Sim.Fire(Slot,Metres(Eye),{Aim.X,Aim.Y,Aim.Z});
	if(Hits<0) return Hits;
	Sound->Cue(Slot);
	if(Hits) Sound->Cue(UMRDriveBySound::Hit);
	for(const auto& D:Sim.Drones) if(D.Flash>=.2f) Burst(Cm(D.Pos),White,4);
	if(Before.size()!=Sim.Drones.size())
	{
		Sound->Cue(UMRDriveBySound::Clear);
		for(const auto& Old:Before)
		{
			const bool Kept=std::any_of(Sim.Drones.begin(),Sim.Drones.end(),[&](const auto& D){return (D.Pos-Old.Pos).Size()<.001;});
			if(!Kept) Burst(Cm(Old.Pos),Scout+int32(Old.Type),16);
		}
	}
	return Hits;
}

void AMRDriveByArena::Step(float Dt,const FVector& Rider,const FVector& Velocity,bool bFocus,float Effects)
{
	EffectScale=FMath::Clamp(Effects,0.f,1.f);
	Clock+=Dt;
	Sim.Tick(Dt,Metres(Rider),{Velocity.X,Velocity.Y,Velocity.Z},bFocus);
	if(Sim.Wave>HeardWave) { HeardWave=Sim.Wave; Sound->Cue(UMRDriveBySound::Wave); }
	if(Sim.Shield<HeardShield-1) { Sound->Cue(UMRDriveBySound::Hurt); Burst(Rider+FVector(0,0,90),Orb,Sim.Duel?2:8); }
	HeardShield=Sim.Shield;
	for(FBit& B:Bits) { B.Life-=Dt; B.Vel.Z-=500*Dt; B.Pos+=B.Vel*Dt; }
	Bits.RemoveAllSwap([](const FBit& B){return B.Life<=0;});
	if(IsReady()) Draw();
}

void AMRDriveByArena::Draw()
{
	for(auto& F:Frames) F.Reset();
	for(const auto& D:Sim.Drones)
	{
		const FVector At=Cm(D.Pos);
		const FRotator Lean(FMath::Clamp(-D.Vel.X*.5,-14.,14.),FMath::RadiansToDegrees(FMath::Atan2(D.Vel.Y,D.Vel.X)),0);
		const FQuat Q=Lean.Quaternion();
		const double Size=D.Type==MRDrive::EDrone::Guard?1.35:1.;
		const int32 Skin=D.Flash>0?int32(White):Scout+int32(D.Type);
		// Body, four arms with spinning blades, and a ring light in the type's colour.
		Frames[Skin].Emplace(Q,At,FVector(.62,.62,.30)*Size);
		for(int32 A=0;A<4;++A)
		{
			const FQuat Arm=Q*FRotator(0,45+90*A,0).Quaternion();
			Frames[DroneDark].Emplace(Arm,At+Arm.RotateVector(FVector(38,0,2)*Size),FVector(.62,.06,.05)*Size);
			const FQuat Spin=Q*FRotator(0,Clock*(D.Slowed>0?300:1500)+A*50,0).Quaternion();
			Frames[DroneDark].Emplace(Spin,At+Arm.RotateVector(FVector(68,0,9)*Size),FVector(.46,.05,.015)*Size);
		}
	}
	for(const auto& O:Sim.Orbs) Frames[Orb].Emplace(FQuat::Identity,Cm(O.Pos),FVector(.38+.06*FMath::Sin(Clock*20)));
	for(const FBit& B:Bits) Frames[B.Batch].Emplace(FQuat::Identity,B.Pos,FVector(.13*FMath::Min(1.f,B.Life*2.5f)));
	for(int32 I=0;I<Batches.Num();++I)
	{
		auto* C=Batches[I].Get();
		auto& F=Frames[I];
		const int32 Had=C->GetInstanceCount();
		if(F.Num()>Had) C->AddInstances(TArray<FTransform>(F.GetData()+Had,F.Num()-Had),false,true);
		else for(int32 N=Had-1;N>=F.Num();--N) C->RemoveInstance(N);
		if(F.Num()) C->BatchUpdateInstancesTransforms(0,F,true,true,true);
	}
}