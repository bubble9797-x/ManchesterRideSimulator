#pragma once

#include "CoreMinimal.h"
#include "Sim/RideCondition.h"
#include "Vehicles/MRPanelDamage.h"
#include "GameFramework/Pawn.h"
#include "Core/MRRiderLook.h"
#include "Vehicles/MRRiderBuilder.h"
#include "Net/MRNetTypes.h"
#include "RideSim.h"
#include "TrickTracker.h"
#include "Vehicles/MRBodyRig.h"
#include "MRRideVehicle.generated.h"

enum class EMRVisMat : uint8;
class UBoxComponent;
class UCapsuleComponent;
class UPhysicsConstraintComponent;
class USpringArmComponent;
class UCameraComponent;
class UStaticMeshComponent;
class UMaterialInstanceDynamic;
class UMRRideAudioComponent;
class AMRGeoWorld;
class UProceduralMeshComponent;
struct FMRPartMesh;

UENUM(BlueprintType)
enum class EMRCameraMode : uint8
{
	ThirdPerson,
	FirstPerson,
	GaragePreview,
};

/** A trick reported to the HUD (and to the server for scoring). */
USTRUCT(BlueprintType)
struct FMRTrickPopup
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) FString Label;
	UPROPERTY(BlueprintReadOnly) int32 Points = 0;
	UPROPERTY(BlueprintReadOnly) float TimeShown = 0.f;
};

/**
 * One rideable two-wheeler (every vehicle category uses this class; behaviour comes
 * from MRSim::FVehicleParams in the catalogue, not from duplicated classes).
 *
 * Frames: the actor origin is the centre of the collision box. The "contact frame"
 * origin is the rear tyre contact at full suspension extension, ContactToCenter below
 * and behind it. Actor rotation = (GroundPitch, Yaw, 0); wheelie pitch and lean are
 * applied only to the visual BodyPivot so collision stays stable.
 *
 * Networking (see docs/ARCHITECTURE.md):
 *  - The owning client simulates its own vehicle (no input latency, no rubber-banding)
 *    and sends compact state to the server at ~30 Hz (unreliable).
 *  - The server validates (speed / teleport limits), corrects if needed, and replicates
 *    the state to everyone else (COND_SkipOwner).
 *  - Remote vehicles are rendered from a jitter buffer with clock-offset estimation,
 *    interpolated ~120 ms in the past and briefly extrapolated on packet loss.
 */
UCLASS()
class MANCHESTERRIDE_API AMRRideVehicle : public APawn
{
	GENERATED_BODY()

public:
	AMRRideVehicle();

	virtual void Tick(float DeltaSeconds) override;
	virtual void BeginPlay() override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void PossessedBy(AController* NewController) override;

	// ---- Configuration (server sets before FinishSpawning; replicated) ----
	UFUNCTION(BlueprintCallable, Category = "Vehicle")
	void InitVehicle(FName InVehicleId, FLinearColor InPaint, FLinearColor InJacket, FLinearColor InHelmet);
	/** Workshop parts, as MRSim::FTune::Code(). The rider sets it; the host copies it to everyone. */
	void SetTune(int32 Code);
	int32 GetTune() const { return TuneCode; }
	UFUNCTION(Server, Reliable) void ServerSetTune(int32 Code);
	/** Character editor look; rebuilds the rider (server sets it, replicates to all). */
	void SetRiderLook(const FMRRiderLook& InLook);
	const FMRRiderLook& GetRiderLook() const { return RiderLook; }
	/** Set paint/jacket/helmet colours without respawning (garage + character editor preview; server: authoritative). */
	void PreviewColours(const FLinearColor& Paint, const FLinearColor& Jacket, const FLinearColor& Helmet) { PaintColor = Paint; BikeFrameColor = Paint; JacketColor = Jacket; HelmetColor = Helmet; UpdateMaterials(); }
	void PreviewBikeColours(const FLinearColor& Frame, const FLinearColor& Rim, const FLinearColor& Plastic) { PaintColor = Frame; BikeFrameColor = Frame; BikeRimColor = Rim; BikePlasticColor = Plastic; UpdateMaterials(); }
	FLinearColor GetPaintColor() const { return PaintColor; }

	UFUNCTION(BlueprintPure, Category = "Vehicle") FName GetVehicleId() const { return VehicleId; }
	UFUNCTION(BlueprintPure, Category = "Vehicle") FLinearColor GetPaint() const { return PaintColor; }

	// ---- Input (called by the owning player controller every frame) ----
	void SetRiderInput(const MRSim::FRiderInput& In) { Input = In; }
	void SetAssistSettings(const MRSim::FAssistSettings& In) { Assist = In; }
	const MRSim::FAssistSettings& GetAssistSettings() const { return Assist; }
	void RequestGearChange(int32 Direction) { PendingGear += Direction; }

	UFUNCTION(BlueprintCallable, Category = "Camera") void CycleCameraMode();
	void SetCameraMode(EMRCameraMode Mode);
	/** Menu camera: 0 home, 1 bike without the rider, 2 rider close-up, 3 from behind, 4 the other side. */
	void SetPreview(int32 Style);
	void TurnPreview(float Yaw, float Pitch) { PreviewTurn = FRotator(FMath::Clamp(PreviewTurn.Pitch + Pitch, -30.f, 6.f), FRotator::NormalizeAxis(PreviewTurn.Yaw + Yaw), 0.f); }
	virtual void CalcCamera(float DeltaTime,FMinimalViewInfo& OutResult) override;
	void BeginHandsetView();
	void EndHandsetView();
	bool HasHandsetMesh() const;
	EMRCameraMode GetCameraMode() const { return CameraMode; }
	void AddLookInput(FVector2D Delta);
	void ToggleReplay();
	MRSim::FLocalRide LocalRide;
#if WITH_DEV_AUTOMATION_TESTS
	bool CheckPanelRepair();
#endif
	MRSim::FRideImpact TakeImpact()
	{
		const auto Result=PendingImpact;
		PendingImpact={};
		return Result;
	}
	/** Local rider only. Station 0 is off, volume 0 pauses. */
	void SetRadio(int32 Station,int32 Track,float Volume,bool bFromBike,bool bHelmet);
	void RadioChime();
	int32 RadioAdvances() const;
	const MRSim::FRiderInput& GetRiderInput() const { return Input; }
	void ClearPulse();
	void FocusPulse(FRotator View, bool bLaunch);
	/** Which Drive By gun is in the hand (MRDrive::ToolCount is the NPC gun) and the parts on it. */
	void SetBlaster(int32 Tool, int32 Code) { BlasterTool = FMath::Clamp(Tool, 0, 6); BlasterCode = Code & 63; }
	FVector GetMuzzle() const { return BlasterMuzzle; }
	/** Stands the bike with its back wheel at Foot (on a floor or the ground), ready to ride. */
	void PlaceAt(const FTransform& Foot);
	static class UMaterialInstanceDynamic* MakeBikeMaterial(UObject* Outer, class UMaterialInterface* Base, EMRVisMat Kind,
		const FLinearColor& Frame, const FLinearColor& Rim, const FLinearColor& Plastic, FName Id);
	/** Unseen and untouchable while the player is somebody else (Heroes & Villains). */
	void SetGhost(bool bOn);
	void FollowGhost(const FVector& At, float YawDeg);
	bool IsGhost() const { return bGhost; }
	bool IsFocusingPulse() const { return PulseHold > 0.f; }
private:
	UPROPERTY(Transient) TObjectPtr<UProceduralMeshComponent> Blaster;
	int32 BlasterTool = 0, BlasterCode = 0, BlasterKey = -1;
	float BlasterLength = 30.f;
	FVector BlasterMuzzle = FVector::ZeroVector;
	void BuildBlaster();
	bool bGhost = false;
	FTransform GhostFrom;
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> PulseTrail;
	FRotator PulseView = FRotator::ZeroRotator, PulseFollow = FRotator::ZeroRotator;
	float PulseHold = 0, PulseBlend = 0, PulseFlash = 0;
public:
	bool IsReplayPlaying() const { return bReplayPlaying; }
	void SetCameraSensitivity(float In) { CameraSensitivity = In; }

	UFUNCTION(BlueprintCallable, Category = "Vehicle") void RequestRespawn();
	/** Toggles low-speed on-foot mode; G by default. */
	void ToggleOnFoot();
	void SelfDestruct();
	/** Thrown off by another rider's shot. Gets up like after any other crash. */
	void KnockOff();
	bool IsBlown() const { return bBlown; }
#if WITH_DEV_AUTOMATION_TESTS
	const FMRBodyRig& GetRig() const { return Rig; }
	int32 GetWreckPieces() const { return WreckPieces; }
#endif
	/** Why the rider cannot get on or off now. Empty: they can. */
	FString FootProblem() const;
	/** The bike left standing while the rider walks. */
	bool HasParkedBike() const { return ParkedParts.Num() > 0; }
	FVector GetParkedLocation() const { return ParkedAt.GetLocation(); }
#if WITH_DEV_AUTOMATION_TESTS
	bool CheckWalking();
	int32 WalkShow = 0; // pictures: 1 walk, 2 sprint, 3 sprint and jump
#endif
	bool IsOnFoot() const { return bOnFoot; }
	/** Puts the rider on the ground at Where (Unreal cm), facing YawDeg, stopped. Used by the map's teleport-to-waypoint. */
	void TeleportRider(const FVector2D& Where, float YawDeg);
#if WITH_EDITOR
	/** Tests: sets off at this speed, and how far each wheel as drawn hangs above what is under it (cm). */
	void TestRoll(float SpeedMps) { Sim.Speed = SpeedMps; }
	void TestWheelGaps(float& Rear, float& Front) const;
#endif

	// ---- Read-only state for HUD / audio ----
	void ApplyDriveDamage(uint8 Hits,bool Down);
	uint8 DriveHits=0;
	bool bKnockedOut=false;
	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> ImpactDots;
	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> HitStains;
	uint8 StuntId = 0;
	uint8 DisplayStunt = 0;
	float StuntBlend = 0, StuntClock = 0;
	const MRSim::FRideState& GetSimState() const { return Sim; }
	// The HUD follows the simulation clock, including slow motion and instant recovery.
	static constexpr float CrashRespawnDelay = 4.5f;
	float GetCrashElapsed() const { return CrashRespawnTimer; }
	const MRSim::FVehicleParams& GetParams() const { return Params; }
	const MRSim::FTrickTracker& GetTricks() const { return Tricks; }
	const TArray<FMRTrickPopup>& GetTrickPopups() const { return TrickPopups; }
	float GetSpeedMps() const;
	bool IsRemoteProxy() const;

	/** Lean/pitch/etc. currently displayed (local sim or interpolated network state). */
	float GetDisplayLean() const { return DisplayLean; }

	// ---- Dedicated server riders (UMRServerClient): puppets with no controller, fed states from the server ----
	FMRNetRideState GetNetState() const { return PackState(); }
	void ReceiveExternalState(const FMRNetRideState& S) { PushSnapshot(S); }
	void SetDisplayName(const FString& InName) { DisplayName = InName; }
	/** Name for tags and maps: the server account name for server riders, else the player state's name. */
	FString GetRiderDisplayName() const;

protected:
	// ---- Components ----
	UPROPERTY(VisibleAnywhere) TObjectPtr<UBoxComponent> Collision;
	UPROPERTY(VisibleAnywhere) TObjectPtr<USceneComponent> SpinPivot;  // ground point under box centre; air spins rotate here
	UPROPERTY(VisibleAnywhere) TObjectPtr<USceneComponent> BodyPivot;  // rear contact; wheelie pitch + lean

	UPROPERTY(VisibleAnywhere) TObjectPtr<USpringArmComponent> CameraBoom;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UCameraComponent> ThirdPersonCamera;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UCameraComponent> FirstPersonCamera;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UMRRideAudioComponent> Audio;
	UPROPERTY(Transient) TObjectPtr<class UMRRadioComponent> Radio;
	int32 HeardStrikes=-1;

	UPROPERTY(Transient) TObjectPtr<USceneComponent> FrontWheel; // hub (tyre + spoke children)
	UPROPERTY(Transient) TObjectPtr<USceneComponent> RearWheel;
	UPROPERTY(Transient) TObjectPtr<USceneComponent> SteerPivot;
	UPROPERTY(Transient) TObjectPtr<USceneComponent> FrontLowers;   // fork lowers / caliper / mudguard: follow the front axle
	UPROPERTY(Transient) TObjectPtr<USceneComponent> SwingPivotComp; // swingarm: pitches so its end tracks the rear axle
	UPROPERTY(Transient) TArray<TObjectPtr<UProceduralMeshComponent>> VehicleMeshes;
	TArray<FMRPanelSection> PanelSections;
	MRSim::FPartWear DisplayedWear;
	float DisplayedFx=0;
	void UpdatePanelDamage();
	void ThrowPart(const FTransform& Frame,const FBox& Bounds);
	int32 LooseParts() const;
	float ArmNurse[2]={};
	FVector RigBarPivot=FVector::ZeroVector;
	float WalkPace=0, WalkPhase=0; // on foot: m/s and step angle
	FVector RideBox=FVector(80,25,45); // collision to put back when remounting
	void WalkMove(float Dt, float Forward, float Turn, bool bSprint = false, bool bJump = false);
	MRSim::FFootJump FootJump;
	float FootFloor=0;      // ground height at take-off, cm
	bool bJumpHeld=false;
	FTransform ParkedAt;
	UPROPERTY(Transient) TArray<TObjectPtr<USceneComponent>> ParkedParts;
	void ParkBike();
	void ClearParkedBike();
	void ShowBike(bool bShow);
	UPROPERTY(Transient) TObjectPtr<UProceduralMeshComponent> DamageMist;
	float MistDelay=0;
	void UpdateDamageEffects(float Dt);
	UPROPERTY(Transient) TObjectPtr<class USpotLightComponent> Headlight; // on at night (vehicles that have a front light)
	UPROPERTY() TObjectPtr<UMaterialInterface> SurfaceMaterial;      // /Game/MR/Materials/M_MRSurface (Color/Metallic/Roughness/Emissive)
	UPROPERTY() TObjectPtr<UMaterialInterface> RiderMaterial;        // M_MRRider: fabric / leather / hair / helmet patterns (falls back to SurfaceMaterial)
	UPROPERTY() TObjectPtr<UMaterialInterface> SkinMaterial;         // M_MRSkin: subsurface skin with pores
	FVector SwingRest = FVector::ZeroVector; // pivot -> rear axle at zero compression (body space)
	float BarHalfWidth = 22.f;

	// Rider rig: one mesh per body segment, posed every frame (see MRRiderBuilder.h).
	UPROPERTY(Transient) TArray<TObjectPtr<USceneComponent>> RiderSegs;
	UPROPERTY(Transient) TObjectPtr<USceneComponent> CrankPivot;
	UPROPERTY(Transient) TObjectPtr<USceneComponent> PedalComps[2];
	FMRRiderDims RiderDims;
	FVector RigSeat = FVector::ZeroVector, RigBars = FVector::ZeroVector, RigFoot = FVector::ZeroVector, RigHead = FVector::ZeroVector, RigBB = FVector::ZeroVector;
	float RigCrankL = 17.f, RigPedalY = 13.f, RigFootHalf = 14.f, RigGearRatio = 2.6f;
	bool bRigStanding = false;
	bool bOnFoot = false;
	float CrankAngle = 0.f;      // rad; decreases as the rider pedals forwards
	float CrankSpeedPrev = 0.f, CrankAccel = 0.f;
	// Body movement (see UpdateRiderPose): weight shifts, foot down, standing, crash ragdoll.
	FMRRiderPose LastRiderPose;           // body space, last IK pose
	FMRRiderRagdoll Ragdoll;
	UPROPERTY(Transient) FMRBodyRig Rig;
	bool bBlown = false;     // blown up: no bike and no riding until the respawn
	int32 WreckPieces = 0;
	void BlowRiderApart(const FVector& From);
	void ThrowWreck(const FVector& From);
	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> CrashMarks;
	TSet<int32> MarkedParts;
	FVector CrashEye;
	void BeginCrashRig(const FMRRiderPose& Pose, FVector Velocity, FVector Spin);
	void ClearCrashRig();
	UFUNCTION() void CrashContact(UPrimitiveComponent* Part, AActor* Other, UPrimitiveComponent* OtherComp, FVector Impulse, const FHitResult& Hit);
	bool bRagdoll = false;
	float FootDownBlend = 0.f, StandBlend = 0.f, FootDownLean = 0.f;
	float BobPos = 0.f, BobVel = 0.f;      // rider vs bike vertical spring (cm), soaks up bumps and landings
	float VertVelSmooth = 0.f, VertAccel = 0.f, LongAccelSmooth = 0.f;
	FVector PrevActorLoc = FVector::ZeroVector, RiderVel = FVector::ZeroVector;
	bool bHavePrevLoc = false;
	bool bOnRoughGround = false;          // a wheel is on gravel / grass / mud / dirt / trail
	void UpdateRiderPose(float DeltaSeconds);
	void UpdateRagdoll(float DeltaSeconds);
	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> VisualParts;
	UPROPERTY(Transient) TArray<TObjectPtr<UMaterialInstanceDynamic>> PaintMaterials;
	UPROPERTY(Transient) TArray<TObjectPtr<UMaterialInstanceDynamic>> FrameMaterials;
	UPROPERTY(Transient) TArray<TObjectPtr<UMaterialInstanceDynamic>> RimMaterials;
	UPROPERTY(Transient) TArray<TObjectPtr<UMaterialInstanceDynamic>> PlasticMaterials;
	UPROPERTY(Transient) TArray<TObjectPtr<UMaterialInstanceDynamic>> LensMaterials;
	UPROPERTY(Transient) TArray<TObjectPtr<UMaterialInstanceDynamic>> JacketMaterials;
	int32 LastDirt=-1;
	UPROPERTY(Transient) TArray<TObjectPtr<UMaterialInstanceDynamic>> HelmetMaterials;

	UPROPERTY() TObjectPtr<UStaticMesh> CubeMesh;
	UPROPERTY() TObjectPtr<UStaticMesh> CylinderMesh;
	UPROPERTY() TObjectPtr<UStaticMesh> SphereMesh;
	UPROPERTY() TObjectPtr<UMaterialInterface> BaseMaterial;

	// ---- Replicated configuration ----
	UPROPERTY(ReplicatedUsing = OnRep_VehicleConfig) FName VehicleId;
	UPROPERTY(ReplicatedUsing = OnRep_VehicleConfig) int32 TuneCode = 0;
	UPROPERTY(ReplicatedUsing = OnRep_VehicleConfig) FLinearColor PaintColor = FLinearColor(0.8f, 0.1f, 0.1f);
	FLinearColor BikeFrameColor = FLinearColor(0.8f, 0.1f, 0.1f);
	FLinearColor BikeRimColor = FLinearColor(0.72f, 0.72f, 0.76f);
	FLinearColor BikePlasticColor = FLinearColor(0.03f, 0.03f, 0.035f);
	UPROPERTY(ReplicatedUsing = OnRep_VehicleConfig) FLinearColor JacketColor = FLinearColor(0.05f, 0.1f, 0.4f);
	UPROPERTY(ReplicatedUsing = OnRep_VehicleConfig) FLinearColor HelmetColor = FLinearColor(0.9f, 0.9f, 0.9f);
	UPROPERTY(ReplicatedUsing = OnRep_VehicleConfig) FMRRiderLook RiderLook;
	UFUNCTION() void OnRep_VehicleConfig();

	// ---- Replicated ride state (server -> non-owners) ----
	UPROPERTY(ReplicatedUsing = OnRep_ReplicatedState) FMRNetRideState ReplicatedState;
	UFUNCTION() void OnRep_ReplicatedState();

	// ---- RPCs ----
	UFUNCTION(Server, Unreliable) void ServerSubmitState(const FMRNetRideState& State);
	UFUNCTION(Client, Reliable) void ClientTeleport(FVector Location, float YawDegrees, bool bResetMotion);
	UFUNCTION(Server, Reliable) void ServerRequestRespawn();
	UFUNCTION(Server, Reliable) void ServerTeleportTo(FVector Location, float YawDegrees);
	UFUNCTION(Server, Reliable) void ServerReportTrick(uint8 TrickType, int32 Points, float Distance, float Duration);

private:
	void ApplyVehicleConfig();
	void BuildVisuals();
	void ClearVisuals();
	void AddVehicleMesh(USceneComponent* Parent, const FMRPartMesh& Part);
	UStaticMeshComponent* AddPart(USceneComponent* Parent, UStaticMesh* Mesh, const FVector& LocCm, const FRotator& Rot, const FVector& SizeCm, const FLinearColor& Color, int32 MaterialGroup);
	void UpdateMaterials();

	// Local simulation
	void SimulateLocal(float DeltaSeconds);
	void SimStep(float Dt);
	void ComputeContactPoints(FVector& OutRearContactLocal, FVector& OutFrontContactLocal) const; // cm, actor space
	MRSim::FWheelContact TraceWheel(const FVector& MountWorld, float RestLengthM, FVector& OutHitPoint, FVector& OutHitNormal) const;
	FVector ContactFrameOriginWorld() const;
	void HandleWallHit(const FHitResult& Hit);
	void ProcessTrickEvents();
	void UpdateSafeTransform(float DeltaSeconds);
	void DoRespawn(const FVector& Location, float YawDeg);

	// Networking
	FMRNetRideState PackState() const;
	void ApplyNetState(const FMRNetRideState& S, bool bSnapTransform);
	void PushSnapshot(const FMRNetRideState& S);
	void InterpolateRemote(float DeltaSeconds);
	bool ValidateClientState(const FMRNetRideState& S);

	// Presentation
	void UpdateVisualPose(float DeltaSeconds);
	void UpdateCamera(float DeltaSeconds);
	void UpdateAudio();
	void UpdateForceFeedback(float DeltaSeconds);

	MRSim::FVehicleParams Params;
	MRSim::FRideState Sim;
	MRSim::FTrickTracker Tricks;
	MRSim::FRiderInput Input;
	MRSim::FAssistSettings Assist;
	bool bConfigApplied = false;
	FName AppliedVehicleId;
	int32 AppliedTune = 0;
	FString AppliedLookCode; // rider look the visuals were last built with
	float SimAccumulator = 0.f;
	int32 PendingGear = 0;
	float ContactToCenterUpCm = 0.f;  // rear contact -> box centre, along actor up
	float ContactToCenterFwdCm = 0.f; // along actor forward
	float Wetness = 0.f;
	float LastLandingImpact = 0.f;

	// Respawn / safety
	void KeepAboveGround();
	TWeakObjectPtr<AMRGeoWorld> GeoWorld;
	float GeoCheckTimer = 0.f;
	FVector SafeLocation = FVector::ZeroVector;
	float SafeYaw = 0.f;
	float SafeTimer = 0.f;
	float CrashRespawnTimer = 0.f;

	// Camera
	EMRCameraMode CameraMode = EMRCameraMode::ThirdPerson;
	EMRCameraMode BeforeHandset=EMRCameraMode::ThirdPerson;
	bool bHandsetView=false;
	double HandsetBlendStart=-1;
	FVector HandsetFrom=FVector::ZeroVector;
	FQuat HandsetRotation=FQuat::Identity;
	float HandsetFov=90;
	UPROPERTY(Transient) TObjectPtr<UProceduralMeshComponent> HandsetCase;
	void StartHandsetBlend();
	void BuildHandsetCase();
	FRotator LookOffset = FRotator::ZeroRotator;
	float LookIdleTime = 0.f;
	float CameraSensitivity = 1.f;
	int32 PreviewStyle = 0;
	FRotator PreviewTurn = FRotator::ZeroRotator;
	static inline float ShowcaseYaw = 90.f;

	// Display (shared by local and remote paths)
	float DisplayPitch = 0.f, DisplayLean = 0.f, DisplaySteer = 0.f, DisplayAirYaw = 0.f;
	float DisplayCompF = 0.f, DisplayCompR = 0.f, WheelSpin = 0.f;
	FString LastDashText;
	float BurnSpin = 0.f;
	bool bWallCrush = false;
	MRSim::FRideImpact PendingImpact;
	float MarkDelay = 0.f;
	struct FReplayFrame { FTransform Transform; float Pitch = 0.f; float Lean = 0.f; };
	TArray<FReplayFrame> ReplayFrames;
	static constexpr int32 ReplayCapacity = 901;
	int32 ReplayHead = 0;
	double ReplayRemainder = 0;
	FReplayFrame ReplayPrevious;
	bool bReplayHasPrevious = false;
	bool bReplayPlaying = false;
	float ReplayClock = 0.f;
	FTransform ReplayReturnTransform;
	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> Sparks;
	UPROPERTY(Transient) TObjectPtr<class UTextRenderComponent> DashText;

	// Net send
	float SendTimer = 0.f;
	FMRServerMoveCheck ServerCheck;
	bool bServerAcceptNextTeleport = true;

	struct FSnapshot { FMRNetRideState State; float RecvTime = 0.f; };
	TArray<FSnapshot> Snapshots;
	float ClockOffset = 0.f;      // estimated (local time - sender time)
	bool bHaveClockOffset = false;
	FMRNetRideState LatestRemote;

	TArray<FMRTrickPopup> TrickPopups;
	float FeedbackCooldown = 0.f;
	FString DisplayName;
};
