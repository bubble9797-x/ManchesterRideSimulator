#include "Vehicles/MRRideVehicle.h"
#include "Engine/StaticMeshActor.h"
#include "Core/MRPlayerController.h"
#include "Vehicles/MRStunts.h"
#include "Core/MRGameInstance.h"
#include "Core/MRSaveGame.h"

#include "ManchesterRide.h"
#include "Audio/MRRideAudioComponent.h"
#include "Audio/MRRadioComponent.h"
#include "Core/MRGameMode.h"
#include "Core/MRPlayerState.h"
#include "Net/MRNetworkSettings.h"
#include "Vehicles/MRVehicleLibrary.h"
#include "Vehicles/MRVehicleMeshBuilder.h"
#include "Vehicles/MRRiderBuilder.h"
#include "ProceduralMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Sim/Tuning.h"
#include "Vehicles/MRPhone.h"
#include "Sim/VehicleCatalog.h"
#include "Sim/DriveBy.h"
#include "Components/SpotLightComponent.h"
#include "World/MRGeoWorld.h"
#include "World/MRWorldEnvironment.h"

#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "PhysicsEngine/PhysicsConstraintComponent.h"
#include "Components/BoxComponent.h"
#include "Engine/CollisionProfile.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SpringArmComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Net/UnrealNetwork.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	constexpr float SimDt = 1.f / 120.f;
	constexpr int32 MaxSubsteps = 10;
	constexpr float TraceStartPadM = 0.5f;   // traces start this far above the mount to catch penetration
	constexpr float BoxClearanceCm = 28.f;   // box bottom height above the contact line

	MRSim::ESurface SurfaceFromPhysical(EPhysicalSurface S)
	{
		const int32 Index = static_cast<int32>(S) - static_cast<int32>(SurfaceType1);
		if (Index >= 0 && Index < static_cast<int32>(MRSim::ESurface::Count))
		{
			return static_cast<MRSim::ESurface>(Index);
		}
		return MRSim::ESurface::Asphalt; // SurfaceType_Default
	}

	bool IsBicycleLike(MRSim::EVehicleCategory C)
	{
		using MRSim::EVehicleCategory;
		return C == EVehicleCategory::EBike || C == EVehicleCategory::BMX || C == EVehicleCategory::MountainBike
			|| C == EVehicleCategory::RoadBike || C == EVehicleCategory::DownhillBike;
	}

	bool IsMotorised(MRSim::EVehicleCategory C)
	{
		return C == MRSim::EVehicleCategory::DirtBike || C == MRSim::EVehicleCategory::Motorcycle;
	}
}

AMRRideVehicle::AMRRideVehicle()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PrePhysics;

	bReplicates = true;
	SetReplicateMovement(false); // we replicate our own compact state
	SetNetUpdateFrequency(30.f);
	SetNetCullDistanceSquared(FMath::Square(150000.f)); // 1.5 km: riders further away stop replicating

	Collision = CreateDefaultSubobject<UBoxComponent>(TEXT("Collision"));
	Collision->SetBoxExtent(FVector(80.f, 25.f, 45.f));
	Collision->SetCollisionProfileName(UCollisionProfile::Pawn_ProfileName);
	Collision->SetCollisionResponseToChannel(ECC_Visibility, ECR_Ignore); // wheel traces use Visibility
	Collision->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	Collision->SetSimulatePhysics(false);
	RootComponent = Collision;

	SpinPivot = CreateDefaultSubobject<USceneComponent>(TEXT("SpinPivot"));
	SpinPivot->SetupAttachment(Collision);
	BodyPivot = CreateDefaultSubobject<USceneComponent>(TEXT("BodyPivot"));
	BodyPivot->SetupAttachment(SpinPivot);

	CameraBoom = CreateDefaultSubobject<USpringArmComponent>(TEXT("CameraBoom"));
	CameraBoom->SetupAttachment(Collision);
	CameraBoom->TargetArmLength = 380.f;
	CameraBoom->bUsePawnControlRotation = false;
	CameraBoom->bInheritPitch = false;
	CameraBoom->bInheritRoll = false;
	CameraBoom->bInheritYaw = true;
	CameraBoom->bEnableCameraLag = true;
	CameraBoom->CameraLagSpeed = 12.f;
	CameraBoom->bEnableCameraRotationLag = true;
	CameraBoom->CameraRotationLagSpeed = 7.f;
	CameraBoom->bDoCollisionTest = true;
	CameraBoom->ProbeSize = 15.f;

	ThirdPersonCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("ThirdPersonCamera"));
	ThirdPersonCamera->SetupAttachment(CameraBoom, USpringArmComponent::SocketName);
	ThirdPersonCamera->FieldOfView = 85.f;

	FirstPersonCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("FirstPersonCamera"));
	FirstPersonCamera->SetupAttachment(BodyPivot);
	FirstPersonCamera->FieldOfView = 95.f;
	FirstPersonCamera->SetAutoActivate(false);

	Audio = CreateDefaultSubobject<UMRRideAudioComponent>(TEXT("RideAudio"));
	Audio->SetupAttachment(Collision);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylFinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereFinder(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> MatFinder(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	CubeMesh = CubeFinder.Object;
	CylinderMesh = CylFinder.Object;
	SphereMesh = SphereFinder.Object;
	BaseMaterial = MatFinder.Object;
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> SurfaceFinder(TEXT("/Game/MR/Materials/M_MRSurface.M_MRSurface"));
	SurfaceMaterial = SurfaceFinder.Succeeded() ? SurfaceFinder.Object : BaseMaterial; // Tools/make_materials.bat creates it
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> RiderFinder(TEXT("/Game/MR/Materials/M_MRRider.M_MRRider"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> SkinFinder(TEXT("/Game/MR/Materials/M_MRSkin.M_MRSkin"));
	RiderMaterial = RiderFinder.Succeeded() ? RiderFinder.Object : nullptr;
	SkinMaterial = SkinFinder.Succeeded() ? SkinFinder.Object : nullptr;

	VehicleId = UMRVehicleLibrary::GetDefaultVehicleId();
}

void AMRRideVehicle::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AMRRideVehicle, VehicleId);
	DOREPLIFETIME(AMRRideVehicle, TuneCode);
	DOREPLIFETIME(AMRRideVehicle, PaintColor);
	DOREPLIFETIME(AMRRideVehicle, JacketColor);
	DOREPLIFETIME(AMRRideVehicle, HelmetColor);
	DOREPLIFETIME(AMRRideVehicle, RiderLook);
	DOREPLIFETIME_CONDITION(AMRRideVehicle, ReplicatedState, COND_SkipOwner);
}

void AMRRideVehicle::InitVehicle(FName InVehicleId, FLinearColor InPaint, FLinearColor InJacket, FLinearColor InHelmet)
{
	VehicleId = UMRVehicleLibrary::IsValidVehicle(InVehicleId) ? InVehicleId : UMRVehicleLibrary::GetDefaultVehicleId();
	PaintColor = InPaint;
	BikeFrameColor = InPaint;
	JacketColor = InJacket;
	HelmetColor = InHelmet;
	if (HasActorBegunPlay())
	{
		ApplyVehicleConfig();
	}
}

void AMRRideVehicle::SetTune(int32 Code)
{
	Code = int32(MRSim::FTune::FromCode(uint32(Code)).Code());
	if (Code == TuneCode) return;
	TuneCode = Code;
	if (HasActorBegunPlay()) ApplyVehicleConfig();
	if (!HasAuthority() && IsLocallyControlled()) ServerSetTune(Code);
}

void AMRRideVehicle::ServerSetTune_Implementation(int32 Code) { SetTune(Code); }

void AMRRideVehicle::SetRiderLook(const FMRRiderLook& InLook)
{
	RiderLook = InLook;
	RiderLook.Sanitise();
	if (HasActorBegunPlay()) ApplyVehicleConfig(); // local preview + listen host; clients get OnRep_VehicleConfig
}

void AMRRideVehicle::BeginPlay()
{
	Super::BeginPlay();
	ApplyVehicleConfig();
	SafeLocation = GetActorLocation();
	SafeYaw = GetActorRotation().Yaw;
	UE_LOG(LogManchesterRide, Log, TEXT("Vehicle %s begins at %s"), *GetName(), *SafeLocation.ToCompactString());
}

void AMRRideVehicle::PossessedBy(AController* NewController)
{
	Super::PossessedBy(NewController);
	bServerAcceptNextTeleport = true;
}

void AMRRideVehicle::OnRep_VehicleConfig()
{
	ApplyVehicleConfig();
}

void AMRRideVehicle::ApplyVehicleConfig()
{
	const MRSim::FVehicleParams* Found = UMRVehicleLibrary::FindParams(VehicleId);
	if (!Found)
	{
		UE_LOG(LogManchesterRide, Warning, TEXT("Unknown vehicle id '%s', using default"), *VehicleId.ToString());
		Found = UMRVehicleLibrary::FindParams(UMRVehicleLibrary::GetDefaultVehicleId());
	}
	const bool bVehicleChanged = !bConfigApplied || AppliedVehicleId != VehicleId || AppliedTune != TuneCode;
	if (bVehicleChanged)
	{
		ClearParkedBike();
		bOnFoot = false;
		FootJump = {};
		AppliedVehicleId = VehicleId;
		AppliedTune = TuneCode;
		PendingImpact={};
		LocalRide={};
		Params = MRSim::ApplyTune(*Found, MRSim::FTune::FromCode(uint32(TuneCode)));
		MRSim::FRideSimulator::InitState(Params, Sim);
		Tricks.Reset();
		if (bReplayPlaying) ToggleReplay();
		ReplayFrames.Reset();
		ReplayHead = 0;
		ReplayRemainder = 0;
		bReplayHasPrevious = false;

		const float LengthCm = (Params.Wheelbase + Params.WheelRadiusFront + Params.WheelRadiusRear) * 100.f;
		const float HalfHeight = IsMotorised(Params.Category) ? 45.f : 40.f;
		Collision->SetBoxExtent(FVector(LengthCm * 0.5f, IsMotorised(Params.Category) ? 35.f : 25.f, HalfHeight));
		ContactToCenterUpCm = BoxClearanceCm + HalfHeight;
		ContactToCenterFwdCm = Params.Wheelbase * 50.f;
		SpinPivot->SetRelativeLocation(FVector(0.f, 0.f, -ContactToCenterUpCm));

		CameraBoom->SetRelativeLocation(FVector(0.f, 0.f, -ContactToCenterUpCm + 130.f));
		CameraBoom->TargetArmLength = IsMotorised(Params.Category) ? 460.f : 360.f;

		UMRRideAudioComponent::EVoice Voice = UMRRideAudioComponent::EVoice::Pedal;
		int32 Cyl = 1;
		if (Params.Powertrain.Type == MRSim::EPowertrain::Combustion)
		{
			Voice = UMRRideAudioComponent::EVoice::Combustion;
			Cyl = Params.Powertrain.PeakTorqueNm > 90.f ? 4 : (Params.Powertrain.PeakTorqueNm > 50.f ? 2 : 1);
		}
		else if (Params.Powertrain.Type != MRSim::EPowertrain::Pedal)
		{
			Voice = UMRRideAudioComponent::EVoice::Electric;
		}
		Audio->SetVoice(Voice, Cyl);
		BuildVisuals();
		AppliedLookCode = RiderLook.Encode();
	}
	else if (AppliedLookCode != RiderLook.Encode())
	{
		AppliedLookCode = RiderLook.Encode(); // character editor change: rebuild the rider, keep the ride state
		BuildVisuals();
		if (bOnFoot) ShowBike(false);
	}
	UpdateMaterials();
	bConfigApplied = true;
}

// ---------------------------------------------------------------------------
// Placeholder visuals assembled from engine basic shapes, proportioned from the
// vehicle's real geometry (wheelbase, wheel size, COM). Replaced by authored
// meshes in Milestone 7; see TODO.md.
// ---------------------------------------------------------------------------

UStaticMeshComponent* AMRRideVehicle::AddPart(USceneComponent* Parent, UStaticMesh* Mesh, const FVector& LocCm, const FRotator& Rot, const FVector& SizeCm, const FLinearColor& Color, int32 MaterialGroup)
{
	UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this);
	C->SetStaticMesh(Mesh);
	C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	C->SetCastShadow(true);
	C->SetupAttachment(Parent);
	C->SetRelativeLocation(LocCm);
	C->SetRelativeRotation(Rot);
	C->SetRelativeScale3D(SizeCm / 100.f);
	C->RegisterComponent();
	UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(BaseMaterial, this);
	MID->SetVectorParameterValue(TEXT("Color"), Color);
	C->SetMaterial(0, MID);
	switch (MaterialGroup)
	{
	case 0: PaintMaterials.Add(MID); break;
	case 1: JacketMaterials.Add(MID); break;
	case 2: HelmetMaterials.Add(MID); break;
	default: break;
	}
	VisualParts.Add(C);
	return C;
}

void AMRRideVehicle::ClearVisuals()
{
	ImpactDots.Reset();
	PulseTrail = nullptr;
	if (Blaster) Blaster->DestroyComponent();
	Blaster = nullptr;
	ClearCrashRig();
	CrashMarks.Reset();
	MarkedParts.Reset();
	Sparks.Reset();
	LastDashText.Reset();
	if (DashText) { DashText->DestroyComponent(); DashText = nullptr; }
	for (UStaticMeshComponent* C : VisualParts)
	{
		if (C) C->DestroyComponent();
	}
	VisualParts.Reset();
	PaintMaterials.Reset();
	LensMaterials.Reset();
	FrameMaterials.Reset();
	RimMaterials.Reset();
	PlasticMaterials.Reset();
	JacketMaterials.Reset();
	LastDirt=-1;
	HelmetMaterials.Reset();
	for (UProceduralMeshComponent* C : VehicleMeshes)
	{
		if (C) C->DestroyComponent();
	}
	VehicleMeshes.Reset();
	PanelSections.Reset();
	if(DamageMist) DamageMist->DestroyComponent();
	DamageMist=nullptr;
	MistDelay=0;
	DisplayedWear={};
	DisplayedFx=0;
	if (FrontWheel) FrontWheel->DestroyComponent();
	if (RearWheel) RearWheel->DestroyComponent();
	if (FrontLowers) FrontLowers->DestroyComponent();
	if (SteerPivot) SteerPivot->DestroyComponent();
	if (SwingPivotComp) SwingPivotComp->DestroyComponent();
	if (Headlight) Headlight->DestroyComponent();
	for (USceneComponent* C : RiderSegs) if (C) C->DestroyComponent();
	HitStains.Reset();
	RiderSegs.Reset();
	bRagdoll = false;
	if (CrankPivot) CrankPivot->DestroyComponent();
	CrankPivot = nullptr;
	for (int32 s = 0; s < 2; ++s) { if (PedalComps[s]) PedalComps[s]->DestroyComponent(); PedalComps[s] = nullptr; }
	Headlight = nullptr;
	FrontWheel = RearWheel = SteerPivot = FrontLowers = SwingPivotComp = nullptr;
}

UMaterialInstanceDynamic* AMRRideVehicle::MakeBikeMaterial(UObject* Outer, UMaterialInterface* Base, EMRVisMat Which, const FLinearColor& Frame, const FLinearColor& Rim, const FLinearColor& Plastic, FName Id)
{
	UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(Base, Outer);
	// Kind: micro detail in M_MRSurface (1 paint, 2 brushed alloy, 3 rubber, 4 textured plastic, 5 seat cover).
	FLinearColor Col; float Metal = 0.f, Rough = 0.5f, Emit = 0.f, Kind = 0.f, Coat = 0.f;
	switch (Which)
	{
	case EMRVisMat::Paint:  Col = Frame; Metal = 0.35f; Rough = 0.4f; Kind = 1.f; Coat = 1.f; break; // metallic base under lacquer
	case EMRVisMat::Alloy:  Col = Rim; Metal = 1.f; Rough = 0.32f; Kind = 2.f; break;
	case EMRVisMat::Black:  Col = Plastic; Metal = 0.1f; Rough = 0.45f; Kind = 4.f; Coat = 0.3f; break;
	case EMRVisMat::Rubber: Col = FLinearColor(0.025f, 0.024f, 0.023f); Rough = 0.85f; Kind = 3.f; break;
	case EMRVisMat::Chrome: Col = FLinearColor(0.9f, 0.9f, 0.92f); Metal = 1.f; Rough = 0.08f; Kind = 2.f; break;
	case EMRVisMat::Gold:   Col = FLinearColor(0.85f, 0.58f, 0.22f); Metal = 1.f; Rough = 0.22f; Kind = 2.f; break;
	case EMRVisMat::Seat:   Col = FLinearColor(0.035f, 0.035f, 0.04f); Rough = 0.6f; Kind = 5.f; break;
	case EMRVisMat::RedLens: Col = FLinearColor(0.9f, 0.03f, 0.02f); Rough = 0.15f; Emit = 2.5f; break;
	case EMRVisMat::Amber:  Col = FLinearColor(1.f, 0.42f, 0.02f); Rough = 0.15f; Emit = 0.3f; break;
	case EMRVisMat::Plate:  Col = FLinearColor(0.85f, 0.65f, 0.02f); Rough = 0.35f; break;
	default:                Col = FLinearColor(1.f, 0.96f, 0.88f); Rough = 0.1f; Emit = 4.f; break; // Lens
	}
	MID->SetVectorParameterValue(TEXT("Color"), Col);
	MID->SetScalarParameterValue(TEXT("Metallic"), Metal);
	MID->SetScalarParameterValue(TEXT("Roughness"), Rough);
	MID->SetScalarParameterValue(TEXT("Emissive"), Emit);
	MID->SetScalarParameterValue(TEXT("Kind"), Kind);
	if (Kind == 1.f)
	{
		const auto& List = MRSim::FVehicleCatalog::All();
		const auto* Entry = MRSim::FVehicleCatalog::Find(TCHAR_TO_UTF8(*Id.ToString()));
		if (Entry) MID->SetScalarParameterValue(TEXT("Livery"), float(1 + (Entry - List.data())));
	}
	MID->SetScalarParameterValue(TEXT("ClearCoat"), Coat);
	return MID;
}

void AMRRideVehicle::PlaceAt(const FTransform& Foot)
{
	const FRotator Facing(0.f, Foot.Rotator().Yaw, 0.f);
	const FVector Loc = Foot.GetLocation() + Facing.Vector() * ContactToCenterFwdCm + FVector(0, 0, ContactToCenterUpCm + 4.f);
	SafeLocation = Loc;
	SafeYaw = Facing.Yaw;
	CrashRespawnTimer = 0.f;
	if (!HasAuthority()) ServerTeleportTo(Loc, Facing.Yaw);
	DoRespawn(Loc, Facing.Yaw);
}

void AMRRideVehicle::AddVehicleMesh(USceneComponent* Parent, const FMRPartMesh& Part)
{
	if (!Parent || Part.NumTris() == 0) return;
	UProceduralMeshComponent* PMC = NewObject<UProceduralMeshComponent>(this);
	PMC->SetupAttachment(Parent);
	PMC->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	PMC->SetCastShadow(true);
	PMC->RegisterComponent();
	int32 Section = 0;
	for (int32 m = 0; m < static_cast<int32>(EMRVisMat::Count); ++m)
	{
		const FMRMeshSection& S = Part.S[m];
		if (S.T.Num() == 0) continue;
		if(!S.Panels.IsEmpty())
		{
			FMRPanelSection& Panel=PanelSections.AddDefaulted_GetRef();
			Panel.Mesh=VehicleMeshes.Num();
			Panel.Section=Section;
			Panel.Ranges=S.Panels;
		}
		PMC->CreateMeshSection_LinearColor(Section, S.V, S.T, S.N, TArray<FVector2D>(), TArray<FLinearColor>(), TArray<FProcMeshTangent>(), false);
		const EMRVisMat Kind = static_cast<EMRVisMat>(m);
		UMaterialInstanceDynamic* MID = MakeBikeMaterial(this, SurfaceMaterial ? SurfaceMaterial.Get() : BaseMaterial.Get(), Kind, BikeFrameColor, BikeRimColor, BikePlasticColor, VehicleId);
		if (Kind == EMRVisMat::Paint) { PaintMaterials.Add(MID); FrameMaterials.Add(MID); }
		else if (Kind == EMRVisMat::Alloy) RimMaterials.Add(MID);
		else if (Kind == EMRVisMat::Black) PlasticMaterials.Add(MID);
		else if (Kind == EMRVisMat::Lens || Kind == EMRVisMat::Count) LensMaterials.Add(MID);
		PMC->SetMaterial(Section, MID);
		++Section;
	}
	VehicleMeshes.Add(PMC);
}

void AMRRideVehicle::ThrowPart(const FTransform& Frame,const FBox& Bounds)
{
	FActorSpawnParameters Spawn;
	Spawn.ObjectFlags|=RF_Transient;
	Spawn.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	auto* Part=GetWorld()->SpawnActor<AStaticMeshActor>(Frame.TransformPosition(Bounds.GetCenter()),Frame.Rotator(),Spawn);
	if(!Part) return;
	auto* C=Part->GetStaticMeshComponent();
	C->SetMobility(EComponentMobility::Movable);
	C->SetStaticMesh(CubeMesh);
	const FVector Size=Bounds.GetSize();
	Part->SetActorScale3D(FVector(FMath::Clamp(Size.X,3.,60.),FMath::Clamp(Size.Y,3.,60.),FMath::Clamp(Size.Z,3.,60.))*.01);
	if(auto* Paint=UMaterialInstanceDynamic::Create(BaseMaterial,Part))
	{
		Paint->SetVectorParameterValue(TEXT("Color"),FLinearColor(.03f,.03f,.035f));
		C->SetMaterial(0,Paint);
	}
	C->SetCollisionProfileName(TEXT("PhysicsActor"));
	C->SetCollisionResponseToChannel(ECC_Pawn,ECR_Ignore);
	C->SetCollisionResponseToChannel(ECC_Vehicle,ECR_Ignore);
	C->SetSimulatePhysics(true);
	C->SetPhysicsLinearVelocity(GetActorForwardVector()*GetSpeedMps()*60+FMath::VRand()*160+FVector(0,0,220));
	C->SetPhysicsAngularVelocityInDegrees(FMath::VRand()*540);
	Part->SetLifeSpan(25);
	UE_LOG(LogTemp,Display,TEXT("Part came off: %.0f x %.0f x %.0f cm"),Size.X,Size.Y,Size.Z);
}

int32 AMRRideVehicle::LooseParts() const
{
	int32 N=0;
	for(const auto& Panel:PanelSections) for(const auto& R:Panel.Ranges) N+=LocalRide.Fx>0 && LocalRide.Parts.Loose(R.Panel,R.Side);
	return N;
}

void AMRRideVehicle::UpdatePanelDamage()
{
	if(PanelSections.IsEmpty()) return;
	const auto& W=LocalRide.Parts;
	const float Fx=LocalRide.Fx;
	if(Fx==DisplayedFx && W.Front==DisplayedWear.Front && W.Rear==DisplayedWear.Rear &&
		W.Body==DisplayedWear.Body && W.Drive==DisplayedWear.Drive &&
		W.Left==DisplayedWear.Left && W.Right==DisplayedWear.Right) return;
	for(auto& Panel:PanelSections)
	{
		const bool Changed=Panel.Ranges.ContainsByPredicate([&](const FMRPanelRange& Range){
			return Fx*W.Panel(Range.Panel,Range.Side)!=DisplayedFx*DisplayedWear.Panel(Range.Panel,Range.Side);
		});
		if(!Changed) continue;
		auto* Mesh=VehicleMeshes[Panel.Mesh].Get();
		const FProcMeshSection* Source=Mesh->GetProcMeshSection(Panel.Section);
		if(!Source) continue;
		// Copy pristine data only on first damage. Never bend last frame's result.
		if(Panel.Original.IsEmpty())
		{
			for(const auto& Vertex:Source->ProcVertexBuffer)
			{
				Panel.Original.Add(Vertex.Position);
				Panel.Normals.Add(Vertex.Normal);
			}
		}
		auto Positions=Panel.Original;
		auto Normals=Panel.Normals;
		for(const auto& Range:Panel.Ranges)
		{
			// Throw the part clear if it came off in this crash, not when loading an old one.
			if(Fx>0 && W.Loose(Range.Panel,Range.Side) && !DisplayedWear.Loose(Range.Panel,Range.Side) && Sim.bCrashed)
			{
				FBox Bounds(ForceInit);
				for(int32 I=Range.First;I<Range.First+Range.Count && I<Panel.Original.Num();++I) Bounds+=Panel.Original[I];
				if(Bounds.IsValid) ThrowPart(Mesh->GetComponentTransform(),Bounds);
			}
			Range.Apply(W,Fx,Positions,Normals);
		}
		Mesh->UpdateMeshSection_LinearColor(Panel.Section,Positions,Normals,TArray<FVector2D>(),TArray<FLinearColor>(),TArray<FProcMeshTangent>());
		if(Fx==0 || (W.Average()==0 && W.Left==0 && W.Right==0))
		{
			Panel.Original.Empty();
			Panel.Normals.Empty();
		}
	}
	// A battered front end dims the headlight, then puts it out.
	const float Lamp=MRSim::LampOutput(W.Front);
	if(Headlight) Headlight->SetIntensity((IsMotorised(Params.Category)?2500.f:350.f)*Lamp);
	for(UMaterialInstanceDynamic* Lens:LensMaterials) if(Lens)
	{
		Lens->SetScalarParameterValue(TEXT("Emissive"),4.f*Lamp);
		Lens->SetVectorParameterValue(TEXT("Color"),Lamp>0?FLinearColor(1.f,.96f,.88f):FLinearColor(.12f,.12f,.12f));
	}
	DisplayedWear=W;
	DisplayedFx=Fx;
}

void AMRRideVehicle::BuildVisuals()
{
	ClearVisuals();
	const float RF = Params.WheelRadiusFront * 100.f;
	const float RR = Params.WheelRadiusRear * 100.f;

	auto Beam = [&](USceneComponent* Parent, const FVector& A, const FVector& B, float Thick, const FLinearColor& Col, int32 Group)
	{
		const FVector D = B - A;
		const float Len = D.Size();
		if (Len < 1.f) return;
		AddPart(Parent, CubeMesh, (A + B) * 0.5f, FRotationMatrix::MakeFromX(D).Rotator(), FVector(Len, Thick, Thick), Col, Group);
	};
	auto MakeScene = [&](USceneComponent* Parent, const FVector& Loc) -> USceneComponent*
	{
		USceneComponent* C = NewObject<USceneComponent>(this);
		C->SetupAttachment(Parent);
		C->SetRelativeLocation(Loc);
		C->RegisterComponent();
		return C;
	};

	// Detailed vehicle built from this model's own geometry (see MRVehicleMeshBuilder.cpp).
	const FMRVehicleVisual Vis = MRBuildVehicleVisual(Params, VehicleId.ToString());
	RearWheel = MakeScene(BodyPivot, FVector(0.f, 0.f, RR));
	SteerPivot = MakeScene(BodyPivot, FVector(Params.Wheelbase * 100.f, 0.f, 0.f));
	FrontWheel = MakeScene(SteerPivot, FVector(0.f, 0.f, RF));
	FrontLowers = MakeScene(SteerPivot, FVector(0.f, 0.f, RF));
	if (Vis.bHasSwingarm)
	{
		SwingPivotComp = MakeScene(BodyPivot, Vis.SwingPivot);
		SwingRest = FVector(0.f, 0.f, RR) - Vis.SwingPivot;
		AddVehicleMesh(SwingPivotComp, Vis.Swingarm);
	}
	AddVehicleMesh(BodyPivot, Vis.Body);
	if (Params.bRearFender)
	{
		const float Span = Params.Wheelbase * 100.f;
		const FVector Tip(-0.38f * Span, 0, 0.82f * Span);
		if (!Vis.bGuard) Beam(BodyPivot, FVector(0,0,Vis.Seat.Z), Tip, 4.f, PaintColor, 0);
		const auto* Game = GetGameInstance<UMRGameInstance>();
		const int32 Pattern = Game && Game->GetProfile() && !IsRemoteProxy() ? Game->GetProfile()->GuardPattern : 0;
		if (Pattern)
		{
			const FVector Start(0,0,Vis.Seat.Z);
			for (int32 Band=1; Band<=4; ++Band)
			{
				const FVector Mid = Vis.bGuard ? Vis.GuardAt(0.35f + 0.14f*Band) + FVector(0,0,0.5) : Start + (Tip-Start)*(Band*0.2);
				const FVector Offset = FVector(0,4,0) + (Tip-Start)*(Pattern==2 ? 0.055 : 0.);
				Beam(BodyPivot, Mid-Offset, Mid+Offset, Vis.bGuard ? 1.6f : 4.6f, HelmetColor, 2);
			}
		}
		AddPart(BodyPivot, CubeMesh, Tip, FRotator::ZeroRotator, FVector(4,12,2), FLinearColor::Gray, -1);
		for (int32 i=0; i<10; ++i)
		{
			auto* Spark = AddPart(BodyPivot, CubeMesh, Tip, FRotator::ZeroRotator, FVector(6,0.55,0.55), FLinearColor::Yellow, -1);
			auto* Glow = UMaterialInstanceDynamic::Create(SurfaceMaterial.Get(), this);
			Glow->SetVectorParameterValue(TEXT("Color"), FLinearColor(1.f,0.23f+i*0.045f,0.02f));
			Glow->SetScalarParameterValue(TEXT("Emissive"), 12.f);
			Spark->SetMaterial(0, Glow);
			Spark->SetCastShadow(false);
			Spark->SetVisibility(false);
			Sparks.Add(Spark);
		}
	}
	if (Params.Category != MRSim::EVehicleCategory::EScooter)
	{
		const FVector Mount = Vis.Bars - FVector(Params.Wheelbase*100.f,0,0) + FVector(-3,0,5);
		const FRotator Tilt(32,180,0);
		AddPart(SteerPivot, CubeMesh, Mount, Tilt, FVector(1.5,15,8), FLinearColor(0.01f,0.03f,0.06f), -1);
		DashText = NewObject<UTextRenderComponent>(this);
		DashText->SetupAttachment(SteerPivot);
		DashText->SetRelativeLocationAndRotation(Mount + Tilt.Vector(), Tilt);
		DashText->SetHorizontalAlignment(EHTA_Center);
		DashText->SetVerticalAlignment(EVRTA_TextCenter);
		DashText->SetWorldSize(2.5f);
		DashText->SetTextRenderColor(FColor(97,245,224));
		DashText->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		DashText->RegisterComponent();
	}
	AddVehicleMesh(SteerPivot, Vis.Steer);
	AddVehicleMesh(FrontLowers, Vis.FrontLowers);
	AddVehicleMesh(RearWheel, Vis.RearWheel);
	AddVehicleMesh(FrontWheel, Vis.FrontWheel);

	if (Vis.bHasFrontLight)
	{
		Headlight = NewObject<USpotLightComponent>(this);
		Headlight->SetupAttachment(SteerPivot);
		Headlight->SetRelativeLocation(Vis.FrontLight - FVector(Params.Wheelbase * 100.f, 0.f, 0.f) + FVector(4.f, 0, 0));
		Headlight->SetRelativeRotation(FRotator(-7.f, 0.f, 0.f));
		Headlight->SetMobility(EComponentMobility::Movable);
		Headlight->SetIntensityUnits(ELightUnits::Candelas);
		Headlight->SetIntensity(IsMotorised(Params.Category) ? 2500.f : 350.f);
		Headlight->SetInnerConeAngle(14.f);
		Headlight->SetOuterConeAngle(30.f);
		Headlight->SetAttenuationRadius(IsMotorised(Params.Category) ? 6000.f : 3500.f);
		Headlight->SetLightColor(FLinearColor(1.f, 0.97f, 0.92f));
		Headlight->SetCastShadows(false);
		Headlight->SetVisibility(false);
		Headlight->RegisterComponent();
	}
	// Cranks and pedals (bicycles) are their own parts so they turn with the rider's legs.
	RigBB = Vis.BB; RigCrankL = Vis.CrankLength; RigPedalY = Vis.PedalY; RigGearRatio = Vis.GearRatio;
	if (Vis.bHasCranks)
	{
		CrankPivot = MakeScene(BodyPivot, Vis.BB);
		AddVehicleMesh(CrankPivot, Vis.Crank);
		for (int32 s = 0; s < 2; ++s)
		{
			PedalComps[s] = MakeScene(BodyPivot, Vis.BB);
			AddVehicleMesh(PedalComps[s], Vis.Pedal[s]);
		}
	}
	RigSeat = Vis.Seat; RigBars = Vis.Bars; RigFoot = Vis.Foot; RigHead = Vis.Head;
	RigFootHalf = Vis.FootHalfWidth; bRigStanding = Vis.bStanding;
	BarHalfWidth = Vis.BarHalfWidth;
	RigBarPivot = Vis.BarPivot;
	if (FParse::Param(FCommandLine::Get(), TEXT("NoRider"))) // bike-only screenshots
	{
		FirstPersonCamera->SetRelativeLocation(Vis.Head + FVector(8.f, 0, 4.f));
		UpdateRiderPose(0.f);
		return;
	}

	// Rider: a person built from the character editor look, one mesh per body segment.
	FMRRiderLook Look = RiderLook;
	FString LookHex; // -RiderLook=<hex> (automated screenshots): show another look on the local rider
	if ((IsLocallyControlled() || GetNetMode() == NM_Standalone) && FParse::Value(FCommandLine::Get(), TEXT("RiderLook="), LookHex)) Look = FMRRiderLook::Decode(LookHex);
	const bool bMotoGear = Params.Category == MRSim::EVehicleCategory::Motorcycle || Params.Category == MRSim::EVehicleCategory::DirtBike;
	const FMRRiderMesh Rider = MRBuildRiderMesh(Look, bMotoGear);
	RiderDims = Rider.D;
	const FLinearColor SkinCol = FMRRiderLook::SkinTones()[Look.SkinTone];
	const FLinearColor HairCol = FMRRiderLook::HairColours()[Look.HairColour];
	const FLinearColor AccentCol = FMRRiderLook::Palette()[Look.Accent];
	const FLinearColor LegsCol = FMRRiderLook::Palette()[Look.Legs];
	const FLinearColor GloveCol = FMRRiderLook::Palette()[Look.Gloves];
	const FLinearColor ShoeCol = FMRRiderLook::Palette()[Look.Shoes];
	const FLinearColor VisorCol = FMRRiderLook::VisorColours()[Look.Visor];
	const float TopRough = Look.TopStyle == 3 ? 0.32f : Look.TopStyle == 2 ? 0.45f : 0.8f;

	// Surface pattern for each material (M_MRRider "Pattern"; see Tools/make_materials.py).
	enum : uint8 { PPlain, PKnit, PJersey, PCordura, PTwill, PLeather, PPaint, PHair, PStubble, PMesh, PRubber };
	const uint8 TopPat = Look.TopStyle == 0 ? PCordura : Look.TopStyle == 2 ? PJersey : Look.TopStyle == 3 ? PLeather : PKnit;
	const uint8 LegsPat = Look.TopStyle == 3 ? PLeather : Look.TopStyle == 2 ? PJersey : bMotoGear ? PCordura : PTwill;
	auto PatternFor = [&](EMRRiderMat M) -> int32
	{
		switch (M)
		{
		case EMRRiderMat::Hair:   return PHair;
		case EMRRiderMat::Beard:  return Look.FacialHair == 2 ? PHair : PStubble;
		case EMRRiderMat::Top:    case EMRRiderMat::Accent: return TopPat;
		case EMRRiderMat::Legs:   return LegsPat;
		case EMRRiderMat::Gloves: return bMotoGear ? PLeather : PJersey;
		case EMRRiderMat::Shoes:  return bMotoGear ? PLeather : PMesh;
		case EMRRiderMat::Sole:   return PRubber;
		case EMRRiderMat::Helmet: return PPaint;
		case EMRRiderMat::HiVis:  return PJersey;
		case EMRRiderMat::Bag:    case EMRRiderMat::Strap: return PCordura;
		default:                  return -1; // eyes, visor, reflective tape: plain surface material
		}
	};

	auto AddRiderMesh = [&](USceneComponent* Parent, const FMRRiderPart& Part, EMRRiderSeg SegId)
	{
		if (Part.NumTris() == 0) return;
		UProceduralMeshComponent* PMC = NewObject<UProceduralMeshComponent>(this);
		PMC->SetupAttachment(Parent);
		PMC->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		PMC->SetCastShadow(true);
		PMC->RegisterComponent();
		int32 Section = 0;
		for (int32 m = 0; m < static_cast<int32>(EMRRiderMat::Count); ++m)
		{
			const FMRMeshSection& S = Part.S[m];
			if (S.T.Num() == 0) continue;
			PMC->CreateMeshSection_LinearColor(Section, S.V, S.T, S.N, TArray<FVector2D>(), TArray<FLinearColor>(), TArray<FProcMeshTangent>(), false);
			const EMRRiderMat Mat = static_cast<EMRRiderMat>(m);
			if (Mat == EMRRiderMat::Skin && Section == 0) PMC->ComponentTags.Add(TEXT("SkinFirst"));
			const bool bSkin = (Mat == EMRRiderMat::Skin || Mat == EMRRiderMat::Lips) && SkinMaterial;
			const int32 Pat = PatternFor(Mat);
			UMaterialInterface* ParentMat = bSkin ? SkinMaterial.Get() : (Pat >= 0 && RiderMaterial) ? RiderMaterial.Get() : SurfaceMaterial ? SurfaceMaterial.Get() : BaseMaterial.Get();
			UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(ParentMat, this);
			if (bSkin) MID->SetScalarParameterValue(TEXT("Pattern"), Mat == EMRRiderMat::Lips ? 1.f : 0.f);
			else if (Pat >= 0 && RiderMaterial)
			{
				// Creases run across the segment's long axis: X for limbs (bone frames), Z for the torso.
				const bool bTorso = SegId == EMRRiderSeg::Torso;
				const bool bLimb = SegId != EMRRiderSeg::Torso && SegId != EMRRiderSeg::Neck && SegId != EMRRiderSeg::Head;
				MID->SetScalarParameterValue(TEXT("Pattern"), static_cast<float>(Pat));
				MID->SetVectorParameterValue(TEXT("WAxis"), bTorso ? FLinearColor(0, 0, 1, 0) : FLinearColor(1, 0, 0, 0));
				// Tight kit (leathers, lycra) creases less than a hoodie or jeans; bags hardly at all.
				const float Fit = Pat == PLeather ? 0.45f : Pat == PJersey ? 0.4f : (Mat == EMRRiderMat::Bag || Mat == EMRRiderMat::Strap) ? 0.15f : 1.f;
				MID->SetScalarParameterValue(TEXT("Wrinkle"), (bTorso ? 0.6f : bLimb ? 1.f : 0.3f) * Fit);
				const FMRRiderDims& D = Rider.D;
				float SegLen = 0.f;
				switch (SegId)
				{
				case EMRRiderSeg::Torso:     SegLen = D.Torso; break;
				case EMRRiderSeg::UpperArmL: case EMRRiderSeg::UpperArmR: SegLen = D.UpperArm; break;
				case EMRRiderSeg::ForearmL:  case EMRRiderSeg::ForearmR:  SegLen = D.Forearm; break;
				case EMRRiderSeg::ThighL:    case EMRRiderSeg::ThighR:    SegLen = D.Thigh; break;
				case EMRRiderSeg::ShinL:     case EMRRiderSeg::ShinR:     SegLen = D.Shin; break;
				default: break;
				}
				MID->SetScalarParameterValue(TEXT("SegLen"), SegLen);
				MID->SetScalarParameterValue(TEXT("Detail"), (Mat == EMRRiderMat::Legs && Look.Legs == 12) ? 1.f : 0.f); // faded denim
			}
			FLinearColor Col; float Metal = 0.f, Rough = 0.6f, Emit = 0.f;
			switch (static_cast<EMRRiderMat>(m))
			{
			case EMRRiderMat::Skin:    Col = SkinCol; Rough = 0.55f; break;
			case EMRRiderMat::Lips:    Col = SkinCol * FLinearColor(0.85f, 0.55f, 0.55f); Rough = 0.4f; break;
			case EMRRiderMat::Eye:     Col = FLinearColor(0.80f, 0.78f, 0.74f); Rough = 0.2f; break;
			case EMRRiderMat::Iris:    Col = FLinearColor(0.035f, 0.022f, 0.012f); Rough = 0.1f; break;
			case EMRRiderMat::Hair:    Col = HairCol; Rough = 0.65f; break;
			case EMRRiderMat::Beard:   Col = Look.FacialHair == 2 ? HairCol : FMath::Lerp(SkinCol, HairCol * 0.6f, 0.45f); Rough = 0.8f; break;
			case EMRRiderMat::Top:     Col = JacketColor; Rough = TopRough; JacketMaterials.Add(MID); break;
			case EMRRiderMat::Accent:  Col = AccentCol; Rough = 0.55f; break;
			case EMRRiderMat::Legs:    Col = LegsCol; Rough = 0.85f; break;
			case EMRRiderMat::Gloves:  Col = GloveCol; Rough = 0.6f; break;
			case EMRRiderMat::Shoes:   Col = ShoeCol; Rough = 0.5f; break;
			case EMRRiderMat::Sole:    Col = FLinearColor(0.03f, 0.03f, 0.03f); Rough = 0.9f; break;
			case EMRRiderMat::Helmet:  Col = HelmetColor; Metal = 0.1f; Rough = 0.16f; HelmetMaterials.Add(MID); break;
			case EMRRiderMat::Visor:   Col = VisorCol; Metal = 0.7f; Rough = 0.05f; break;
			case EMRRiderMat::HiVis:   Col = FLinearColor(0.85f, 0.95f, 0.05f); Rough = 0.6f; Emit = 0.15f; break;
			case EMRRiderMat::Reflect: Col = FLinearColor(0.7f, 0.7f, 0.72f); Metal = 0.6f; Rough = 0.3f; break;
			case EMRRiderMat::Bag:     Col = Look.Backpack == 2 ? FLinearColor(0.06f, 0.06f, 0.07f) : AccentCol; Rough = 0.7f; break;
			default:                   Col = FLinearColor(0.02f, 0.02f, 0.022f); Rough = 0.7f; break; // Strap
			}
			MID->SetVectorParameterValue(TEXT("Color"), Col);
			MID->SetScalarParameterValue(TEXT("Metallic"), Metal);
			MID->SetScalarParameterValue(TEXT("Roughness"), Rough);
			MID->SetScalarParameterValue(TEXT("Emissive"), Emit);
			PMC->SetMaterial(Section, MID);
			++Section;
		}
		VehicleMeshes.Add(PMC);
	};
	for (int32 i = 0; i < static_cast<int32>(EMRRiderSeg::Count); ++i)
	{
		USceneComponent* Seg = MakeScene(BodyPivot, FVector::ZeroVector);
		RiderSegs.Add(Seg);
		AddRiderMesh(Seg, Rider.Seg[i], static_cast<EMRRiderSeg>(i));
	}
	UpdateRiderPose(0.f);
}

void AMRRideVehicle::ApplyDriveDamage(uint8 Hits,bool Down)
{
	// The relay confirms rider knockouts separately from bike damage.
	if (Down && HitStains.IsEmpty() && SphereMesh && RiderSegs.IsValidIndex(int32(EMRRiderSeg::Torso)))
	{
		USceneComponent* Torso = RiderSegs[int32(EMRRiderSeg::Torso)];
		FRandomStream Pattern(1403);
		for (int Side : {-1, 1})
		{
			for (int I = 0; I < 10; ++I)
			{
				const float Radius = I == 0 ? 0.f : Pattern.FRandRange(2.f, 10.f);
				const double Angle = I * 2.4;
				const FVector Target(Side*22., 4.+Radius*FMath::Cos(Angle), RiderDims.Torso*.58+Radius*FMath::Sin(Angle));
				FVector P = Target, N = FVector::UpVector;
				double Best = 625.;
				for (USceneComponent* Child : Torso->GetAttachChildren())
				{
					auto* Mesh = Cast<UProceduralMeshComponent>(Child);
					if (!Mesh) continue;
					for (int K=0; K<Mesh->GetNumSections(); ++K)
					{
						const auto* Section = Mesh->GetProcMeshSection(K);
						if (!Section) continue;
						for (const auto& V : Section->ProcVertexBuffer)
						{
							const double D = FVector::DistSquared(Target, V.Position);
							if (D >= Best || Side*V.Normal.X < .3) continue;
							Best = D; P = V.Position; N = V.Normal;
						}
					}
				}
				if (Best >= 625.) continue;
				const float Size = I == 0 ? 7.f : I < 4 ? 3.6f : Pattern.FRandRange(.6f, 1.9f);
				const FLinearColor Tint = I < 4 ? FLinearColor(.21f,.004f,.008f) : FLinearColor(.46f,.012f,.015f);
				if (auto* Mark = AddPart(Torso,SphereMesh,P+N*.12,FRotationMatrix::MakeFromZ(N).Rotator(),FVector(Size*.8,Size*1.14,.55),Tint,-1))
					HitStains.Add(Mark);
			}
		}
	}
	if (Down != bKnockedOut) for (auto& Mark : HitStains) Mark->SetVisibility(Down);
	bKnockedOut=Down;
	if(DriveHits==Hits && ImpactDots.Num()>=Hits*2) return;
	DriveHits=Hits;
	if(!BodyPivot || !SphereMesh) return;
	while(ImpactDots.Num()<Hits*2)
	{
		int I=ImpactDots.Num();
		const FVector At=FMath::Lerp(RigSeat,RigFoot,.16+.12*(I/2))+FVector(0,I%2?7:-7,0);
		auto* Dot=AddPart(BodyPivot,SphereMesh,At,FRotator::ZeroRotator,FVector(5,2,5),FLinearColor(.006,.006,.007),-1);
		if(!Dot) break;
		ImpactDots.Add(Dot);
	}
	for(int I=0;I<ImpactDots.Num();++I) ImpactDots[I]->SetVisibility(I<Hits*2);
}

void AMRRideVehicle::SetRadio(int32 Station,int32 Track,float Volume,bool bFromBike,bool bHelmet)
{
	if(!Radio)
	{
		if(!Station) return;
		Radio=NewObject<UMRRadioComponent>(this);
		Radio->SetupAttachment(Collision);
		Radio->RegisterComponent();
	}
	Radio->Play(Station,Track,Volume,bFromBike,bHelmet);
}

void AMRRideVehicle::RadioChime() { if(Radio) Radio->Chime(); }
int32 AMRRideVehicle::RadioAdvances() const { return Radio?Radio->Advances():0; }

void AMRRideVehicle::ClearPulse()
{
	PulseHold=PulseBlend=PulseFlash=0;
	if (Blaster) Blaster->SetVisibility(false);
	if (PulseTrail) PulseTrail->SetVisibility(false);
}

void AMRRideVehicle::FocusPulse(FRotator View, bool bLaunch)
{
	if (PulseBlend < 0.01f) PulseFollow = View;
	PulseView = View;
	PulseHold = 0.24f;
	if (bLaunch)
	{
		PulseFlash = 1.f;
		if (Audio)
		{
			const auto* Listener = GetWorld()->GetFirstPlayerController();
			const auto* Pawn = Listener ? Listener->GetPawn() : nullptr;
			const float Distance = Pawn ? FVector::Distance(Pawn->GetActorLocation(), GetActorLocation()) : 0.f;
			Audio->TriggerShot(1.f / (1.f + FMath::Square(Distance / 2400.f)));
		}
	}
}

void AMRRideVehicle::UpdateRiderPose(float DeltaSeconds)
{
	using MRSim::EVehicleCategory;
	const float Dt = DeltaSeconds;
	const bool bLocal = IsLocallyControlled();
	const int32 Dirt=bLocal?FMath::RoundToInt(100.f*FMath::Clamp(LocalRide.Dirt*LocalRide.Fx,0.f,1.f)):0;
	if(LastDirt!=Dirt)
	{
		LastDirt=Dirt;
		const FLinearColor Tint=FMath::Lerp(JacketColor,FLinearColor(.115f,.074f,.042f),Dirt*.0075f);
		for(UMaterialInstanceDynamic* M:JacketMaterials) if(M) M->SetVectorParameterValue(TEXT("Color"),Tint);
	}
	const uint8 NetFlags = LatestRemote.Flags;
	const bool bCrashedNow = bKnockedOut || (bLocal ? Sim.bCrashed : (NetFlags & EMRNetFlags::Crashed) != 0);
	if (bCrashedNow || bOnFoot || bReplayPlaying || bRagdoll)
	{
		StuntId = DisplayStunt = 0;
		StuntBlend = StuntClock = 0;
	}
	if (bCrashedNow || bOnFoot || bReplayPlaying || bRagdoll)
	{
		PulseHold = PulseFlash = PulseBlend = 0.f;
	}
	PulseHold = FMath::Max(0.f, PulseHold - Dt);
	PulseFlash = FMath::Max(0.f, PulseFlash - Dt * 6.f);
	PulseBlend = FMath::FInterpConstantTo(PulseBlend, PulseHold > 0.f ? 1.f : 0.f, Dt, 5.f);
	if (PulseTrail && PulseBlend <= 0.f)
	{
		if (Blaster) Blaster->SetVisibility(false);
		PulseTrail->SetVisibility(false);
	}
	const bool bAir = bLocal ? Sim.bAirborne : (NetFlags & EMRNetFlags::Airborne) != 0;
	const bool bOffRoad = bLocal ? bOnRoughGround : (NetFlags & EMRNetFlags::OffRoad) != 0;
	const float Spd = GetSpeedMps();
	static const bool bCrankTest = FParse::Param(FCommandLine::Get(), TEXT("CrankTest")); // screenshots: pedal on the spot
	static const bool bStandTest = FParse::Param(FCommandLine::Get(), TEXT("StandTest")); // screenshots: standing pose
	static float CrashTestAt = 0.f; // screenshots: -CrashTest=<seconds>, thrown off at 30 km/h that long after start
	static const bool bCrashTest = FParse::Value(FCommandLine::Get(), TEXT("CrashTest="), CrashTestAt);

	// Motion cues shared by local and remote riders: the actor's velocity and vertical acceleration.
	if (Dt > 0.f)
	{
		if (DeltaSeconds > 0.f) CrankAccel = FMath::Lerp(CrankAccel, (Spd - CrankSpeedPrev) / Dt, FMath::Min(1.f, Dt * 4.f));
		CrankSpeedPrev = Spd;
		const FVector Loc = GetActorLocation();
		if (bHavePrevLoc)
		{
			const FVector V = (Loc - PrevActorLoc) / Dt;
			if (V.SizeSquared() < FMath::Square(9000.f)) // ignore teleports / respawns
			{
				const float NewVz = FMath::Lerp(VertVelSmooth, static_cast<float>(V.Z), FMath::Min(1.f, Dt * 25.f));
				VertAccel = FMath::Clamp((NewVz - VertVelSmooth) / Dt, -3000.f, 8000.f);
				VertVelSmooth = NewVz;
				if (!bCrashedNow) RiderVel = FMath::Lerp(RiderVel, V, FMath::Min(1.f, Dt * 12.f));
			}
		}
		PrevActorLoc = Loc;
		bHavePrevLoc = true;
		const float LongA = bLocal ? Sim.LongAccel : CrankAccel;
		LongAccelSmooth = FMath::Lerp(LongAccelSmooth, FMath::Clamp(LongA, -12.f, 12.f), FMath::Min(1.f, Dt * 6.f));

		// Rider-on-bike spring: when the bike is pushed up (bump, landing) the body lags and the
		// knees and elbows bend; in the air the legs extend a little. ~1.6 Hz, fairly damped.
		const float W = 10.f, Zeta = 0.5f;
		const float Drive = -FMath::Clamp(VertAccel, -300.f, 6000.f);
		const int32 N = FMath::Clamp(FMath::CeilToInt(Dt / 0.008f), 1, 12);
		const float H = Dt / N;
		for (int32 i = 0; i < N; ++i)
		{
			BobVel += (Drive - W * W * BobPos - 2.f * Zeta * W * BobVel) * H;
			BobPos += BobVel * H;
			if (BobPos < -16.f) { BobPos = -16.f; BobVel = FMath::Max(0.f, BobVel); }
			if (BobPos > 5.f) { BobPos = 5.f; BobVel = FMath::Min(0.f, BobVel); }
		}
	}

	// Cranks: turn with the rear wheel through the gearing while pedalling, settle level when freewheeling.
	bool bPedal = false;
	if (CrankPivot)
	{
		bPedal = bCrankTest || (bLocal ? (Input.Throttle > 0.05f && Spd > 0.15f) : (Spd > 1.f && CrankAccel > -0.25f));
		if (bCrashedNow || bRagdoll) bPedal = false;
		if (bPedal)
		{
			const float Rate = bCrankTest ? 1.2f : FMath::Clamp(Spd / FMath::Max(0.1f, Params.WheelRadiusRear) / RigGearRatio, 4.2f, 13.6f); // 40..130 rpm
			CrankAngle -= Rate * Dt;
		}
		else
		{
			const float Rest = FMath::RoundToFloat(CrankAngle / PI) * PI;
			CrankAngle = FMath::FInterpConstantTo(CrankAngle, Rest, Dt, 3.f);
		}
		if (CrankAngle < -2.f * PI) CrankAngle += 2.f * PI;
		if (CrankAngle > 2.f * PI) CrankAngle -= 2.f * PI;
		CrankPivot->SetRelativeRotation(FRotator(FMath::RadiansToDegrees(CrankAngle), 0.f, 0.f));
		for (int32 s = 0; s < 2; ++s)
		{
			const float A = CrankAngle + (s == 0 ? PI : 0.f);
			if (PedalComps[s]) PedalComps[s]->SetRelativeLocation(RigBB + FVector(FMath::Cos(A), 0.f, FMath::Sin(A)) * RigCrankL + FVector(0.f, (s == 0 ? -7.2f : 7.2f), 0.f));
		}
	}
	if (RiderSegs.Num() != static_cast<int32>(EMRRiderSeg::Count)) return;

	// ---- Crash: the rider is thrown off and tumbles (world-space ragdoll) ----
	static bool bCrashTestDone = false;
	const bool bForceCrash = bCrashTest && !bCrashTestDone && GetWorld()->GetTimeSeconds() > CrashTestAt;
	if ((!LocalRide.NoFall || bBlown) && (bCrashedNow || bForceCrash) && !bRagdoll && BodyPivot)
	{
		const FTransform BodyXf = BodyPivot->GetComponentTransform();
		FMRRiderPose W;
		for (int32 i = 0; i < static_cast<int32>(EMRRiderSeg::Count); ++i) W.Seg[i] = LastRiderPose.Seg[i] * BodyXf;
		for (int32 i = 0; i < static_cast<int32>(EMRRiderJoint::Count); ++i) W.Joint[i] = BodyXf.TransformPosition(LastRiderPose.Joint[i]);
		W.Eye = BodyXf.TransformPosition(LastRiderPose.Eye);
		FVector Vel = bForceCrash ? GetActorForwardVector() * 830.f : RiderVel;
		const FVector Fwd = Vel.GetSafeNormal2D();
		const FVector Lat = FVector::CrossProduct(FVector::UpVector, Fwd.IsNearlyZero() ? GetActorForwardVector() : Fwd);
		const float Sp = Vel.Size2D() / 100.f;
		// Pitched over the bars: a little lift and a forward tumble that grows with speed.
		Vel.Z = FMath::Clamp(Vel.Z, -1200., 350.) + FMath::Min(135.f, 10.f * Sp);
		const FVector Spin = Lat * FMath::Min(6.f, 0.35f * Sp) + Fwd * (FMath::FRand() - 0.5f) * 1.5f;
		Ragdoll.Init(W, RiderDims, Vel, Spin);
		BeginCrashRig(W, Vel, Spin);
		if (bBlown) BlowRiderApart(GetActorLocation() - FVector(0, 0, 60));
		bRagdoll = true;
		bCrashTestDone = bCrashTestDone || bForceCrash;
	}
	else if (bRagdoll && !bCrashedNow && !bCrashTest)
	{
		ClearCrashRig();
		bRagdoll = false; // respawned: back on the bike
		FootDownBlend = StandBlend = BobPos = BobVel = 0.f;
	}
	if (bRagdoll && bCrashTest && Ragdoll.Time > 3.f)
	{
		// Test only: back on the bike, and crash again shortly (screenshots catch every phase).
		ClearCrashRig();
		bRagdoll = false;
		bCrashTestDone = false;
		CrashTestAt = GetWorld()->GetTimeSeconds() + 0.6f;
	}
	if (bRagdoll)
	{
		UpdateRagdoll(Dt);
		return;
	}

	// ---- Riding position for this vehicle ----
	FMRRiderTargets T;
	const float L = Params.Wheelbase * 100.f;
	const float Hgt = RiderDims.Height;
	const FTransform SteerXf = SteerPivot ? SteerPivot->GetRelativeTransform() : FTransform(FVector(L, 0.f, 0.f));
	const EVehicleCategory Cat = Params.Category;
	const bool bMoto = Cat == EVehicleCategory::Motorcycle || Cat == EVehicleCategory::DirtBike;
	const bool bOffRoadBicycle = Cat == EVehicleCategory::MountainBike || Cat == EVehicleCategory::DownhillBike || Cat == EVehicleCategory::BMX;

	// Stopped: put a foot down (left on bikes, the back foot on a scooter) and lean the bike onto it.
	const bool bStopped = !bAir && FMath::Abs(Spd) < 0.6f && !bCrankTest && !bStandTest;
	FootDownBlend = FMath::FInterpConstantTo(FootDownBlend, bStopped ? 1.f : 0.f, Dt, bStopped ? 2.6f : 4.f);

	// Standing: off the seat on rough ground, over jumps and in the air ("attack position").
	bool bWantStand = bOnFoot || bStandTest || (!bStopped && (bLocal ? Input.bStand : (NetFlags & EMRNetFlags::Standing) != 0));
	if (!bRigStanding && !bStopped)
	{
		if (Cat == EVehicleCategory::DirtBike) bWantStand |= Spd > 2.5f && (bOffRoad || bAir);
		else if (bOffRoadBicycle) bWantStand |= !bPedal && Spd > 3.f && (bOffRoad || bAir || Cat == EVehicleCategory::BMX);
		else bWantStand |= bAir && Spd > 3.f;
	}
	StandBlend = FMath::FInterpTo(StandBlend, bWantStand ? 1.f : 0.f, Dt, 5.f);
	const float Sb = FMath::SmoothStep(0.f, 1.f, StandBlend);

	FVector Hip = RigSeat, Head = RigHead;
	if (bRigStanding)
	{
		Hip = FVector(RigSeat.X, 0.f, RigFoot.Z + 0.5f * Hgt);
		Head = FVector(RigHead.X, 0.f, RigFoot.Z + 0.9f * Hgt);
		Hip.Z += FMath::Clamp(BobPos, -12.f, 4.f); // scooter: knees soak up the bumps
	}
	else if (Sb > 0.f)
	{
		// Hips back and up off the seat with bent knees, chest low over the bars.
		const float FootZ = CrankPivot ? RigBB.Z : RigFoot.Z;
		const FVector StandHip(RigSeat.X - (CrankPivot ? 0.03f : 0.02f) * Hgt, 0.f, FootZ + (CrankPivot ? 0.43f : 0.42f) * Hgt + FMath::Clamp(BobPos, -14.f, 4.f));
		const FVector StandHead = StandHip + FVector(0.62f, 0.f, 0.78f) * (0.4f * Hgt);
		Hip = FMath::Lerp(Hip, StandHip, Sb);
		Head = FMath::Lerp(Head, StandHead, Sb);
	}
	if (!bRigStanding) Hip.Z += (1.f - Sb) * FMath::Clamp(BobPos * 0.12f, -1.5f, 0.8f); // seat squish
	T.KneeOut = bRigStanding ? 0.1f : bMoto ? 0.3f : 0.15f;
	T.HeadYaw = DisplaySteer * 0.5f;

	// ---- Weight shifts ----
	const float P = DisplayPitch, Ln = DisplayLean;
	// Accelerating: lean forward over the bars. Braking: slide back on the seat and brace the arms.
	T.TorsoBias += FMath::Clamp(LongAccelSmooth * 0.012f, 0.f, 0.1f);
	Hip.X += (1.f - Sb) * FMath::Clamp(LongAccelSmooth * 0.6f, -5.f, 0.f);
	// Wheelie: stay over the front relative to the bike. Stoppie: weight goes back.
	if (P > 0.f) T.TorsoBias += FMath::Min(P, 0.9f) * 0.5f;
	else { T.TorsoBias += FMath::Max(P, -0.5f) * 0.6f; Hip.X += FMath::Max(P * 30.f, -10.f); }
	if (bLocal)
	{
		T.TorsoBias -= Input.Balance * 0.12f;
		Hip.X -= Input.Balance * 4.f;
	}
	// Landings and bumps fold the body forward a little.
	T.TorsoBias += FMath::Clamp(-BobPos * 0.008f, -0.03f, 0.12f);
	// Cornering: hang off on road motorbikes, stay upright and push the bike down off-road.
	const int32 Inside = Ln >= 0.f ? 1 : 0;
	switch (Cat)
	{
	case EVehicleCategory::Motorcycle:
		T.BodyRoll = Ln * 0.3f;
		Hip.Y += FMath::Clamp(Ln * 16.f, -7.f, 7.f);
		T.KneeOutExtra[Inside] += FMath::Min(FMath::Abs(Ln) * 1.4f, 0.9f);
		break;
	case EVehicleCategory::DirtBike: case EVehicleCategory::MountainBike: case EVehicleCategory::DownhillBike: case EVehicleCategory::BMX:
		T.BodyRoll = -Ln * (0.15f + 0.2f * Sb);
		break;
	case EVehicleCategory::EScooter:
		T.BodyRoll = -Ln * 0.15f;
		break;
	default:
		T.BodyRoll = Ln * 0.05f;
		break;
	}
	// Eyes stay closer to level than the bike: head counter-rolls in corners and dips in wheelies.
	T.HeadRoll = -(Ln + T.BodyRoll) * 0.55f;
	T.HeadPitch = -P * 0.6f;

	// ---- Hands and feet ----
	for (int32 s = 0; s < 2; ++s)
	{
		const float Side = s == 0 ? -1.f : 1.f;
		FVector Hold = RigBars + FVector(0.f, Side * BarHalfWidth, 0.f) - FVector(L, 0.f, 0.f);
		if (!RigBarPivot.IsZero() && LocalRide.Fx > 0.f)
			Hold = RigBarPivot + (MRBarBend(int(Side)) * FMath::Clamp(LocalRide.Fx * LocalRide.Parts.Panel(MRSim::EPanel::Bars, int(Side)), 0.f, 1.f)).RotateVector(Hold - RigBarPivot);
		T.Grip[s] = SteerXf.TransformPosition(Hold);
		if (CrankPivot)
		{
			const float A = CrankAngle + (s == 0 ? PI : 0.f);
			T.FootBall[s] = RigBB + FVector(FMath::Cos(A), 0.f, FMath::Sin(A)) * RigCrankL + FVector(0.f, Side * RigPedalY, 1.f);
			T.FootPitch[s] = 0.12f;
		}
		else if (bRigStanding)
		{
			T.FootBall[s] = RigFoot + FVector(s == 0 ? 10.f : -12.f, Side * RigFootHalf, 0.f); // one foot ahead of the other
			T.FootPitch[s] = 0.f;
		}
		else
		{
			T.FootBall[s] = RigFoot + FVector(2.f, Side * RigFootHalf, 1.5f); // balls of the feet on the pegs
			T.FootPitch[s] = 0.06f;
		}
	}

	// Foot down: swing one foot off the pedal / peg / deck onto the ground beside the bike.
	FootDownLean = 0.f;
	if (FootDownBlend > 0.f && BodyPivot)
	{
		const int32 Ds = bRigStanding ? 1 : 0;
		const float Side = Ds == 0 ? -1.f : 1.f;
		const float Fd = FMath::SmoothStep(0.f, 1.f, FootDownBlend);
		FootDownLean = Side * (bRigStanding ? 0.03f : 0.08f) * Fd;
		const FTransform BodyRel = BodyPivot->GetRelativeTransform();
		const FVector Guess = bRigStanding ? FVector(RigFoot.X - 22.f, Side * (RigFootHalf + 12.f), 0.f)
			: FVector(Hip.X + 0.04f * Hgt, Side * (RiderDims.HipHalf + 0.11f * Hgt), 0.f);
		FVector Gp = BodyRel.TransformPosition(Guess);
		Gp.Z = 1.f; // sole on the ground (SpinPivot space: z = 0 is the ground)
		const FVector Ground = BodyRel.InverseTransformPosition(Gp);
		// Too far to reach on tiptoe: slide off the saddle towards that foot.
		if (!bRigStanding)
		{
			const FVector Hj = Hip + FVector(0.f, Side * RiderDims.HipHalf, 0.f);
			const FVector Ankle = Ground + FVector(-RiderDims.FootBall * 0.7f, 0.f, RiderDims.AnkleH + 4.f);
			const float Need = FVector::Dist(Hj, Ankle) - (RiderDims.Thigh + RiderDims.Shin) * 0.97f;
			if (Need > 0.f)
			{
				const float Shift = FMath::Min(Need, 12.f) * Fd;
				Hip += FVector(0.f, Side * 0.7f * Shift, -0.6f * Shift);
			}
			T.KneeOutExtra[Ds] += 0.25f * Fd;
		}
		const FVector Lift(0.f, 0.f, FMath::Sin(PI * Fd) * 9.f);
		T.FootBall[Ds] = FMath::Lerp(T.FootBall[Ds], Ground, Fd) + Lift;
		T.FootPitch[Ds] = FMath::Lerp(T.FootPitch[Ds], 0.f, Fd);
	}
	// On foot: stand upright, step with alternate feet and swing the arms. Sore legs favour the left one.
	if (bOnFoot && BodyPivot)
	{
		FootDownLean = 0.f;
		const FTransform BodyRel = BodyPivot->GetRelativeTransform();
		const float Sore = bLocal ? LocalRide.Hurt[3] * FMath::Clamp(LocalRide.Fx, 0.f, 1.f) : 0.f;
		const float Going = FMath::Clamp(WalkPace / 1.2f, 0.f, 1.f), Dip = FMath::Max(0.f, FMath::Sin(WalkPhase)) * Sore * Going; // weight on the sore leg
		const auto Gait = MRSim::FootGait(WalkPace);
		const float Air = FootJump.Air ? 1.f : 0.f;
		const float Crouch = 0.13f * FMath::Sin(PI * FootJump.Landed) * (1.f - Air); // knees take the landing
		const float LegLength = RiderDims.Thigh + RiderDims.Shin + RiderDims.AnkleH;
		Hip = BodyRel.InverseTransformPosition(FVector(RigSeat.X, 0.f, LegLength * (0.975f - 0.05f * Gait.Run - Gait.Bounce * Going * FMath::Abs(FMath::Cos(WalkPhase)) - 0.04f * Dip - Crouch)));
		Head = Hip + FVector(3.f + 2.f * Going + 10.f * Gait.Run, 0.f, RiderDims.Torso + RiderDims.Neck + 12.f);
		T.TorsoBias = Gait.Lean * Going + 0.6f * Crouch;
		T.BodyRoll = -0.12f * Dip + 0.04f * Gait.Run * FMath::Sin(WalkPhase);
		T.HeadPitch = T.HeadRoll = T.HeadYaw = 0.f;
		T.KneeOut = 0.04f;
		for (int32 s = 0; s < 2; ++s)
		{
			const float Side = s == 0 ? -1.f : 1.f;
			const auto Step = MRSim::WalkStep(WalkPhase + (s ? PI : 0.f), WalkPace, s == 0 ? Sore : 0.f);
			T.KneeOutExtra[s] = 0.f;
			// In the air: one knee up in front, the other leg trailing.
			const float Ahead = FMath::Lerp(Gait.Reach * Step.Ahead, s == 0 ? 0.15f : -0.12f, Air);
			const float Lift = FMath::Lerp(Gait.Lift * Step.Lift, s == 0 ? 0.17f : 0.09f, Air);
			T.FootBall[s] = BodyRel.InverseTransformPosition(FVector(RigSeat.X + RiderDims.FootBall * 0.6f + Hgt * Ahead, Side * (RiderDims.HipHalf + 1.f), 1.f + Hgt * Lift));
			T.FootPitch[s] = FMath::Lerp((0.35f + 0.45f * Gait.Run) * Step.Lift, 0.5f, Air);
			// Opposite the leg. Walking: a loose swing. Running: elbows bent and pumping. Jumping: out for balance.
			const float Swing = -Step.Ahead;
			const FVector Loose(3.f + Gait.Swing * Hgt * Swing, Side * (RiderDims.ShoulderHalf + 5.f), RiderDims.Torso - (RiderDims.UpperArm + RiderDims.Forearm + RiderDims.Hand) * 0.96f + 5.f * FMath::Abs(Step.Ahead));
			const FVector Pump(16.f + 0.14f * Hgt * Swing, Side * (RiderDims.ShoulderHalf - 2.f), RiderDims.Torso * 0.52f + 0.09f * Hgt * Swing);
			const FVector Balance(14.f, Side * (RiderDims.ShoulderHalf + 30.f), RiderDims.Torso * 0.8f);
			T.Grip[s] = Hip + FMath::Lerp(FMath::Lerp(Loose, Pump, Gait.Elbow), Balance, Air);
		}
	}	// Layer the gesture onto the normal steering, lean and pedal pose. Head leads hand.
	const float Raise = FMath::SmoothStep(0.f, 1.f, PulseBlend);
	if (Raise > 0.f)
	{
		PulseFollow = FMath::RInterpTo(PulseFollow, PulseView, Dt, 16.f);
		const FTransform& Body = BodyPivot->GetComponentTransform();
		const FVector Reach = Body.InverseTransformVectorNoScale(PulseFollow.Vector());
		const FRotator Gaze = Body.InverseTransformVectorNoScale(PulseView.Vector()).Rotation();
		T.HeadYaw = FMath::Lerp(T.HeadYaw, FMath::DegreesToRadians(FMath::Clamp(float(Gaze.Yaw), -65.f, 65.f)), Raise);
		T.HeadPitch -= Raise * FMath::DegreesToRadians(FMath::Clamp(float(Gaze.Pitch), -25.f, 25.f));
		const auto Brace = MRDrive::Brace(Spd);
		const float Clock = GetWorld()->GetTimeSeconds();
		const float Drift = Brace.Shake * (0.75f * FMath::Sin(Clock * 4.2f) + 0.25f * FMath::Sin(Clock * 13.7f));
		T.TorsoBias += Brace.Tuck * Raise;
		const FVector Lift = Hip + FVector(10, 22, RiderDims.Torso + Drift + PulseFlash * 4.f);
		FVector Hold = Lift + Reach * (50.f * Brace.Reach - PulseFlash * 9.f);
		// First person: held low on the right at arm's length, so it never hides the sight or the road.
		if (bLocal && CameraMode == EMRCameraMode::FirstPerson)
			Hold = LastRiderPose.Eye + Reach.Rotation().RotateVector(FVector(56.f - 4.f * Brace.Tuck - PulseFlash * 9.f, 25.f, -27.f + Drift + PulseFlash * 3.f));
		T.Grip[1] = FMath::Lerp(T.Grip[1], Hold, Raise);
		T.BodyRoll += 0.08f * Raise * Reach.Y;
	}
	// Carry injuries: hunch over a sore torso or back, nurse a hurt arm at rest, favour the legs on foot.
	if (bLocal && LocalRide.Fx > 0.f)
	{
		const float* Hurt = LocalRide.Hurt;
		const float Show = FMath::Min(LocalRide.Fx, 1.f), Core = FMath::Max(Hurt[0], Hurt[4]) * Show;
		T.TorsoBias += 0.2f * Core;
		T.HeadPitch += 0.16f * Core;
		T.BodyRoll += 0.07f * Show * (Hurt[2] - Hurt[1]);
		const float Brakes = FMath::Max(Input.FrontBrake, Input.RearBrake);
		for (int32 s = 0; s < 2; ++s)
		{
			const float Goal = Raise > 0.f || StuntBlend > 0.f ? 0.f : MRSim::NurseArm(Hurt[1 + s] * Show, Spd, Brakes);
			ArmNurse[s] = FMath::FInterpTo(ArmNurse[s], Goal, Dt, 3.f);
			// Against the front of the ribs, wherever the torso leans (its frame from the last pose: X forward, Z up the spine).
			const FVector Ribs = LastRiderPose.Seg[static_cast<int32>(EMRRiderSeg::Torso)].TransformPosition(FVector(RiderDims.Torso * 0.4f, s ? 2.f : -2.f, RiderDims.Torso * 0.45f));
			T.Grip[s] = FMath::Lerp(T.Grip[s], Ribs, FMath::SmoothStep(0.f, 1.f, ArmNurse[s]));
		}
	}
	T.Hip = Hip;
	T.HeadHint = Head;
	if (bLocal && !MRStunts::Available(StuntId, Cat, bAir)) StuntId = 0;
	if (DisplayStunt != StuntId && StuntBlend <= 0)
	{
		DisplayStunt = StuntId;
		StuntClock = 0;
	}
	if (DisplayStunt!=StuntId && (DisplayStunt==17 || DisplayStunt==18 || DisplayStunt==20))
		StuntClock=FMath::Min(.92f,StuntClock+DeltaSeconds*4.f);
	else StuntClock += DeltaSeconds;
	StuntBlend = FMath::FInterpConstantTo(StuntBlend, DisplayStunt && DisplayStunt == StuntId ? 1.f : 0.f, DeltaSeconds, 4.f);
	MRStunts::Pose(T, DisplayStunt, FMath::SmoothStep(0.f,1.f,StuntBlend), StuntClock, Hgt, RigSeat, RigBars);
	if(bLocal && !bReplayPlaying && !bCrashedNow)
	{
		const auto* OwnerPC=Cast<AMRPlayerController>(GetController());
		const float Offset=OwnerPC?OwnerPC->HandsetOffset():-1.f;
		if(Offset>=0)
		{
			T.HandsetLift=1.f-FMath::Clamp(Offset/850.f,0.f,1.f);
			T.HandsetFromEye=FVector(1.5,0,0)+FirstPersonCamera->GetRelativeRotation().RotateVector(
				FVector(23,8.5,-6-Offset*.025));
		}
	}

	FMRRiderPose Pose;
	MRSolveRiderPose(RiderDims, T, Pose);
	if (DisplayStunt==18)
	{
		const float Angle = -360.f * FMath::SmoothStep(.16f,.91f,StuntClock);
		const FQuat Q = FRotator(0,Angle,0).Quaternion();
		const FTransform Rot(Q,RigBars-Q.RotateVector(RigBars));
		for (auto& Segment : Pose.Seg) Segment = Segment * Rot;
		for (auto& Joint : Pose.Joint) Joint = Rot.TransformPosition(Joint);
	}
	LastRiderPose = Pose;
	if (Raise > 0.f)
	{
		if (!PulseTrail)
		{
			PulseTrail = AddPart(BodyPivot, SphereMesh, {}, {}, FVector(1), FLinearColor(0.2f,4.f,5.f), -1);
			PulseTrail->SetCastShadow(false);
		}
		const FVector Hand = BodyPivot->GetComponentTransform().TransformPosition(Pose.Joint[int32(EMRRiderJoint::HandR)]);
		const FVector Dir = PulseFollow.Vector();
		BuildBlaster();
		Blaster->SetVisibility(true);
		const FRotator Kick = PulseFollow + FRotator(PulseFlash * 5.f, 0.f, 0.f);
		Blaster->SetWorldLocationAndRotation(Hand + Kick.RotateVector(FVector(0, 0, 3.f)), Kick);
		Blaster->SetWorldScale3D(FVector(FMath::Max(.02f, Raise)));
		BlasterMuzzle = Hand + Dir * BlasterLength + FVector(0, 0, 8);
		PulseTrail->SetVisibility(PulseFlash > 0.f);
		if (PulseFlash > 0.f)
		{
			PulseTrail->SetWorldLocationAndRotation(Hand + PulseView.Vector()*(80.f+380.f*(1.f-PulseFlash)), PulseView);
			PulseTrail->SetWorldScale3D(FVector(1.25,.075,.075)*PulseFlash);
		}
	}
	for (int32 i = 0; i < static_cast<int32>(EMRRiderSeg::Count); ++i)
		if (RiderSegs[i]) RiderSegs[i]->SetRelativeTransform(Pose.Seg[i]);
	FirstPersonCamera->SetRelativeLocation(Pose.Eye + FVector(1.5f, 0.f, 0.f));
	// In first person the camera sits in the head: hide the head (and helmet) for the local player.
	if (USceneComponent* HeadSeg = RiderSegs[static_cast<int32>(EMRRiderSeg::Head)])
	{
		const bool bShow = !(bLocal && (CameraMode == EMRCameraMode::FirstPerson || HandsetBlendStart>=0));
		if (HeadSeg->IsVisible() != bShow) HeadSeg->SetVisibility(bShow, true);
	}
}

void AMRRideVehicle::UpdateRagdoll(float DeltaSeconds)
{
	if (Rig.IsActive())
	{
		Ragdoll.Time += DeltaSeconds;
		Rig.Tick(DeltaSeconds, RiderSegs);
		USceneComponent* Head = RiderSegs[int32(EMRRiderSeg::Head)];
		Head->SetVisibility(true, true);
		FirstPersonCamera->SetWorldLocation(Head->GetComponentTransform().TransformPosition(CrashEye));
		return;
	}
	// Ground under each joint (the rider's own bike doesn't count).
	float GroundZ[FMRRiderRagdoll::NJ];
	FCollisionQueryParams Q(SCENE_QUERY_STAT(MRRagdollTrace), false, this);
	for (int32 i = 0; i < FMRRiderRagdoll::NJ; ++i)
	{
		const FVector Pt = Ragdoll.P[i];
		FHitResult Hit;
		GroundZ[i] = GetWorld()->LineTraceSingleByChannel(Hit, Pt + FVector(0.f, 0.f, 120.f), Pt - FVector(0.f, 0.f, 400.f), ECC_Visibility, Q)
			? static_cast<float>(Hit.ImpactPoint.Z) : -1e7f;
	}
	Ragdoll.Step(DeltaSeconds, GroundZ);
	FMRRiderPose W;
	Ragdoll.GetPose(W);
	for (int32 i = 0; i < static_cast<int32>(EMRRiderSeg::Count); ++i)
		if (RiderSegs[i]) RiderSegs[i]->SetWorldTransform(W.Seg[i]);
	FirstPersonCamera->SetWorldLocation(W.Eye);
	if (USceneComponent* HeadSeg = RiderSegs[static_cast<int32>(EMRRiderSeg::Head)])
		if (!HeadSeg->IsVisible()) HeadSeg->SetVisibility(true, true); // see yourself fall
}

void AMRRideVehicle::UpdateMaterials()
{
	for (UMaterialInstanceDynamic* M : PaintMaterials) if (M) M->SetVectorParameterValue(TEXT("Color"), BikeFrameColor);
	for (UMaterialInstanceDynamic* M : FrameMaterials) if (M) M->SetVectorParameterValue(TEXT("Color"), BikeFrameColor);
	for (UMaterialInstanceDynamic* M : RimMaterials) if (M) M->SetVectorParameterValue(TEXT("Color"), BikeRimColor);
	for (UMaterialInstanceDynamic* M : PlasticMaterials) if (M) M->SetVectorParameterValue(TEXT("Color"), BikePlasticColor);
	for (UMaterialInstanceDynamic* M : JacketMaterials) if (M) M->SetVectorParameterValue(TEXT("Color"), JacketColor);
	LastDirt=-1;
	for (UMaterialInstanceDynamic* M : HelmetMaterials) if (M) M->SetVectorParameterValue(TEXT("Color"), HelmetColor);
}

// ---------------------------------------------------------------------------
// Tick
// ---------------------------------------------------------------------------

bool AMRRideVehicle::IsRemoteProxy() const
{
	return !IsLocallyControlled();
}

FString AMRRideVehicle::GetRiderDisplayName() const
{
	if (!DisplayName.IsEmpty()) return DisplayName;
	const APlayerState* PS = GetPlayerState();
	return PS ? PS->GetPlayerName() : FString();
}

float AMRRideVehicle::GetSpeedMps() const
{
	return IsRemoteProxy() ? LatestRemote.Speed / 100.f : Sim.Speed;
}

void AMRRideVehicle::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!bConfigApplied) return;
	if (bReplayPlaying)
	{
		ReplayClock += DeltaSeconds * 0.85f;
		const int32 Frame = FMath::Clamp(FMath::FloorToInt(ReplayClock * 30.f), 0, ReplayFrames.Num() - 1);
		if (ReplayFrames.IsValidIndex(Frame))
		{
			const auto& Sample = ReplayFrames[(ReplayHead + Frame) % ReplayFrames.Num()];
			SetActorTransform(Sample.Transform, false, nullptr, ETeleportType::TeleportPhysics);
			DisplayPitch = Sample.Pitch;
			DisplayLean = Sample.Lean;
		}
		if (Frame >= ReplayFrames.Num() - 1)
		{
			bReplayPlaying = false;
			SetActorTransform(ReplayReturnTransform, false, nullptr, ETeleportType::TeleportPhysics);
		}
		UpdateVisualPose(DeltaSeconds);
		UpdateCamera(DeltaSeconds);
		UpdateAudio();
		return;
	}

	if (const AMRWorldEnvironment* Env = AMRWorldEnvironment::Get(this))
	{
		if (Headlight)
		{
			const bool On=Env->IsNight() && LocalRide.Fx*LocalRide.Parts.Front<.9f;
			if (Headlight->IsVisible()!=On) Headlight->SetVisibility(On);
		}
		Wetness = Env->GetRoadWetness();
		auto* PC=IsLocallyControlled()?Cast<AMRPlayerController>(GetController()):nullptr;
		const auto* User=PC?PC->GetProfile():nullptr;
		const float WeatherVolume=User?FMath::Clamp(User->RainVolume,0.f,1.f):0.f;
		Audio->SetRain(Env->RainLevel()*WeatherVolume);
		// Closer strikes flash harder and rumble sooner.
		if (HeardStrikes>=0 && HeardStrikes!=Env->StrikeCount()) Audio->TriggerThunder(Env->StrikeDistanceKm()*2.9f,WeatherVolume/(.7f+.3f*Env->StrikeDistanceKm()));
		HeardStrikes=Env->StrikeCount();
		Audio->SetHelmet(User && !bOnFoot && (User->HelmetAudio==2 || (User->HelmetAudio==1 && CameraMode==EMRCameraMode::FirstPerson))?1.f:0.f);
	}

	if (IsLocallyControlled())
	{
		#if !UE_BUILD_SHIPPING
		static bool bParkStarted=false, bCheckedLines=false;
		if (bParkStarted && !bCheckedLines && GetWorld()->GetTimeSeconds()>7.f)
		{
			bCheckedLines=true;
			for (double Y : {-9000.,-6400.,-3750.,3750.,6400.,9000.})
			{
				int32 DirtSamples=0;
				float Peak=0;
				for (int32 I=0; I<240; ++I)
				{
					const FVector2D Q(2163200.-24500.+I*100.,-755200.+Y);
					float Z=0;
					AMRGeoWorld::GetGroundHeight(Q.X,Q.Y,Z);
					FHitResult Hit;
					FCollisionQueryParams Query(SCENE_QUERY_STAT(ParkCheck),false,this);
					Query.bReturnPhysicalMaterial=true;
					if (GetWorld()->LineTraceSingleByChannel(Hit,FVector(Q,Z+500),FVector(Q,Z-150),ECC_Visibility,Query) &&
						SurfaceFromPhysical(UPhysicalMaterial::DetermineSurfaceType(Hit.PhysMaterial.Get()))==MRSim::ESurface::Dirt)
					{
						++DirtSamples;
						Peak=FMath::Max(Peak,float(Hit.ImpactPoint.Z-Z));
					}
				}
				UE_LOG(LogTemp,Display,TEXT("Park check: y %.0f dirt %d/240 peak %.0f cm"),Y,DirtSamples,Peak);
			}
		}
		if (!bParkStarted && GetWorld()->GetTimeSeconds()>2.f && FParse::Param(FCommandLine::Get(),TEXT("RideCheck")))
		{
			bParkStarted=true;
			TeleportRider(FVector2D(2138200,-755200),0);
		}
		// -WallCrashTest=<seconds>: ride into an imaginary wall at 25 m/s every 10 s, through the real crash code.
		static float WallCrashAt=0.f;
		static const bool bWallCrashDue=FParse::Value(FCommandLine::Get(),TEXT("WallCrashTest="),WallCrashAt);
		if (bWallCrashDue && GetWorld()->GetTimeSeconds()>WallCrashAt)
		{
			WallCrashAt+=10;
			FHitResult Wall;
			Wall.ImpactNormal=(-GetActorForwardVector()+GetActorRightVector()*.35f).GetSafeNormal2D();
			Sim.Speed=25.f;
			HandleWallHit(Wall);
		}
#endif
		if (!bGhost)
		{
			SimulateLocal(DeltaSeconds);
			KeepAboveGround();
		}
		// Capture at a fixed rate independent of render FPS. Never shift the entire history.
		const FReplayFrame Current{GetActorTransform(), DisplayPitch, DisplayLean};
		if (!bReplayHasPrevious)
		{
			ReplayPrevious = Current;
			bReplayHasPrevious = true;
		}
		constexpr double Interval = 1.0 / 30.0;
		ReplayRemainder += FMath::Clamp(DeltaSeconds, 0.f, 1.f);
		while (ReplayRemainder >= Interval)
		{
			ReplayRemainder -= Interval;
			const float Alpha = FMath::Clamp(1.f - float(ReplayRemainder) / FMath::Max(DeltaSeconds, UE_SMALL_NUMBER), 0.f, 1.f);
			FReplayFrame Sample;
			Sample.Transform.Blend(ReplayPrevious.Transform, Current.Transform, Alpha);
			Sample.Pitch = FMath::Lerp(ReplayPrevious.Pitch, Current.Pitch, Alpha);
			Sample.Lean = FMath::Lerp(ReplayPrevious.Lean, Current.Lean, Alpha);
			if (ReplayFrames.Num() < ReplayCapacity) ReplayFrames.Add(Sample);
			else
			{
				ReplayFrames[ReplayHead] = Sample;
				ReplayHead = (ReplayHead + 1) % ReplayCapacity;
			}
		}
		ReplayPrevious = Current;

		SendTimer += DeltaSeconds;
		const float SendInterval = 1.f / FMath::Max(5.f, GetDefault<UMRNetworkSettings>()->ClientSendRate);
		if (SendTimer >= SendInterval)
		{
			SendTimer = FMath::Fmod(SendTimer, SendInterval);
			const FMRNetRideState S = PackState();
			if (HasAuthority())
			{
				ReplicatedState = S; // listen-server host: replicate directly
			}
			else
			{
				ServerSubmitState(S);
			}
		}
	}
	else
	{
		InterpolateRemote(DeltaSeconds);
	}

	UpdateVisualPose(DeltaSeconds);
	if (IsLocallyControlled())
	{
		UpdateCamera(DeltaSeconds);
		UpdateForceFeedback(DeltaSeconds);
	}
	UpdateAudio();

	for (int32 i = TrickPopups.Num() - 1; i >= 0; --i)
	{
		TrickPopups[i].TimeShown += DeltaSeconds;
		if (TrickPopups[i].TimeShown > 3.f) TrickPopups.RemoveAt(i);
	}
}

void AMRRideVehicle::ToggleReplay()
{
	if (bReplayPlaying)
	{
		bReplayPlaying = false;
		SetActorTransform(ReplayReturnTransform, false, nullptr, ETeleportType::TeleportPhysics);
		return;
	}
	if (ReplayFrames.Num() < 30) return;
	ReplayReturnTransform = GetActorTransform();
	ReplayClock = 0.f;
	bReplayPlaying = true;
}

// ---------------------------------------------------------------------------
// Local simulation
// ---------------------------------------------------------------------------

/** One step on foot: turn, walk or run, jump, slide along walls, climb kerbs and follow the ground. */
void AMRRideVehicle::WalkMove(float Dt, float Forward, float Turn, bool bSprint, bool bJump)
{
	if (Dt <= 0.f) return;
	const FVector From = GetActorLocation();
	const float Yaw = GetActorRotation().Yaw + Turn * 140.f * Dt;
	SetActorRotation(FRotator(0.f, Yaw, 0.f));
	const float Pace = MRSim::FootSpeed(bSprint && Forward > 0.2f, LocalRide.Winded) * 100.f * LocalRide.Walk;
	const FVector Step = FRotator(0.f, Yaw, 0.f).Vector() * FMath::Clamp(Forward, -0.5f, 1.f) * Pace * Dt;
	FHitResult Hit;
	if (!Step.IsNearlyZero()) AddActorWorldOffset(Step, true, &Hit);
	if (Hit.bStartPenetrating) AddActorWorldOffset(FVector(Hit.Normal.X, Hit.Normal.Y, 0.f) * (Hit.PenetrationDepth + 1.f));
	else if (Hit.bBlockingHit) AddActorWorldOffset(FVector::VectorPlaneProject(Step * (1.f - Hit.Time), FVector(Hit.Normal.X, Hit.Normal.Y, 0.f).GetSafeNormal()), true);

	FVector Here = GetActorLocation();
	const float Feet = From.Z - ContactToCenterUpCm;
	if (bJump && !bJumpHeld && !FootJump.Air)
	{
		FootFloor = Feet;
		FootJump.Start(LocalRide.Jump);
	}
	bJumpHeld = bJump;
	FHitResult Below;
	FCollisionQueryParams Query(SCENE_QUERY_STAT(MRWalk), false, this);
	const bool bGround = GetWorld()->LineTraceSingleByChannel(Below, FVector(Here.X, Here.Y, Feet + 60.f), FVector(Here.X, Here.Y, Feet - 5000.f), ECC_Visibility, Query);
	if (FootJump.Air)
	{
		if (bGround && Below.ImpactPoint.Z > Feet + 45.f) { Here.X = From.X; Here.Y = From.Y; } // jumped at a wall top
		const float Ground = bGround ? (Below.ImpactPoint.Z - FootFloor) / 100.f : -200.f;
		FootJump.Tick(Dt, FMath::Max(LocalRide.GravityScale, 0.1f), Ground);
		Here.Z = FootFloor + FootJump.Height * 100.f + ContactToCenterUpCm;
		// Stop at a ceiling or bridge deck.
		FHitResult Above;
		if (FootJump.Speed > 0.f && GetWorld()->LineTraceSingleByChannel(Above, From, FVector(Here.X, Here.Y, Here.Z + RiderDims.Height - ContactToCenterUpCm), ECC_Visibility, Query))
		{
			FootJump.Speed = 0.f;
			Here.Z = From.Z;
			FootJump.Height = (Feet - FootFloor) / 100.f;
		}
		SetActorLocation(Here);
	}
	else if (bGround)
	{
		FootJump.Tick(Dt, 1.f, 0.f);
		if (Below.ImpactPoint.Z > Feet + 45.f) Here = From; // too high to step onto
		else Here.Z = FMath::Max(Below.ImpactPoint.Z, Feet - 500.f * Dt) + ContactToCenterUpCm;
		SetActorLocation(Here);
	}
	WalkPace = FMath::FInterpTo(WalkPace, FVector::Dist2D(From, Here) / 100.f / Dt, Dt, 9.f);
	if (!FootJump.Air) WalkPhase = FMath::Fmod(WalkPhase + (Forward < 0.f ? -1.f : 1.f) * WalkPace * Dt * 2.f * PI / MRSim::FootGait(WalkPace).Stride, 2.f * PI);
}

/** Leaves a still copy of the bike, on its stand, where the rider got off. */
void AMRRideVehicle::ParkBike()
{
	ClearParkedBike();
	ParkedAt = GetActorTransform();
	auto Keep = [this](USceneComponent* New, const USceneComponent* Old)
	{
		New->SetUsingAbsoluteLocation(true);
		New->SetUsingAbsoluteRotation(true);
		New->SetUsingAbsoluteScale(true);
		New->SetupAttachment(GetRootComponent());
		New->RegisterComponent();
		// Lean it onto a side stand, about the line where the tyres touch the ground.
		const FVector Foot = ContactFrameOriginWorld();
		const FQuat Lean(GetActorForwardVector(), FMath::DegreesToRadians(-9.f));
		FTransform At = Old->GetComponentTransform();
		At.SetLocation(Foot + Lean.RotateVector(At.GetLocation() - Foot));
		At.SetRotation(Lean * At.GetRotation());
		New->SetWorldTransform(At);
		ParkedParts.Add(New);
	};
	TSet<const USceneComponent*> Body;
	for (USceneComponent* Seg : RiderSegs) if (Seg) Body.Add(Seg);
	auto Worn = [&](const USceneComponent* C)
	{
		for (; C; C = C->GetAttachParent()) if (Body.Contains(C)) return true;
		return false;
	};
	for (UProceduralMeshComponent* C : VehicleMeshes)
	{
		if (!C || !C->IsVisible() || Worn(C)) continue;
		auto* New = NewObject<UProceduralMeshComponent>(this);
		New->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Keep(New, C);
		for (int32 I = 0; I < C->GetNumSections(); ++I)
			if (const FProcMeshSection* Section = C->GetProcMeshSection(I))
			{
				New->SetProcMeshSection(I, *Section);
				New->SetMaterial(I, C->GetMaterial(I));
			}
	}
	for (UStaticMeshComponent* C : VisualParts)
	{
		if (!C || !C->IsVisible() || C->bHiddenInGame || Worn(C)) continue;
		auto* New = NewObject<UStaticMeshComponent>(this);
		New->SetStaticMesh(C->GetStaticMesh());
		New->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Keep(New, C);
		for (int32 I = 0; I < C->GetNumMaterials(); ++I) New->SetMaterial(I, C->GetMaterial(I));
	}
}

void AMRRideVehicle::ClearParkedBike()
{
	for (USceneComponent* C : ParkedParts) if (C) C->DestroyComponent();
	ParkedParts.Reset();
}

void AMRRideVehicle::ShowBike(bool bShow)
{
	for (UStaticMeshComponent* C : VisualParts) if (C) C->SetVisibility(bShow, true);
	for (UProceduralMeshComponent* C : VehicleMeshes) if (C) C->SetVisibility(bShow, true);
	for (USceneComponent* C : { FrontWheel.Get(), RearWheel.Get(), FrontLowers.Get(), SteerPivot.Get(), SwingPivotComp.Get() }) if (C) C->SetVisibility(bShow, true);
	if (!bShow) for (USceneComponent* C : RiderSegs) if (C) C->SetVisibility(true, true);
}
#if WITH_DEV_AUTOMATION_TESTS
/** Get off, walk for two seconds, turn, and get back on. */
bool AMRRideVehicle::CheckWalking()
{
	const FVector Start = GetActorLocation();
	const FRotator Facing = GetActorRotation();
	const FVector Box = Collision->GetUnscaledBoxExtent();
	if (!bOnFoot) ToggleOnFoot();
	if (!bOnFoot) return false;
	for (int32 I = 0; I < 40; ++I) WalkMove(0.05f, 1.f, 0.f);
	const float Far = FVector::Dist2D(Start, GetActorLocation());
	float Ground = 0.f;
	const bool bGround = AMRGeoWorld::GetGroundHeight(GetActorLocation().X, GetActorLocation().Y, Ground);
	const float Height = GetActorLocation().Z - ContactToCenterUpCm - Ground;
	const float Pace = WalkPace;
	for (int32 I = 0; I < 10; ++I) WalkMove(0.05f, 0.f, 1.f);
	const float Turned = FMath::FindDeltaAngleDegrees(Facing.Yaw, GetActorRotation().Yaw);
	// The bike stays where it was left: too far away it cannot be mounted, beside it it can.
	SetActorLocation(ParkedAt.GetLocation() + GetActorRightVector() * 600.f, false, nullptr, ETeleportType::TeleportPhysics);
	const bool bStood = HasParkedBike();
	ToggleOnFoot();
	const bool bTooFar = bOnFoot;
	SetActorLocation(ParkedAt.GetLocation() + GetActorRightVector() * 120.f, false, nullptr, ETeleportType::TeleportPhysics);
	ToggleOnFoot();
	const bool bGone = !HasParkedBike();
	SetActorLocationAndRotation(Start, Facing, false, nullptr, ETeleportType::TeleportPhysics);
	UE_LOG(LogManchesterRide, Display, TEXT("Walk check: %.0f cm in 2 s, %.2f m/s, feet %.0f cm above the ground, turned %.0f degrees"), Far, Pace, Height, Turned);
	return Far > 200.f && Far < 520.f && bGround && FMath::Abs(Height) < 60.f && Turned > 40.f && bStood && bTooFar && bGone && !bOnFoot && Collision->GetUnscaledBoxExtent().Equals(Box);
}
#endif

void AMRRideVehicle::SimulateLocal(float DeltaSeconds)
{
	if (bBlown)
	{
		// Nothing left to ride: wait for the respawn.
		Sim.Speed = 0.f;
		CrashRespawnTimer += DeltaSeconds;
		if (CrashRespawnTimer > CrashRespawnDelay) RequestRespawn();
		return;
	}
	if (bOnFoot)
	{
		// The bike stays parked while the rider uses this pawn for local walking.
		// This is intentionally client-side until a dedicated networked character
		// pawn is added to the relay protocol.
		// The brake turns into reverse once stopped, so either one walks backwards.
		float Forward = Input.Throttle - FMath::Max(Input.FrontBrake, Input.Reverse);
#if WITH_EDITOR
		static const bool bWalkShot = FParse::Param(FCommandLine::Get(), TEXT("MRShotFoot")); // pictures: keep walking
		if (bWalkShot) Forward = 0.6f;
		if (WalkShow) { WalkMove(DeltaSeconds, 1.f, 0.f, WalkShow > 1, WalkShow == 3); Input = {}; }
		else
#endif
		WalkMove(DeltaSeconds, Forward, Input.Steer, Input.bStand || Input.bWheelie, Input.bHop);
		Sim.Speed = 0.f;
		Sim.Pitch = Sim.Lean = Sim.Steer = 0.f;
		Sim.bAirborne = Sim.bCrashed = Sim.bFrontGrounded = false;
		Sim.bRearGrounded = true;
		DisplayPitch = DisplayLean = DisplaySteer = 0.f;
		return;
	}
	SimAccumulator += FMath::Min(DeltaSeconds, 0.1f);
	int32 Steps = 0;
	while (SimAccumulator >= SimDt && Steps < MaxSubsteps)
	{
		// Latch on the first fixed-step transition, even when instant remount clears Sim this frame.
		const bool WasCrashed=Sim.bCrashed;
		const MRSim::FRideImpact Before{Sim.Speed,Sim.VerticalSpeed,FMath::Clamp(Sim.Lean*2.f,-1.f,1.f),false,true};
		SimStep(SimDt);
		if (LocalRide.TrackImpacts && !WasCrashed && Sim.bCrashed && !PendingImpact.Pending)
			PendingImpact=Before;
		SimAccumulator -= SimDt;
		++Steps;
	}
	if (Steps == MaxSubsteps) SimAccumulator = 0.f;

	DisplayPitch = Sim.Pitch;
	DisplayLean = Sim.Lean;
	DisplaySteer = Sim.Steer;
	DisplayAirYaw = Sim.AirYaw;
	DisplayCompF = Sim.CompressionFront;
	DisplayCompR = Sim.CompressionRear;

	ProcessTrickEvents();
	UpdateSafeTransform(DeltaSeconds);

	if (Sim.bCrashed)
	{
		CrashRespawnTimer += DeltaSeconds;
		if (LocalRide.Instant || CrashRespawnTimer > CrashRespawnDelay)
		{
			RequestRespawn();
		}
	}
	else
	{
		CrashRespawnTimer = 0.f;
		bWallCrush = false;
	}

	// Fell out of the world (e.g. off the edge of the streamed area)
	if (GetActorLocation().Z < -20000.f)
	{
		RequestRespawn();
	}
}

FString AMRRideVehicle::FootProblem() const
{
	if (Sim.bCrashed || bRagdoll) return TEXT("Wait until you are back on your feet");
	if (bReplayPlaying) return TEXT("Finish the replay first");
	if (!bOnFoot && (Sim.bAirborne || FMath::Abs(GetSpeedMps()) > 3.f)) return TEXT("Slow down to get off");
	if (bOnFoot && FootJump.Air) return TEXT("Land first");
	if (bOnFoot && HasParkedBike() && FVector::Dist(GetActorLocation(), ParkedAt.GetLocation()) > 350.f)
		return FString::Printf(TEXT("Your bike is %.0f m away. Respawn brings you back to it"), FVector::Dist2D(GetActorLocation(), ParkedAt.GetLocation()) / 100.f);
	return FString();
}

void AMRRideVehicle::ToggleOnFoot()
{
	if (!IsLocallyControlled() || !FootProblem().IsEmpty()) return;
	if (!bOnFoot)
	{
		Sim.Speed = 0.f;
		StuntId = DisplayStunt = 0;
		StuntBlend = 0.f;
		ParkBike();
		bOnFoot = true;
		bJumpHeld = true; // a held hop button is not a jump
		FootJump = {};
		WalkPace = WalkPhase = 0.f;
		RideBox = Collision->GetUnscaledBoxExtent();
		Collision->SetBoxExtent(FVector(25.f, 25.f, FMath::Max(10.f, ContactToCenterUpCm - 30.f))); // clear of the ground, so kerbs do not block it
		ShowBike(false);
		// Step off to the left, or the right if something is there.
		const FVector Left = -GetActorRightVector() * 75.f;
		FHitResult Hit;
		AddActorWorldOffset(Left, true, &Hit);
		if (Hit.bBlockingHit) { SetActorLocation(ParkedAt.GetLocation()); AddActorWorldOffset(-Left, true); }
	}
	else
	{
		if (HasParkedBike()) SetActorLocationAndRotation(ParkedAt.GetLocation(), ParkedAt.Rotator(), false, nullptr, ETeleportType::TeleportPhysics);
		ClearParkedBike();
		bOnFoot = false;
		FootJump = {};
		Collision->SetBoxExtent(RideBox);
		ShowBike(true);
		SimAccumulator = 0.f;
	}
	UE_LOG(LogManchesterRide, Log, TEXT("%s"), bOnFoot ? TEXT("Got off the bike") : TEXT("Back on the bike"));
}
FVector AMRRideVehicle::ContactFrameOriginWorld() const
{
	const FTransform& T = GetActorTransform();
	return T.TransformPosition(FVector(-ContactToCenterFwdCm, 0.f, -ContactToCenterUpCm));
}

void AMRRideVehicle::ComputeContactPoints(FVector& OutRear, FVector& OutFront) const
{
	// Contact frame (cm): x forward from rear contact, z up. Wheelie pivots on the
	// rear contact, stoppie on the front contact - same convention as Tests/SimTests.
	const float L = Params.Wheelbase * 100.f;
	const float P = Sim.Pitch;
	if (P >= 0.f)
	{
		OutRear = FVector::ZeroVector;
		OutFront = FVector(L * FMath::Cos(P), 0.f, L * FMath::Sin(P));
	}
	else
	{
		OutFront = FVector(L, 0.f, 0.f);
		OutRear = FVector(L - L * FMath::Cos(P), 0.f, -L * FMath::Sin(P));
	}
}

MRSim::FWheelContact AMRRideVehicle::TraceWheel(const FVector& MountWorld, float RestLengthM, FVector& OutHitPoint, FVector& OutHitNormal) const
{
	MRSim::FWheelContact C;
	const FVector Up = GetActorUpVector();
	const FVector Start = MountWorld + Up * (TraceStartPadM * 100.f);
	const FVector End = MountWorld - Up * ((RestLengthM + 0.05f) * 100.f);

	FCollisionQueryParams Q(SCENE_QUERY_STAT(MRWheelTrace), false, this);
	Q.bReturnPhysicalMaterial = true;
	FHitResult Hit;
	if (GetWorld()->LineTraceSingleByChannel(Hit, Start, End, ECC_Visibility, Q))
	{
		C.bHit = true;
		C.Distance = FMath::Max(0.f, Hit.Distance / 100.f - TraceStartPadM);
		C.NormalZ = FMath::Max(0.f, FVector::DotProduct(Hit.ImpactNormal, Up));
		C.Surface = SurfaceFromPhysical(UPhysicalMaterial::DetermineSurfaceType(Hit.PhysMaterial.Get()));
		OutHitPoint = Hit.ImpactPoint;
		OutHitNormal = Hit.ImpactNormal;
	}
	return C;
}

void AMRRideVehicle::SimStep(float Dt)
{
	// --- Build inputs ---
	MRSim::FRiderInput In = Input;
#if !UE_BUILD_SHIPPING
	static const bool TestRide=FParse::Param(FCommandLine::Get(),TEXT("RideCheck"));
	if (TestRide)
	{
		const float T0=GetWorld()->GetTimeSeconds();
		In.bWheelie=T0>4 && T0<10;
		In.Throttle=T0>3 && T0<10 ? .6f : 0;
	}
#endif
	In.GearRequest = FMath::Clamp(PendingGear, -1, 1);
	PendingGear -= In.GearRequest;

	// --- Sample wheel contacts at the hub mount points ---
	FVector CR, CF;
	ComputeContactPoints(CR, CF);
	const float P = Sim.Pitch;
	const FVector BodyUp(-FMath::Sin(P), 0.f, FMath::Cos(P));
	const FVector MountR = CR + BodyUp * (Params.Rear.RestLength * 100.f);
	const FVector MountF = CF + BodyUp * (Params.Front.RestLength * 100.f);
	const FTransform& T = GetActorTransform();
	const FVector Origin(-ContactToCenterFwdCm, 0.f, -ContactToCenterUpCm);

	FVector HitR = FVector::ZeroVector, HitF = FVector::ZeroVector, NR = FVector::UpVector, NF = FVector::UpVector;
	const MRSim::FWheelContact Rear = TraceWheel(T.TransformPosition(Origin + MountR), Params.Rear.RestLength, HitR, NR);
	const MRSim::FWheelContact Front = TraceWheel(T.TransformPosition(Origin + MountF), Params.Front.RestLength, HitF, NF);
	{
		auto Rough = [](const MRSim::FWheelContact& C) { using MRSim::ESurface; return C.bHit && (C.Surface == ESurface::Gravel || C.Surface == ESurface::Grass || C.Surface == ESurface::Mud || C.Surface == ESurface::Dirt || C.Surface == ESurface::ForestTrail); };
		bOnRoughGround = Rough(Rear) || Rough(Front);
	}

	MRSim::FEnvironment Env;
	Env.Wetness = Wetness;
	Env.GravityScale = LocalRide.GravityScale;
	Env.SlopePitch = Sim.GroundPitch;
	const FVector Fwd = GetActorForwardVector();
	const FVector Up = GetActorUpVector();
	auto NormalSlope = [&](const FVector& N) { return FMath::Atan2(-FVector::DotProduct(N, Fwd), FVector::DotProduct(N, Up)); };
	if (Rear.bHit && Front.bHit)
	{
		const FVector D = HitF - HitR;
		Env.SlopePitch = Sim.GroundPitch + FMath::Atan2(FVector::DotProduct(D, Up), FMath::Max(10.f, FVector::DotProduct(D, Fwd)));
	}
	else if (Rear.bHit) Env.SlopePitch = Sim.GroundPitch + NormalSlope(NR);
	else if (Front.bHit) Env.SlopePitch = Sim.GroundPitch + NormalSlope(NF);
	if (Rear.bHit != Front.bHit)
	{
		const FVector Mount = T.TransformPosition(Origin + (Rear.bHit ? MountF : MountR));
		const float Rest = Rear.bHit ? Params.Front.RestLength : Params.Rear.RestLength;
		FHitResult Far;
		if (GetWorld()->LineTraceSingleByChannel(Far, Mount, Mount - Up * ((Rest + 0.6f) * 100.f), ECC_Visibility, FCollisionQueryParams(SCENE_QUERY_STAT(MRWheelDrop), false, this)))
		{
			const FVector D = Rear.bHit ? Far.ImpactPoint - HitR : HitF - Far.ImpactPoint;
			Env.bDrop = true;
			Env.DropPitch = Sim.GroundPitch + FMath::Atan2(FVector::DotProduct(D, Up), FMath::Max(10.f, FVector::DotProduct(D, Fwd)));
		}
	}

	if(bKnockedOut){Sim.Speed=Sim.LateralSpeed=0; StuntId=0; return;}
	In.Throttle*=1.f-.14f*DriveHits;
	if(DriveHits>=3) In.bHop=false;
	if(DriveHits>=4) In.bWheelie=false;
	if(DriveHits>=5) StuntId=0;
	// --- Step the simulation ---
	MRSim::FVehicleParams Effective = Params;
	LocalRide.Apply(Effective,In);
	auto StepAssist=Assist;
#if SINGLE_PLAYER_OFFLINE
	StepAssist=LocalRide.Assists(Assist);
#endif
	const MRSim::FStepResult R = MRSim::FRideSimulator::Step(Effective, StepAssist, In, Front, Rear, Env, Sim, Dt);
	#if WITH_EDITOR
	static const bool bLogSteps = FParse::Param(FCommandLine::Get(), TEXT("MRKerbLog"));
	if (bLogSteps) UE_LOG(LogTemp, Display, TEXT("Step z%.2f R%d %.1f F%d %.1f slope %.3f drop%d %.3f -> ground %.3f vz%.3f up %.3f tip %.4f%s air%d comp %.1f %.1f landed%d"), GetActorLocation().Z, Rear.bHit, Rear.Distance * 100.f, Front.bHit, Front.Distance * 100.f, Env.SlopePitch, Env.bDrop, Env.DropPitch, Sim.GroundPitch, Sim.VerticalSpeed, R.Up * 100.f, R.Tip, R.bTipFront ? TEXT("f") : TEXT("r"), Sim.bAirborne, Sim.CompressionRear * 100.f, Sim.CompressionFront * 100.f, R.bLanded);
#endif
	Tricks.Update(Params, Sim, In, R, Dt);
	if (R.bLanded)
	{
		LastLandingImpact = FMath::Max(LastLandingImpact, R.LandingImpactSpeed);
		Audio->TriggerThump(R.LandingImpactSpeed / 6.f);
	}

	// --- Move the actor ---
	FVector Delta;
	if (!Sim.bAirborne && !R.bLanded)
	{
		Delta = (Fwd * R.Forward + GetActorRightVector() * R.Right + Up * R.Up) * 100.f;
	}
	else
	{
		const FVector FlatFwd = FVector(Fwd.X, Fwd.Y, 0.f).GetSafeNormal();
		const FVector FlatRight = FVector(-FlatFwd.Y, FlatFwd.X, 0.f);
		Delta = (FlatFwd * R.Forward + FlatRight * R.Right + FVector::UpVector * R.Up) * 100.f;
	}

	FHitResult Hit;
	AddActorWorldOffset(Delta, true, &Hit);
	if (Hit.bStartPenetrating)
	{
		// The box turned into a wall or a bank with the bike. No swept move works from there, not even falling, and the
		// bike would hang where it is: out first, then on.
		AddActorWorldOffset(Hit.Normal * (Hit.PenetrationDepth + 0.5f), false);
		AddActorWorldOffset(Delta, true, &Hit);
	}
	if (Hit.bBlockingHit)
	{
		HandleWallHit(Hit);
		if (bWallCrush) return;
		const FVector Remaining = FVector::VectorPlaneProject(Delta * (1.f - Hit.Time), Hit.ImpactNormal);
		AddActorWorldOffset(Remaining, true);
	}

	const float NewYaw = GetActorRotation().Yaw + FMath::RadiansToDegrees(R.Yaw);
	SetActorRotation(FRotator(FMath::RadiansToDegrees(Sim.GroundPitch), NewYaw, 0.f));
	// The box turns about its middle, but the bike tips about the wheel that is on the ground.
	if (R.Tip != 0.f) AddActorWorldOffset(FVector(0.f, 0.f, R.Tip * ContactToCenterFwdCm * (R.bTipFront ? -1.f : 1.f)), false);
}

void AMRRideVehicle::HandleWallHit(const FHitResult& Hit)
{
	const FVector N = Hit.ImpactNormal;
#if WITH_EDITOR
	static const bool bLogHits = FParse::Param(FCommandLine::Get(), TEXT("MRKerbLog"));
	if (bLogHits) UE_LOG(LogTemp, Display, TEXT("Box hit %s/%s n(%.2f %.2f %.2f), %.0f cm above the wheels' line, speed %.1f"), *GetNameSafe(Hit.GetActor()), *GetNameSafe(Hit.GetComponent()), N.X, N.Y, N.Z, Hit.ImpactPoint.Z - (GetActorLocation().Z - ContactToCenterUpCm), Sim.Speed);
#endif
	if (N.Z > 0.65f)
	{
		// The box bottomed out on the ground (very steep transition): treat like a bump stop.
		Sim.VerticalSpeed = FMath::Max(Sim.VerticalSpeed, 0.f);
		return;
	}
	const FVector Fwd = GetActorForwardVector();
	const float Into = FMath::Max(0.f, -FVector::DotProduct(Fwd, N)); // 1 = head-on
	const float ImpactSpeed = FMath::Abs(Sim.Speed) * Into;
	if (ImpactSpeed > 6.5f)
	{
		Sim.bCrashed = true;
		if (LocalRide.TrackImpacts && !PendingImpact.Pending)
		{
			const float Side=-FVector::DotProduct(GetActorRightVector(),N);
			PendingImpact={ImpactSpeed,Sim.VerticalSpeed,Side,true,true};
		}
		bWallCrush = true;
		Sim.Speed = Sim.LateralSpeed = 0.f;
		if (APlayerController* PC = Cast<APlayerController>(GetController()))
		{
			PC->PlayDynamicForceFeedback(1.f, 0.4f, true, true, true, true);
		}
		Audio->TriggerThump(1.f);
	}
	else
	{
		Sim.Speed *= (1.f - Into);
		Sim.LateralSpeed *= 0.5f;
		if (ImpactSpeed > 1.f) Audio->TriggerThump(ImpactSpeed / 6.5f);
	}
}

void AMRRideVehicle::ProcessTrickEvents()
{
	for (const MRSim::FTrickEvent& E : Tricks.ConsumeEvents())
	{
		FMRTrickPopup Pop;
		Pop.Label = UTF8_TO_TCHAR(E.Label.c_str());
		Pop.Points = E.Points;
		TrickPopups.Add(Pop);
		if (E.Trick == MRSim::ETrick::Bail || LocalRide.SuppressRecords) continue;
		if (HasAuthority())
		{
			if (AMRGameMode* GM = GetWorld()->GetAuthGameMode<AMRGameMode>())
			{
				GM->ScoreTrick(GetPlayerState<AMRPlayerState>(), static_cast<uint8>(E.Trick), E.Points, E.Distance, E.Duration);
			}
		}
		else
		{
			ServerReportTrick(static_cast<uint8>(E.Trick), E.Points, E.Distance, E.Duration);
		}
	}
}

void AMRRideVehicle::UpdateSafeTransform(float DeltaSeconds)
{
	SafeTimer += DeltaSeconds;
	const bool bSafe = !Sim.bCrashed && !Sim.bAirborne && (Sim.bFrontGrounded || Sim.bScraping) && Sim.bRearGrounded && FMath::Abs(Sim.GroundPitch) < 0.3f;
	if (bSafe && SafeTimer > 1.f)
	{
		SafeTimer = 0.f;
		SafeLocation = GetActorLocation() + FVector(0, 0, 30.f);
		SafeYaw = GetActorRotation().Yaw;
	}
}

void AMRRideVehicle::KeepAboveGround()
{
	// Safety net against falling through the world. The streamed ground is watertight and the
	// rider's own cell is always built synchronously, but if anything ever leaves the rider below
	// the real terrain surface (a missed collision, a bad teleport), put them back on top.
	if (!GeoWorld.IsValid())
	{
		GeoCheckTimer -= GetWorld()->GetDeltaSeconds();
		if (GeoCheckTimer > 0.f) return;
		GeoCheckTimer = 2.f;
		GeoWorld = AMRGeoWorld::Find(this);
		if (!GeoWorld.IsValid()) return; // test district: flat ground at Z=0, nothing to do
	}
	const FVector Loc = GetActorLocation();
	float GroundZ = 0.f;
	if (!AMRGeoWorld::GetGroundHeight(Loc.X, Loc.Y, GroundZ)) return;
	// Photoreal map: the scanned ground can sit a little off our terrain model, so allow more slack.
	const AMRGeoWorld* GeoW = AMRGeoWorld::Find(this);
	const float Slack = (GeoW && GeoW->IsPhotoMode()) ? 450.f : 150.f;
	if (Loc.Z + ContactToCenterUpCm < GroundZ - Slack // wheels well under the surface
		&& (Loc.Z + ContactToCenterUpCm < GroundZ - 2000.f || !GeoW || !GeoW->IsBelowStreet(Loc))) // and not in an underpass
	{
		float SafeGround = 0.f;
		if (AMRGeoWorld::GetGroundHeight(SafeLocation.X, SafeLocation.Y, SafeGround) && SafeLocation.Z < SafeGround + ContactToCenterUpCm)
		{
			SafeLocation.Z = SafeGround + ContactToCenterUpCm + 50.f;
		}
		UE_LOG(LogManchesterRide, Warning, TEXT("Rider was %.0f cm below the ground at (%.0f, %.0f); respawning"), GroundZ - Loc.Z, Loc.X, Loc.Y);
		RequestRespawn();
	}
}

void AMRRideVehicle::RequestRespawn()
{
	CrashRespawnTimer = 0.f;
	if (HasAuthority())
	{
		DoRespawn(SafeLocation, SafeYaw);
	}
	else
	{
		ServerRequestRespawn();
		DoRespawn(SafeLocation, SafeYaw); // predicted; the server confirms with ClientTeleport
	}
}

void AMRRideVehicle::DoRespawn(const FVector& Location, float YawDeg)
{
	bReplayPlaying = false;
	bReplayHasPrevious = false;
	if (bBlown)
	{
		bBlown = false;
		ShowBike(true);
	}
	if (bOnFoot)
	{
		ClearParkedBike();
		bOnFoot = false;
		FootJump = {};
		Collision->SetBoxExtent(RideBox);
		ShowBike(true);
	}
	StuntId = DisplayStunt = 0;
	StuntBlend = StuntClock = 0.f;
	Tricks.CancelRun();
	SetActorLocationAndRotation(Location, FRotator(0.f, YawDeg, 0.f), false, nullptr, ETeleportType::TeleportPhysics);
	MRSim::FRideState Fresh;
	MRSim::FRideSimulator::InitState(Params, Fresh);
	Fresh.BatteryWh = Sim.BatteryWh > 0.f ? Sim.BatteryWh : Fresh.BatteryWh; // keep charge across respawns
	Fresh.FuelLitres = Sim.FuelLitres > 0.f ? Sim.FuelLitres : Fresh.FuelLitres;
	Sim = Fresh;
	SimAccumulator = 0.f;
	bServerAcceptNextTeleport = true;
}

#if WITH_EDITOR
void AMRRideVehicle::TestWheelGaps(float& Rear, float& Front) const
{
	auto Gap = [this](const USceneComponent* Wheel, float Radius)
	{
		if (!Wheel) return 0.f;
		const FVector Hub = Wheel->GetComponentLocation();
		FHitResult Hit;
		if (!GetWorld()->LineTraceSingleByChannel(Hit, Hub, Hub - FVector(0, 0, 400), ECC_Visibility, FCollisionQueryParams(NAME_None, false, this))) return 400.f;
		return FMath::Max(0.f, float(Hit.Distance) - Radius * 100.f);
	};
	Rear = Gap(RearWheel, Params.WheelRadiusRear);
	Front = Gap(FrontWheel, Params.WheelRadiusFront);
}
#endif

void AMRRideVehicle::TeleportRider(const FVector2D& Where, float YawDeg)
{
	float GroundZ = 0.f;
	AMRGeoWorld::GetGroundHeight(Where.X, Where.Y, GroundZ);
	const FVector Loc(Where.X, Where.Y, GroundZ + ContactToCenterUpCm + 60.f); // just above the road; settles in a moment
	SafeLocation = Loc;
	SafeYaw = YawDeg;
	CrashRespawnTimer = 0.f;
	if (!HasAuthority()) ServerTeleportTo(Loc, YawDeg);
	DoRespawn(Loc, YawDeg);
}

void AMRRideVehicle::ServerTeleportTo_Implementation(FVector Location, float YawDegrees)
{
	bServerAcceptNextTeleport = true;
	SafeLocation = Location;
	SafeYaw = YawDegrees;
	SetActorLocationAndRotation(Location, FRotator(0.f, YawDegrees, 0.f));
	Snapshots.Reset();
}

void AMRRideVehicle::ServerRequestRespawn_Implementation()
{
	bServerAcceptNextTeleport = true;
	ClientTeleport(SafeLocation, SafeYaw, true);
	SetActorLocationAndRotation(SafeLocation, FRotator(0.f, SafeYaw, 0.f));
	Snapshots.Reset();
}

void AMRRideVehicle::ClientTeleport_Implementation(FVector Location, float YawDegrees, bool bResetMotion)
{
	if (bResetMotion)
	{
		DoRespawn(Location, YawDegrees);
	}
	else
	{
		SetActorLocation(Location, false, nullptr, ETeleportType::TeleportPhysics);
	}
}

void AMRRideVehicle::ServerReportTrick_Implementation(uint8 TrickType, int32 Points, float Distance, float Duration)
{
	if (AMRGameMode* GM = GetWorld()->GetAuthGameMode<AMRGameMode>())
	{
		GM->ScoreTrick(GetPlayerState<AMRPlayerState>(), TrickType, Points, Distance, Duration);
	}
}

// ---------------------------------------------------------------------------
// Networking
// ---------------------------------------------------------------------------

FMRNetRideState AMRRideVehicle::PackState() const
{
	FMRNetRideState S;
	// Playback is local. Keep the live rider at the point where replay started.
	S.Location = bReplayPlaying ? ReplayReturnTransform.GetLocation() : GetActorLocation();
	S.SetYawDegrees(bReplayPlaying ? ReplayReturnTransform.Rotator().Yaw : GetActorRotation().Yaw);
	S.GroundPitch = FMRNetRideState::PackAngle(Sim.GroundPitch, 5000.f);
	S.Pitch = FMRNetRideState::PackAngle(Sim.Pitch, 5000.f);
	S.Lean = FMRNetRideState::PackAngle(Sim.Lean, 5000.f);
	S.AirYaw = FMRNetRideState::PackAngle(FMath::UnwindRadians(Sim.AirYaw), 2000.f);
	S.Speed = bReplayPlaying ? 0 : static_cast<int16>(FMath::Clamp(FMath::RoundToInt(Sim.Speed * 100.f), -32767, 32767));
	S.VerticalSpeed = bReplayPlaying ? 0 : static_cast<int16>(FMath::Clamp(FMath::RoundToInt(Sim.VerticalSpeed * 100.f), -32767, 32767));
	S.Steer = static_cast<int8>(FMath::Clamp(FMath::RoundToInt(Sim.Steer * 100.f), -127, 127));
	auto PackComp = [](float C, float Travel) { return static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(C / (Travel * 1.5f) * 255.f), 0, 255)); };
	S.CompFront = PackComp(Sim.CompressionFront, Params.Front.Travel);
	S.CompRear = PackComp(Sim.CompressionRear, Params.Rear.Travel);
	S.RpmDiv64 = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(Sim.EngineRpm / 64.f), 0, 255));
	S.Flags = static_cast<uint8>((Sim.bAirborne ? EMRNetFlags::Airborne : 0) | (Sim.bCrashed ? EMRNetFlags::Crashed : 0)
		| (Sim.bFrontGrounded ? EMRNetFlags::FrontGrounded : 0) | (Sim.bRearGrounded ? EMRNetFlags::RearGrounded : 0)
		| (Input.bStand ? EMRNetFlags::Standing : 0) | (Sim.bBurnout ? EMRNetFlags::Burnout : 0)
		| (Sim.bRearSliding ? EMRNetFlags::Sliding : 0) | (bOnRoughGround ? EMRNetFlags::OffRoad : 0));
	S.Timestamp = GetWorld()->GetTimeSeconds();
	return S;
}

bool AMRRideVehicle::ValidateClientState(const FMRNetRideState& S)
{
	const FVector Loc = S.Location;
	if (bServerAcceptNextTeleport || ServerCheck.LastTime < 0.f)
	{
		bServerAcceptNextTeleport = false;
		ServerCheck.LastLocation = Loc;
		ServerCheck.LastTime = S.Timestamp;
		return true;
	}
	const float Dt = S.Timestamp - ServerCheck.LastTime;
	if (Dt <= 0.f) return false; // stale / out of order (unreliable RPCs can reorder)

	const float MaxSpeedCm = (Params.TopSpeed * 1.25f + 10.f) * 100.f;
	const float Horizontal = FVector::Dist2D(Loc, ServerCheck.LastLocation);
	const float Vertical = FMath::Abs(Loc.Z - ServerCheck.LastLocation.Z);
	const float Allowed = MaxSpeedCm * FMath::Min(Dt, 1.f) * 1.5f + 300.f;
	if (Horizontal > Allowed || Vertical > 4000.f * FMath::Min(Dt, 1.f) + 300.f || FMath::Abs(S.Speed) > MaxSpeedCm)
	{
		ServerCheck.Rejections++;
		UE_LOG(LogManchesterRide, Warning, TEXT("Rejected ride state from %s (moved %.0f cm in %.3f s, allowed %.0f)"),
			*GetNameSafe(GetPlayerState()), Horizontal, Dt, Allowed);
		ClientTeleport(ServerCheck.LastLocation, S.GetYawDegrees(), false);
		return false;
	}
	ServerCheck.LastLocation = Loc;
	ServerCheck.LastTime = S.Timestamp;
	return true;
}

void AMRRideVehicle::ServerSubmitState_Implementation(const FMRNetRideState& State)
{
	if (!ValidateClientState(State)) return;
	ReplicatedState = State;
	PushSnapshot(State);
	if ((State.Flags & (EMRNetFlags::FrontGrounded | EMRNetFlags::RearGrounded)) && !(State.Flags & EMRNetFlags::Crashed)
		&& FMath::Abs(FMRNetRideState::UnpackAngle(State.GroundPitch, 5000.f)) < 0.3f)
	{
		SafeLocation = FVector(State.Location) + FVector(0, 0, 30.f);
		SafeYaw = State.GetYawDegrees();
	}
}

void AMRRideVehicle::OnRep_ReplicatedState()
{
	PushSnapshot(ReplicatedState);
}

void AMRRideVehicle::PushSnapshot(const FMRNetRideState& S)
{
	const float Now = GetWorld()->GetTimeSeconds();
	// Clock offset estimate: the minimum observed (receive - send) is the least-delayed packet.
	const float Offset = Now - S.Timestamp;
	if (!bHaveClockOffset || Offset < ClockOffset)
	{
		ClockOffset = Offset;
		bHaveClockOffset = true;
	}
	else
	{
		ClockOffset += (Offset - ClockOffset) * 0.002f; // slow drift correction
	}
	if (Snapshots.Num() > 0 && S.Timestamp <= Snapshots.Last().State.Timestamp) return; // reordered
	FSnapshot Snap;
	Snap.State = S;
	Snap.RecvTime = Now;
	Snapshots.Add(Snap);
	if (Snapshots.Num() > 32) Snapshots.RemoveAt(0, Snapshots.Num() - 32);
	LatestRemote = S;
}

void AMRRideVehicle::ApplyNetState(const FMRNetRideState& S, bool bSnapTransform)
{
	if (bSnapTransform)
	{
		SetActorLocationAndRotation(S.Location, FRotator(FMath::RadiansToDegrees(FMRNetRideState::UnpackAngle(S.GroundPitch, 5000.f)), S.GetYawDegrees(), 0.f));
	}
	DisplayPitch = FMRNetRideState::UnpackAngle(S.Pitch, 5000.f);
	DisplayLean = FMRNetRideState::UnpackAngle(S.Lean, 5000.f);
	DisplaySteer = S.Steer / 100.f;
	DisplayAirYaw = FMRNetRideState::UnpackAngle(S.AirYaw, 2000.f);
	DisplayCompF = S.CompFront / 255.f * Params.Front.Travel * 1.5f;
	DisplayCompR = S.CompRear / 255.f * Params.Rear.Travel * 1.5f;
}

void AMRRideVehicle::InterpolateRemote(float DeltaSeconds)
{
	if (Snapshots.Num() == 0) return;
	const float Delay = GetDefault<UMRNetworkSettings>()->InterpolationDelay;
	const float RenderTime = GetWorld()->GetTimeSeconds() - ClockOffset - Delay; // in sender's clock

	// Drop snapshots that are fully in the past (keep one before RenderTime)
	while (Snapshots.Num() > 2 && Snapshots[1].State.Timestamp <= RenderTime)
	{
		Snapshots.RemoveAt(0);
	}

	const FMRNetRideState& A = Snapshots[0].State;
	if (Snapshots.Num() >= 2 && RenderTime <= Snapshots[1].State.Timestamp && RenderTime >= A.Timestamp)
	{
		const FMRNetRideState& B = Snapshots[1].State;
		const float Span = FMath::Max(B.Timestamp - A.Timestamp, KINDA_SMALL_NUMBER);
		const float Alpha = FMath::Clamp((RenderTime - A.Timestamp) / Span, 0.f, 1.f);
		const FVector Loc = FMath::Lerp(FVector(A.Location), FVector(B.Location), Alpha);
		const FQuat QA = FRotator(FMath::RadiansToDegrees(FMRNetRideState::UnpackAngle(A.GroundPitch, 5000.f)), A.GetYawDegrees(), 0.f).Quaternion();
		const FQuat QB = FRotator(FMath::RadiansToDegrees(FMRNetRideState::UnpackAngle(B.GroundPitch, 5000.f)), B.GetYawDegrees(), 0.f).Quaternion();
		SetActorLocationAndRotation(Loc, FQuat::Slerp(QA, QB, Alpha));
		ApplyNetState(Alpha < 0.5f ? A : B, false);
		DisplayPitch = FMath::Lerp(FMRNetRideState::UnpackAngle(A.Pitch, 5000.f), FMRNetRideState::UnpackAngle(B.Pitch, 5000.f), Alpha);
		DisplayLean = FMath::Lerp(FMRNetRideState::UnpackAngle(A.Lean, 5000.f), FMRNetRideState::UnpackAngle(B.Lean, 5000.f), Alpha);
	}
	else
	{
		// Starved (packet loss or the first packet): extrapolate briefly along the last heading.
		const FMRNetRideState& L = Snapshots.Last().State;
		const float Ahead = FMath::Clamp(RenderTime - L.Timestamp, 0.f, 0.25f);
		const FRotator Rot(FMath::RadiansToDegrees(FMRNetRideState::UnpackAngle(L.GroundPitch, 5000.f)), L.GetYawDegrees(), 0.f);
		const FVector Vel = Rot.Vector() * L.Speed + FVector(0, 0, L.VerticalSpeed);
		const FVector Target = FVector(L.Location) + Vel * Ahead;
		const float Blend = FMath::Clamp(DeltaSeconds * 15.f, 0.f, 1.f);
		SetActorLocationAndRotation(FMath::Lerp(GetActorLocation(), Target, Blend), FQuat::Slerp(GetActorQuat(), Rot.Quaternion(), Blend));
		ApplyNetState(L, false);
	}
}

// ---------------------------------------------------------------------------
// Presentation
// ---------------------------------------------------------------------------

void AMRRideVehicle::UpdateVisualPose(float DeltaSeconds)
{
	const float L = Params.Wheelbase * 100.f;
	const float P = DisplayPitch;
	FVector CR;
	if (P >= 0.f) CR = FVector::ZeroVector;
	else CR = FVector(L - L * FMath::Cos(P), 0.f, -L * FMath::Sin(P));

	// SpinPivot sits on the ground under the box centre (contact frame x = L/2).
	const float Turn = 360.f * FMath::SmoothStep(.16f, .91f, StuntClock);
	const float Orbit = DisplayStunt==20 ? Turn : 0.f;
	SpinPivot->SetRelativeRotation(FRotator(0.f, Orbit + FMath::RadiansToDegrees(DisplayAirYaw), 0.f));
	UpdatePanelDamage();
	BodyPivot->SetRelativeScale3D(bWallCrush && Sim.bCrashed && bRagdoll ? FVector(0.72,1.12,0.8) : FVector::OneVector);
	const FQuat Whip=FRotator(0,DisplayStunt==18 ? Turn : 0.f,0).Quaternion();
	BodyPivot->SetRelativeLocation(CR - FVector(ContactToCenterFwdCm, 0.f, 0.f) + RigBars-Whip.RotateVector(RigBars));
	BodyPivot->SetRelativeRotation(FRotator(FMath::RadiansToDegrees(P), 0.f, FMath::RadiansToDegrees(DisplayLean + FootDownLean + (DisplayStunt==19 ? .88f*StuntBlend : 0.f))).Quaternion()*Whip); // + leaning onto a foot when stopped

	if (SteerPivot) SteerPivot->SetRelativeRotation(FRotator(0.f, FMath::RadiansToDegrees(DisplaySteer) + (DisplayStunt==17 ? Turn : 0.f), LocalRide.Fx*LocalRide.Parts.Front*LocalRide.Alignment*7.f));

	const float Speed = GetSpeedMps();
	const bool Burning = IsRemoteProxy() ? (LatestRemote.Flags & EMRNetFlags::Burnout) != 0 : Sim.bBurnout;
	UpdateDamageEffects(DeltaSeconds);
	if (Burning) BurnSpin = FMath::Fmod(BurnSpin - 1950.f * DeltaSeconds, 360.f);
	MarkDelay -= DeltaSeconds;
	if (Burning && MarkDelay <= 0 && CubeMesh && BaseMaterial)
	{
		MarkDelay = 0.09f;
		const FVector RearPos = SpinPivot->GetComponentLocation() - GetActorForwardVector()*ContactToCenterFwdCm;
		FHitResult RoadHit;
		if (GetWorld()->LineTraceSingleByChannel(RoadHit, RearPos+FVector(0,0,25), RearPos-FVector(0,0,30), ECC_Visibility, FCollisionQueryParams(SCENE_QUERY_STAT(TyrePrint),false,this)) && RoadHit.ImpactNormal.Z > 0.75)
		{
			auto* Print = AddPart(SpinPivot,CubeMesh,FVector::ZeroVector,FRotator::ZeroRotator,FVector(34,10,0.25),FLinearColor(0.014,0.012,0.012),-1);
			Print->DetachFromComponent(FDetachmentTransformRules::KeepWorldTransform);
			Print->SetWorldLocationAndRotation(RoadHit.ImpactPoint+RoadHit.ImpactNormal*0.45,FRotationMatrix::MakeFromZX(RoadHit.ImpactNormal,GetActorForwardVector()).Rotator());
			Print->SetCastShadow(false);
			FTimerHandle Expiry;
			GetWorld()->GetTimerManager().SetTimer(Expiry, FTimerDelegate::CreateWeakLambda(Print,[Print](){Print->DestroyComponent();}),12.f,false);
		}
	}
	if (DashText)
	{
		FString Readout = Burning ? FString(TEXT("BURNOUT")) : FString::Printf(TEXT("%d MPH"), FMath::RoundToInt(FMath::Abs(Speed)*2.237f));
		if (IsLocallyControlled() && MRPhone::Connected()) Readout += TEXT("\nBT PHONE");
		if (Readout != LastDashText)
		{
			LastDashText = Readout;
			DashText->SetText(FText::FromString(Readout));
		}
	}
	if (Sparks.Num())
	{
		const FVector Tip = BodyPivot->GetComponentTransform().TransformPosition(FVector(-0.38f*L,0,0.82f*L));
		const FVector Up = GetActorUpVector();
		FHitResult Hit;
		const bool bScraping = IsRemoteProxy()
			? (LatestRemote.Flags & (EMRNetFlags::RearGrounded | EMRNetFlags::Crashed | EMRNetFlags::Airborne)) == EMRNetFlags::RearGrounded
			: Sim.bRearGrounded && !Sim.bCrashed && !Sim.bAirborne;
		const bool Touch = bScraping && (IsRemoteProxy() ? P > 1.04f : Sim.bScraping) && Speed > 1.f &&
			GetWorld()->LineTraceSingleByChannel(Hit,Tip+Up*24,Tip-Up*16,ECC_Visibility,FCollisionQueryParams(SCENE_QUERY_STAT(MRScrape),false,this));
		#if !UE_BUILD_SHIPPING
		static int32 Sample=-1;
		if (FParse::Param(FCommandLine::Get(),TEXT("RideCheck")) && Sample!=int32(4*GetWorld()->GetTimeSeconds()))
		{
			Sample=int32(4*GetWorld()->GetTimeSeconds());
			UE_LOG(LogTemp,Display,TEXT("RideCheck %.2f x %.0f speed %.2f pitch %.2f air %d crash %d scrape %d spark %d marks %d"),GetWorld()->GetTimeSeconds(),GetActorLocation().X,Speed,P,Sim.bAirborne,Sim.bCrashed,Sim.bScraping,Touch,CrashMarks.Num());
		}
#endif
		for (int32 i=0; i<Sparks.Num(); ++i)
		{
			Sparks[i]->SetVisibility(Touch);
			if (!Touch) continue;
			const float Age = FMath::Frac(GetWorld()->GetTimeSeconds()*(5.f+i*0.21f)+i*0.37f);
			const FVector Trail = FVector::VectorPlaneProject(
				-GetActorForwardVector()*(30.f+4*i) + GetActorRightVector()*(i-4.5f)*5, Hit.ImpactNormal);
			const float Rise = 30.f + 9.f*(i%4);
			Sparks[i]->SetWorldLocationAndRotation(Hit.ImpactPoint+Trail*Age+Hit.ImpactNormal*(1+Rise*Age*(1-Age)),
				(Trail+Hit.ImpactNormal*Rise*(1-2*Age)).Rotation());
		}
	}
	WheelSpin = FMath::Fmod(WheelSpin - FMath::RadiansToDegrees(Speed / FMath::Max(0.1f, Params.WheelRadiusRear)) * DeltaSeconds, 360.f);
	if (RearWheel)
	{
		RearWheel->SetRelativeLocation(FVector(0.f, 0.f, (Params.WheelRadiusRear + DisplayCompR) * 100.f));
		RearWheel->SetRelativeRotation(FRotator(WheelSpin + BurnSpin, 0.f, LocalRide.Fx*LocalRide.Parts.Rear*1.8f*FMath::Sin(FMath::DegreesToRadians(WheelSpin+BurnSpin))));
	}
	if (FrontWheel)
	{
		FrontWheel->SetRelativeLocation(FVector(0.f, 0.f, (Params.WheelRadiusFront + DisplayCompF) * 100.f + LocalRide.Fx*LocalRide.Parts.Front*2.f));
		FrontWheel->SetRelativeRotation(FRotator(WheelSpin, 0.f, LocalRide.Fx*LocalRide.Parts.Front*3.f*FMath::Sin(FMath::DegreesToRadians(WheelSpin))));
	}
	if (FrontLowers) FrontLowers->SetRelativeLocation(FVector(0.f, 0.f, (Params.WheelRadiusFront + DisplayCompF) * 100.f + LocalRide.Fx*LocalRide.Parts.Front*2.f));
	if (SwingPivotComp && !SwingRest.IsNearlyZero())
	{
		// Pitch the swingarm so its end follows the rear axle through the suspension travel.
		const FVector Now = SwingRest + FVector(0.f, 0.f, DisplayCompR * 100.f);
		const float Ang = FMath::Atan2(Now.Z, Now.X) - FMath::Atan2(SwingRest.Z, SwingRest.X);
		SwingPivotComp->SetRelativeRotation(FRotator(FMath::RadiansToDegrees(Ang), 0.f, 0.f));
	}
	UpdateRiderPose(DeltaSeconds);
}

void AMRRideVehicle::AddLookInput(FVector2D Delta)
{
	if (Delta.IsNearlyZero()) return;
	LookOffset.Yaw = FRotator::NormalizeAxis(LookOffset.Yaw + Delta.X * CameraSensitivity);
	LookOffset.Pitch = FMath::Clamp(LookOffset.Pitch + Delta.Y * CameraSensitivity, -60.f, 40.f);
	LookIdleTime = 0.f;
}

void AMRRideVehicle::CycleCameraMode()
{
	SetCameraMode(CameraMode == EMRCameraMode::ThirdPerson ? EMRCameraMode::FirstPerson : EMRCameraMode::ThirdPerson);
}

void AMRRideVehicle::SetCameraMode(EMRCameraMode Mode)
{
	CameraMode = Mode;
	const bool bFirst = Mode == EMRCameraMode::FirstPerson;
	FirstPersonCamera->SetActive(bFirst);
	ThirdPersonCamera->SetActive(!bFirst);
	LookOffset = FRotator::ZeroRotator;
	if (Mode != EMRCameraMode::GaragePreview) SetPreview(0);
}

void AMRRideVehicle::SetPreview(int32 Style)
{
	if (Style != PreviewStyle) PreviewTurn = FRotator::ZeroRotator;
	PreviewStyle = Style;
	const bool bHideRider = Style == 1 && !bOnFoot;
	for (USceneComponent* Seg : RiderSegs) if (Seg) Seg->SetHiddenInGame(bHideRider, true);
}

void AMRRideVehicle::UpdateCamera(float DeltaSeconds)
{
	const float Speed = FMath::Abs(GetSpeedMps());
	LookIdleTime += DeltaSeconds;
	const bool FollowFall = bRagdoll && Rig.IsActive() && CameraMode != EMRCameraMode::GaragePreview;
	const bool First = !FollowFall && CameraMode == EMRCameraMode::FirstPerson;
	if (FirstPersonCamera->IsActive()!=First) FirstPersonCamera->SetActive(First);
	if (ThirdPersonCamera->IsActive()==First) ThirdPersonCamera->SetActive(!First);
	if (FollowFall)
	{
		const FVector Centre = Rig.Bodies[0]->GetComponentLocation();
		CameraBoom->SetWorldLocation(Centre + FVector(0,0,65));
		CameraBoom->SetRelativeRotation(FRotator(-16, LookOffset.Yaw, 0));
		CameraBoom->SocketOffset = FVector::ZeroVector;
		CameraBoom->TargetArmLength = 425.f;
		ThirdPersonCamera->SetRelativeRotation(FRotator::ZeroRotator);
		ThirdPersonCamera->SetFieldOfView(FMath::FInterpTo(ThirdPersonCamera->FieldOfView,78.f,DeltaSeconds,4.f));
#if !UE_BUILD_SHIPPING
		if (Ragdoll.Time >= 1.5f && Ragdoll.Time-DeltaSeconds < 1.5f)
			UE_LOG(LogTemp,Display,TEXT("Fall check: torso separation %.0f cm, camera pivot distance %.0f cm"),FVector::Dist(GetActorLocation(),Centre),FVector::Dist(CameraBoom->GetComponentLocation(),Centre));
#endif
		return;
	}
	CameraBoom->SetRelativeLocation(FVector(0,0,130.f-ContactToCenterUpCm));
	if (PulseBlend == 0.f && LookIdleTime > 2.f && CameraMode != EMRCameraMode::GaragePreview)
	{
		LookOffset = FMath::RInterpTo(LookOffset, FRotator::ZeroRotator, DeltaSeconds, 2.5f); // recentre behind the rider
	}

	// -Showcase=<yaw> (automated screenshots): a fixed garage-style view of the local vehicle.
	static const bool bShowcase = FParse::Value(FCommandLine::Get(), TEXT("Showcase="), ShowcaseYaw);
	if (bShowcase && IsLocallyControlled())
	{
		CameraBoom->SetRelativeLocation(FVector(0.f, 0.f, -ContactToCenterUpCm + 75.f));
		CameraBoom->SetRelativeRotation(FRotator(-6.f, ShowcaseYaw, 0.f));
		CameraBoom->TargetArmLength = IsMotorised(Params.Category) ? 560.f : (Params.Category == MRSim::EVehicleCategory::EScooter ? 360.f : 430.f);
		ThirdPersonCamera->SetFieldOfView(60.f);
		ThirdPersonCamera->SetRelativeRotation(FRotator::ZeroRotator);
		static const bool bClose = FParse::Param(FCommandLine::Get(), TEXT("ShowcaseClose")); // rider close-up (materials)
		if (bClose)
		{
			CameraBoom->SetRelativeLocation(FVector(0.f, 0.f, -ContactToCenterUpCm + RiderDims.Height * 0.75f));
			CameraBoom->TargetArmLength = 150.f;
		}
		return;
	}
	if (CameraMode == EMRCameraMode::GaragePreview)
	{
		static const float Yaws[] = { 128.f, 112.f, 152.f, 52.f, -126.f };
		const bool bMotor = IsMotorised(Params.Category);
		const bool bClose = PreviewStyle == 2;
		const float Height = bClose ? RiderDims.Height * (bOnFoot ? .82f : .72f) : PreviewStyle == 1 ? 58.f : 84.f;
		const float Arm = bClose ? 235.f : bMotor ? (PreviewStyle == 1 ? 480.f : 540.f) : (PreviewStyle == 1 ? 400.f : 470.f);
		// The designs are 16:9 with a 45 degree view. Wider screens see more at the sides, not a closer bike.
		FVector2D View(16, 9);
		if (GEngine && GEngine->GameViewport) GEngine->GameViewport->GetViewportSize(View);
		const float HalfWidth = FMath::Tan(FMath::DegreesToRadians(22.5f)) * FMath::Max(1.f, float(View.X / FMath::Max(1., View.Y)) / (16.f / 9.f));
		CameraBoom->SetRelativeLocation(FVector(0.f, 0.f, Height - ContactToCenterUpCm));
		CameraBoom->SetRelativeRotation(FRotator(-7.f, Yaws[FMath::Clamp(PreviewStyle, 0, 4)], 0.f) + PreviewTurn);
		CameraBoom->TargetArmLength = Arm;
		CameraBoom->SocketOffset = FVector(0.f, -.37f * Arm * HalfWidth, 0.f); // the bike sits at 69% of the width, clear of the menu
		CameraBoom->CameraRotationLagSpeed = 9.f;
		ThirdPersonCamera->SetRelativeRotation(FRotator::ZeroRotator);
		ThirdPersonCamera->SetFieldOfView(FMath::RadiansToDegrees(2.f * FMath::Atan(HalfWidth)));
		return;
	}

	CameraBoom->TargetArmLength = (IsMotorised(Params.Category) ? 460.f : 360.f) - 80.f * PulseBlend;
	CameraBoom->SocketOffset = FVector(0, 72.f, 22.f) * PulseBlend;
	CameraBoom->CameraRotationLagSpeed = 7.f + 22.f * PulseBlend;
	// Look down a little more at low speed, flatter at speed; slight horizon roll with lean.
	const float BasePitch = FMath::Lerp(-14.f, -8.f, FMath::Clamp(Speed / 25.f, 0.f, 1.f));
	CameraBoom->SetRelativeRotation(FRotator(FMath::Lerp(BasePitch, -3.f, PulseBlend) + LookOffset.Pitch, LookOffset.Yaw, 0.f));
	ThirdPersonCamera->SetRelativeRotation(FRotator(0.f, 0.f, FMath::RadiansToDegrees(DisplayLean) * 0.15f));
	ThirdPersonCamera->SetFieldOfView(FMath::FInterpTo(ThirdPersonCamera->FieldOfView, FMath::Lerp(82.f + LocalRide.FovOffset + FMath::Clamp(Speed * 0.6f, 0.f, 18.f), 68.f, PulseBlend), DeltaSeconds, 3.f));
	// First person: keep some lean but reduce it so the horizon is comfortable.
	FirstPersonCamera->SetRelativeRotation(FRotator(LookOffset.Pitch, LookOffset.Yaw, -FMath::RadiansToDegrees(DisplayLean) * 0.4f));
}

void AMRRideVehicle::SetGhost(bool bOn)
{
	if (bGhost == bOn) return;
	if (bOn) GhostFrom = GetActorTransform();
	bGhost = bOn;
	SetActorHiddenInGame(bOn);
	SetActorEnableCollision(!bOn);
	ClearPulse();
	Sim.Speed = 0.f;
	ReplayFrames.Reset();
	ReplayHead = 0;
	bReplayHasPrevious = false;
	if (!bOn) TeleportRider(FVector2D(GhostFrom.GetLocation()), GhostFrom.Rotator().Yaw);
}

void AMRRideVehicle::FollowGhost(const FVector& At, float YawDeg)
{
	if (bGhost) SetActorLocationAndRotation(At, FRotator(0.f, YawDeg, 0.f), false, nullptr, ETeleportType::TeleportPhysics);
}

void AMRRideVehicle::UpdateAudio()
{
	if (bGhost)
	{
		Audio->SetDriveState(0.f, 0.f, 0.f, 0.f);
		Audio->SetTyreState(0.f, 0.f, false);
		return;
	}
	const bool bRemote = IsRemoteProxy();
	const float Rpm = bRemote ? LatestRemote.RpmDiv64 * 64.f : Sim.EngineRpm;
	const float Speed = FMath::Abs(GetSpeedMps());
	const float Throttle = bRemote ? 0.5f : Input.Throttle;
	const float Power = bRemote ? Speed * 40.f : Sim.MotorPowerW;
	Audio->SetDriveState(Rpm, Throttle, Power, Speed);
	const bool bSliding = bRemote ? (LatestRemote.Flags & EMRNetFlags::Sliding) != 0 : Sim.bRearSliding;
	const bool bGrounded = bRemote ? (LatestRemote.Flags & EMRNetFlags::Airborne) == 0 : !Sim.bAirborne;
	Audio->SetTyreState(Params.Tyre == MRSim::ETyre::Motocross ? 0.6f : 0.2f, bSliding ? 1.f : 0.f, bGrounded);
}

void AMRRideVehicle::UpdateForceFeedback(float DeltaSeconds)
{
	FeedbackCooldown -= DeltaSeconds;
	APlayerController* PC = Cast<APlayerController>(GetController());
	if (!PC) return;
	if (LastLandingImpact > 1.f && FeedbackCooldown <= 0.f)
	{
		PC->PlayDynamicForceFeedback(FMath::Clamp(LastLandingImpact / 8.f, 0.15f, 1.f), 0.2f, true, true, true, true);
		FeedbackCooldown = 0.15f;
	}
	LastLandingImpact = 0.f;
	if (Sim.bRearSliding && FeedbackCooldown <= 0.f)
	{
		PC->PlayDynamicForceFeedback(0.25f, 0.08f, false, true, false, true);
		FeedbackCooldown = 0.08f;
	}
}
