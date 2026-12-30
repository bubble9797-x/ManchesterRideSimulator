#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "InputCoreTypes.h"
#include "Core/MRRiderLook.h"
#include "Sim/RideCondition.h"
#include "MRSaveGame.generated.h"

USTRUCT()
struct FMRBikeDamage
{
	GENERATED_BODY()
	UPROPERTY() float Front=0;
	UPROPERTY() float Rear=0;
	UPROPERTY() float Body=0;
	UPROPERTY() float Drive=0;
	UPROPERTY() float Left=-1;
	UPROPERTY() float Right=-1;
	UPROPERTY() float Tyre=0;
};

UENUM(BlueprintType)
enum class EMRSessionVisibility : uint8
{
	Public,      // anyone with the address can join
	Private,     // password required
	FriendsOnly, // player name must be on the host's friends list (see docs: names are not verified identities)
};

USTRUCT(BlueprintType)
struct FMRServerEntry
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadWrite) FString Name;
	UPROPERTY(BlueprintReadWrite) FString Address; // e.g. "sample-words.gl.at.ply.gg:12345" or "203.0.113.5:7777"
	UPROPERTY(BlueprintReadWrite) FDateTime LastJoined;
};

/** A user key binding override: Action name -> keyboard key and gamepad key. */
USTRUCT(BlueprintType)
struct FMRKeyBinding
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadWrite) FName Action;
	UPROPERTY(BlueprintReadWrite) FKey Keyboard;
	UPROPERTY(BlueprintReadWrite) FKey Gamepad;
};

/** Everything persistent about the local player. One slot: "Profile". */
UCLASS()
class MANCHESTERRIDE_API UMRSaveGame : public USaveGame
{
	GENERATED_BODY()

public:
	static constexpr const TCHAR* SlotName = TEXT("Profile");

	// Profile & appearance
	UPROPERTY() FString PlayerName = TEXT("Rider");
	UPROPERTY() FName VehicleId = TEXT("ebike_hardtail");
	UPROPERTY() FLinearColor PaintColor = FLinearColor(0.75f, 0.08f, 0.08f);
	UPROPERTY() FLinearColor FrameColor = FLinearColor(0.75f, 0.08f, 0.08f);
	UPROPERTY() FLinearColor RimColor = FLinearColor(0.72f, 0.72f, 0.76f);
	UPROPERTY() FLinearColor PlasticColor = FLinearColor(0.03f, 0.03f, 0.035f);
	UPROPERTY() int32 GuardPattern = 0;
	UPROPERTY() uint8 StickerStyle = 0;
	UPROPERTY() float StickerPosition = 0.5f;
	UPROPERTY() FString NumberPlate = TEXT("MR 01");
	UPROPERTY() bool bHasSavedBikeDesign = false;
	UPROPERTY() FLinearColor SavedFrameColor = FLinearColor(0.75f, 0.08f, 0.08f);
	UPROPERTY() FLinearColor SavedRimColor = FLinearColor(0.72f, 0.72f, 0.76f);
	UPROPERTY() FLinearColor SavedPlasticColor = FLinearColor(0.03f, 0.03f, 0.035f);
	UPROPERTY() uint8 SavedStickerStyle = 0;
	UPROPERTY() float SavedStickerPosition = 0.5f;
	UPROPERTY() FString SavedNumberPlate = TEXT("MR 01");
	UPROPERTY() FLinearColor JacketColor = FLinearColor(0.04f, 0.10f, 0.35f);
	UPROPERTY() FLinearColor HelmetColor = FLinearColor(0.92f, 0.92f, 0.92f);
	UPROPERTY() FMRRiderLook RiderLook; // character editor (Main menu > Rider)
	UPROPERTY() TMap<FName, FLinearColor> PaintPerVehicle; // remembers your colour for each vehicle
	UPROPERTY() TMap<FName, int32> VehicleTune;            // workshop parts on each vehicle (MRSim::FTune::Code)
	UPROPERTY() TArray<FName> GarageBays;                  // what stands in each bay of your garage (AMRGarage); None is empty
	UPROPERTY() bool bGarageStocked = false;

	// Riding assists & sensitivity
	UPROPERTY() uint8 WheelieAssist = 0;   // MRSim::EWheelieAssist
	UPROPERTY() bool bAutoClutch = true;
	UPROPERTY() bool bAutoShift = false;
	UPROPERTY() bool bLandingAssist = true;
	UPROPERTY() bool bABS = true;
	UPROPERTY() float SteerSensitivity = 1.f;
	UPROPERTY() float BrakeSensitivity = 1.f;
	UPROPERTY() float WheelieSensitivity = 1.f;
	UPROPERTY() float StickDeadZone = 0.08f;
	UPROPERTY() float CameraSensitivity = 1.f;
	UPROPERTY() bool bInvertLookY = false;
	UPROPERTY() bool bVibration = true;
	UPROPERTY() bool bSteeringWheelMode = false;
	/** Photoreal map: Google Photorealistic 3D Tiles streamed through Cesium ion (needs the Cesium plugin). */
	UPROPERTY() bool bPhotoMap = false;
	/** The player's own Cesium ion access token, pasted in Settings. Stored only in the local profile. */
	UPROPERTY() FString PhotoMapToken;
	UPROPERTY() bool bFirstPerson = false;
	UPROPERTY() int32 AssistLevel = 2;
	UPROPERTY() TArray<FMRKeyBinding> KeyBindings;

	// Graphics (0 Low, 1 Medium, 2 High, 3 Ultra)
	UPROPERTY() int32 GraphicsPreset = 2;
	UPROPERTY() int32 CustomShadows=2;
	UPROPERTY() int32 CustomReflections=1;
	UPROPERTY() int32 CustomEffects=2;
	UPROPERTY() int32 CustomScale=85;

	// Multiplayer
	UPROPERTY() FString RoomName;                          // your player server; empty is "<name>'s server"
	UPROPERTY() int32 RoomMax = 16;
	UPROPERTY() uint8 RoomMode = 0;
	UPROPERTY() FString SessionName = TEXT("Manchester Freeride");
	UPROPERTY() int32 HostPort = 7777;
	UPROPERTY() int32 HostMaxPlayers = 8;
	UPROPERTY() EMRSessionVisibility HostVisibility = EMRSessionVisibility::Public;
	UPROPERTY() FString HostPassword;
	UPROPERTY() TArray<FString> FriendsList;
	UPROPERTY() FString PlayitPublicAddress; // pasted from the Playit dashboard, shown to share
	UPROPERTY() TArray<FMRServerEntry> Favourites;
	UPROPERTY() TArray<FMRServerEntry> RecentServers;

	// Dedicated server: voice and chat (the login itself is kept encrypted in Saved/Server/login.bin, not here)
	UPROPERTY() uint8 VoiceMode = 1;      // 0 off, 1 push-to-talk (hold V), 2 open mic
	UPROPERTY() uint8 VoiceRange = 0;     // 0 everyone on the server, 1 only riders near you
	UPROPERTY() float VoiceVolume = 1.f;
	UPROPERTY() float MicVolume = 1.f;
	/** Server identity keys seen before ("host:port" -> hex). Warns if a server's key ever changes. */
	UPROPERTY() TMap<FString, FString> ServerKeys;

	UPROPERTY() int32 SoloRingBest = 0;
	// Offline only. Additive fields preserve pre-overhaul profiles.
	UPROPERTY() TMap<FName,float> BikeWear;
	UPROPERTY() TMap<FName,float> BikeAlignment;
	UPROPERTY() TMap<FName,FMRBikeDamage> BikeDamage;
	MRSim::FPartWear ReadDamage(FName Id) const
	{
		const auto* D=BikeDamage.Find(Id);
		if (!D) return MRSim::FPartWear::Legacy(BikeWear.FindRef(Id));
		return {FMath::Clamp(D->Front,0.f,1.f),FMath::Clamp(D->Rear,0.f,1.f),
			FMath::Clamp(D->Body,0.f,1.f),FMath::Clamp(D->Drive,0.f,1.f),
			FMath::Clamp(D->Left<0?D->Body:D->Left,0.f,1.f),FMath::Clamp(D->Right<0?D->Body:D->Right,0.f,1.f),FMath::Clamp(D->Tyre,0.f,1.f)};
	}
	void UseTyres(FName Id,float Tread)
	{
		const auto Parts=ReadDamage(Id); // keeps wear from older saves
		auto& D=BikeDamage.FindOrAdd(Id);
		D.Front=Parts.Front; D.Rear=Parts.Rear; D.Body=Parts.Body; D.Drive=Parts.Drive;
		D.Left=Parts.Left; D.Right=Parts.Right;
		D.Tyre=FMath::Clamp(Parts.Tyre+Tread,0.f,1.f);
	}
	void RecordDamage(FName Id,const MRSim::FRideImpact& Hit)
	{
		auto Parts=ReadDamage(Id);
		Parts.Record(Hit);
		auto& D=BikeDamage.FindOrAdd(Id);
		D.Front=Parts.Front; D.Rear=Parts.Rear; D.Body=Parts.Body; D.Drive=Parts.Drive;
		D.Left=Parts.Left; D.Right=Parts.Right; D.Tyre=Parts.Tyre;
		BikeWear.Add(Id,Parts.Average());
		BikeAlignment.Add(Id,FMath::Clamp(BikeAlignment.FindRef(Id)*.65f+Hit.Side,-1.f,1.f));
	}
	void RepairBike(FName Id)
	{
		BikeDamage.Remove(Id);
		BikeWear.Remove(Id);
		BikeAlignment.Remove(Id);
	}
	UPROPERTY() float RecoveryHours=0;
	// Indexed by FRideImpact::Region. Legacy saves retain their overall timer.
	UPROPERTY() TArray<float> RegionHours;
	UPROPERTY() float ClothingDirt=0;
	void RecordCondition(const MRSim::FRideImpact& Hit)
	{
		RegionHours.SetNum(5);
		const float Severity=Hit.Severity();
		float& Hours=RegionHours[Hit.Region()];
		Hours=FMath::Min(72.f,Hours+Severity*36.f);
		RecoveryHours=FMath::Min(72.f,RecoveryHours+Severity*36.f);
		ClothingDirt=FMath::Clamp(ClothingDirt+Severity,0.f,1.f);
	}
	void AdvanceRecovery(float Minutes)
	{
		RecoveryHours=MRSim::Recover(RecoveryHours,Minutes,RecoveryRate);
		for(float& Hours:RegionHours)
			Hours=FMath::Min(RecoveryHours,MRSim::Recover(Hours,Minutes,RecoveryRate));
	}
	void ResetCondition()
	{
		RecoveryHours=0;
		RegionHours.Reset();
	}
	UPROPERTY() float RecoveryRate=1;
	UPROPERTY() float LastImpactSpeed=0;
	UPROPERTY() float LastImpactVertical=0;
	UPROPERTY() int32 LastRegion=0;
	UPROPERTY() float DamageEffects=1;
	UPROPERTY() int32 Injuries=2;          // 0 none, 1 blood, 2 blood, broken bones and lost limbs
	UPROPERTY() bool bWearEnabled=true;
	UPROPERTY() bool bTraffic=true;
	UPROPERTY() int32 TrafficPercent=45;
	UPROPERTY() int32 PedestrianPercent=40;
	UPROPERTY() int32 TramFrequency=2;
	UPROPERTY() float RadioVolume=.4f;
	UPROPERTY() float RainVolume=.55f;
	UPROPERTY() int32 WeatherDetail=2;
	UPROPERTY() bool bRainStreaks=true;
	UPROPERTY() int32 MenuTextSize=100;    // percent
	UPROPERTY() bool bMenuMotion=true;
	UPROPERTY() bool bPhoneLight=false;
	UPROPERTY() bool bPhoneBlur=true;      // soften the street behind the phone
	UPROPERTY() int32 LightningFlash=1;    // 0 off, 1 soft, 2 bright
	UPROPERTY() int32 CameraEffects=2;     // motion blur, grain, fringe, vignette: 0 off, 1 reduced, 2 full
	UPROPERTY() int32 HelmetAudio=1;       // 0 off, 1 first person, 2 always
	UPROPERTY() bool bBikeSpeaker=false;   // radio positioned on the vehicle instead of in the helmet
	UPROPERTY() bool bRadioTalk=true;
	UPROPERTY() bool bStamina=true;
	UPROPERTY() TArray<FName> Discovered;  // MRLandmarks names
	UPROPERTY() TMap<FString,FString> SoloCodes;
	// Records
	UPROPERTY() float BestWheelieDistance = 0.f;
	UPROPERTY() float BestWheelieTime = 0.f;
	UPROPERTY() TArray<int32> TrickSlots = {1,2,3,4,5,6};
	UPROPERTY() bool bFreestyle = true;
	UPROPERTY() int32 BestStyle = 0;
	UPROPERTY() int32 BestTrickScore = 0;
	UPROPERTY() float BestActivitySeconds = 0.f;
	UPROPERTY() double TotalDistanceKm = 0.0;
};
