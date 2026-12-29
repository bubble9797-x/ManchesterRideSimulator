#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "Core/MRGameState.h"
#include "Core/MRRiderLook.h"
#include "Core/MRPhoneLayout.h"
#include "Sim/Stamina.h"
#include "Sim/PlayMode.h"
#include "Sim/DriveBy.h"
#include "MRPlayerController.generated.h"

class AMRRideVehicle;
class ACameraActor;
class AMRDriveByArena;
class UMRDriveBySave;
class UMRGameInstance;
class UMRSaveGame;
struct FInputActionValue;

UENUM()
enum class EMRMenuScreen : uint8
{
	None,       // riding
	Main,
	Multiplayer,
	Host,
	Join,
	Browser,
	Garage,
	Rider,      // character editor
	Settings,
	Controls,
	Mods,
	Credits,
	Server,         // the Manchester Ride dedicated server: join / account / voice
	ServerLogin,
	ServerRegister,
	Trainer, Phone, Condition, Codes,
	Map, More, Customise, Designs, Voice, RideOuts,
	Friends, AddFriend, Riders, Person, // friends on the Manchester server
	Workshop,       // performance parts and conversion kits
	Heroes,         // Heroes & Villains: choose who to be
	GunBench,       // parts for the Drive By guns
	MyGarage,       // what stands in the garage on Faraday Street
	HostRoom, RoomPassword, // player servers
	DriveBy,        // Drive By: with other riders or alone
};

/** One row in the canvas menu (drawn by AMRHUD). Left/Right adjust, Confirm activates. */
struct FMRMenuItem
{
	FText Label;
	FText Value;          // for text boxes: the grey hint shown while empty
	TFunction<void()> OnConfirm;
	TFunction<void(int32)> OnAdjust;
	bool bEnabled = true;
	FString* EditText = nullptr; // set: a text box you type into while it's selected
	bool bPassword = false;
	int32 MaxLen = 64;
	TFunction<void()> OnEdit;    // after the text in EditText changes
	// Presentation only
	FString Icon;
	FString Help;                // one sentence shown while the row is selected
	FString Extra;               // second column (controller binding) or a small tag beside the label
	bool bKeys = false;          // Value and Extra are key caps
	bool bRule = false;          // a dividing line above
	bool bHeading = false;
	bool bOpens = false;         // leads to another page
	TOptional<FVector2D> Point;  // shown on the map page
	FString PointName;
	bool bPinned = false;        // the map label shows even when the row is not selected
	bool bAbove = false;         // the label stands above its spot on a stem, so the streets there can still be seen and clicked
	TArray<FLinearColor> Swatches;
	int32 Swatch = -1;
	TFunction<void(int32)> OnSwatch;
};

/** A shortcut shown in the menu footer. It works by key, by button and by click. */
struct FMRMenuHint
{
	FKey Key, Pad;
	FString Label;
	TFunction<void()> Run;       // empty: explanation only
	FString Icon;                // instead of a key cap
};

class UMRServerClient;

UCLASS()
class MANCHESTERRIDE_API AMRPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	AMRPlayerController();

	virtual void BeginPlay() override;
	virtual void SetupInputComponent() override;
	virtual void PlayerTick(float DeltaTime) override;
	virtual bool InputKey(const FInputKeyParams& Params) override;

	// ---- Menu model for the HUD ----
	EMRMenuScreen GetMenuScreen() const { return Screen; }
	float HandsetOffset() const
	{
		if(Screen==EMRMenuScreen::Phone) return PhoneSlide();
		if(PhoneClosed<0 || Screen!=EMRMenuScreen::None) return -1;
		const float T=FMath::Clamp(float(FPlatformTime::Seconds()-PhoneClosed)*4.5f,0.f,1.f);
		return T<1?1050.f*T*T:-1.f;
	}
	MRSim::EPlayMode GetPlayMode() const;
	MRSim::FPlayRules GetRules() const { return MRSim::RulesFor(GetPlayMode()); }
	bool CanPlaySolo() const;
	bool TrafficHidden() const;
	/** Drive By, alone or on a server. */
	bool HasDriveGuns() const;
	bool IsMenuOpen() const { return Screen != EMRMenuScreen::None; }
	const TArray<FMRMenuItem>& GetMenuItems() const { return Items; }
	int32 GetMenuSelection() const { return Selected; }
	FText GetMenuTitle() const { return Title; }
	FText GetMenuFooter() const { return Footer; }
	bool IsAwaitingKey() const { return bAwaitingKey; }
	bool IsPlayerListHeld() const { return bPlayerListHeld; }
	const TArray<FString>& GetMenuTabs() const { return TabNames; }
	int32 GetMenuTab() const { return Tabs.FindRef(Screen); }
	const TArray<FMRMenuHint>& GetMenuHints() const { return Hints; }
	const FString& GetMenuStatus() const { return StatusText; }
	const FString& GetMenuStatusIcon() const { return StatusIcon; }
	const FString& GetConfirmHint() const { return ConfirmHint; }
	const FString& GetBackHint() const { return BackHint; }
	bool IsMenuPad() const { return bMenuPad; }
	/** The row whose colours are offered as swatches, or -1. */
	int32 SwatchRow() const;
	/** How far a page with nothing to select has been scrolled, in design units. */
	float NoteScroll = 0.f;
	FVector2D GetHubCentre() const { return HubCentre; }
	float GetHubCmPerPixel() const { return HubCmPerPixel; }
	/** Pages that show the bike or rider beside the menu. */
	static bool IsPreviewScreen(EMRMenuScreen S);
	static bool IsNetworkScreen(EMRMenuScreen S);

	// ---- Typing: chat (T / Enter / '/') and the login screen's text boxes ----
	/** A typed character from UMRViewportClient. True if it was used. */
	bool HandleTextChar(TCHAR C);
	bool IsChatOpen() const { return bChatOpen; }
	const FString& GetChatDraft() const { return ChatDraft; }
	bool IsEditingText() const;
	void OpenChat(const FString& Prefill);
	void CloseChat();
	UMRServerClient* GetServer() const;

	// Full-screen map (M)
	bool IsMapOpen() const { return bMapOpen; }
	FVector2D GetMapCentre() const { return MapCentre; }
	float GetMapCmPerPixel() const { return MapCmPerPixel; }
	void CloseMap();

	// Waypoint sat-nav: set on the full map, routed along the road network (blue line on both maps).
	bool HasWaypoint() const { return bHasWaypoint; }
	FVector2D GetWaypoint() const { return Waypoint; }
	const TArray<FVector2f>& GetRoute() const { return Route; }
	int32 GetRouteProgressSeg() const { return RouteSeg; }       // route segment you are on (draw from here)
	FVector2f GetRouteProgressPoint() const { return RouteHere; }
	float GetRouteRemainingCm() const { return RouteRemainingCm; }
	bool IsRouting() const { return bRouting; }
	bool IsRouteFailed() const { return bRouteFailed; }
	float GetArrivedTime() const { return ArrivedTime; }        // world seconds when you last arrived (for the HUD message)
	void SetWaypoint(const FVector2D& P);
	void ClearWaypoint();
	/** Jumps straight to the waypoint (the nearest road to it), then clears it. */
	void TeleportToWaypoint();
	UFUNCTION(Exec) void MRWaypoint(float LatOrX, float LonOrY);

	void OpenMenu(EMRMenuScreen NewScreen);
	void CloseMenu();

	AMRRideVehicle* GetVehicle() const;
	UMRSaveGame* GetProfile() const;
	UMRGameInstance* GetMRGameInstance() const;

	// ---- Console commands (` key): handy for testing and for pasting addresses ----
	UFUNCTION(Exec) void MRHost();
	UFUNCTION(Exec) void MRJoin(const FString& Address, const FString& Password);
	UFUNCTION(Exec) void MRLeave();
	UFUNCTION(Exec) void MRVehicle(const FString& VehicleId);
	UFUNCTION(Exec) void MRListVehicles();
	UFUNCTION(Exec) void MRName(const FString& Name);
	UFUNCTION(Exec) void MRPassword(const FString& Password);
	UFUNCTION(Exec) void MRFriend(const FString& Name);
	UFUNCTION(Exec) void MRPlayit(const FString& PublicAddress);
	UFUNCTION(Exec) void MRPort(int32 Port);
	UFUNCTION(Exec) void MRMaxPlayers(int32 Count);
	UFUNCTION(Exec) void MRGraphics(int32 Preset);
	UFUNCTION(Exec) void MRAssist(const FString& Mode);
	UFUNCTION(Exec) void MRWeather(int32 Weather);
	UFUNCTION(Exec) void MRTime(float Hours);
	UFUNCTION(Exec) void MRBind(const FString& Action, const FString& Key);
	UFUNCTION(Exec) void MRCompetition(const FString& Type, float Seconds);
	/** Opens a mounted client map; only standalone or -AllowClientMods sessions may use it. */
	UFUNCTION(Exec) void MRMap(const FString& MapName);

protected:
	UFUNCTION(Server, Reliable) void ServerChangeVehicle(FName VehicleId, FLinearColor Paint, FLinearColor Jacket, FLinearColor Helmet);
	UFUNCTION(Server, Reliable) void ServerSetRiderLook(FMRRiderLook Look, FLinearColor Jacket, FLinearColor Helmet);
	UFUNCTION(Server, Reliable) void ServerStartCompetition(EMRCompetition Type, float Seconds);
	UFUNCTION(Server, Reliable) void ServerSetEnvironment(int32 Weather, float Hours);

friend class AMRHUD;
	bool bWheelVisible=false, bWheelClick=false, bWheelCommitted=false;
	bool bStyleAwarded=false;
	int PreviousStyle=0;
	int WheelPage=0, Sector=-1, QuickHeld=0, LastStyle=0, Combo=0, StyleScore=0, StyleCount=0;
	float StyleTime=0, ComboLeft=0, FeedbackLeft=0;
	FVector2D WheelCursor=FVector2D::ZeroVector;
	FString StyleFeedback;
private:
	// Input handlers
	void OnGearUp(const FInputActionValue& V);
	void OnGearDown(const FInputActionValue& V);
	void OnAssistUp(const FInputActionValue& V);
	void OnAssistDown(const FInputActionValue& V);
	void OnCamera(const FInputActionValue& V);
	void OnRespawn(const FInputActionValue& V);
	void OnOpenMenu(const FInputActionValue& V);
	void OnDismount(const FInputActionValue& V);
	void OnSelfDestruct(const FInputActionValue& V);
	void OnOpenMap(const FInputActionValue& V);
	void OnReplay(const FInputActionValue& V);
	void UpdateMapInput(float DeltaTime);
	bool bMapOpen = false;
	FVector2D MapCentre = FVector2D::ZeroVector;
	float MapCmPerPixel = 0.f;
	uint64 MapOpenedFrame = 0;
	void UpdateRoute();
	void RequestRoute();
	bool bHasWaypoint = false;
	FVector2D Waypoint = FVector2D::ZeroVector;
	TArray<FVector2f> Route;
	int32 RouteSeg = 0;
	FVector2f RouteHere = FVector2f::ZeroVector;
	float RouteRemainingCm = 0.f;
	bool bRouting = false;
	bool bRouteFailed = false;
	int32 RouteRequestId = 0;
	double LastRouteRequest = -100.0;
	float ArrivedTime = -100.f;
	MRHandset::EPage PhonePage=MRHandset::EPage::Home;
	int32 LastApp=0;
	double PhoneOpened=0, PhoneClosed=-1;
	bool PhoneHome() const { return Screen==EMRMenuScreen::Phone && PhonePage==MRHandset::EPage::Home; }
	void ShowPhoneHome();
	void OpenWebPage();
	void TickPhone();
	bool bWebShown=false;
#if WITH_EDITOR
	bool TickShotTour();
#endif
	float PhoneSlide() const
	{
		const float T=FMath::Clamp(float(FPlatformTime::Seconds()-PhoneOpened)*3.5f,0.f,1.f);
		return Screen==EMRMenuScreen::Phone?850.f*(1-T*T*(3-2*T)):0.f;
	}
	bool IsOfflineSession() const;
	bool TryRoadTravel(FVector2D Point, bool bMapMarker);
	/** Puts the rider on a clear road near a point. */
	bool ArriveNear(FVector2D Point, bool bMapMarker);
	/** Finds that place on the road without moving anyone. */
	bool FindArrival(FVector2D Point, bool bMapMarker, FVector2D& Site, float& Yaw);
	void CheckOfflineSystems();
	void CheckLocalRelay();
	void CheckCityTraffic();
	void CheckMenus();
	void CheckFriends();
	double CheckSince = 0;
	int32 CheckPhase=0;
	bool bCheckSettled=false;
	void TickLocalSystems(float Dt);
	void BuildLocalMenu();
	bool LocalKey(const FKey& Key);
	void ChangeClock(float Scale);
	void LocalNotice(FString Message);
	void ResetTrainer();
	void Media(bool Skip);
	bool RunCode(const FString& Text,bool Exact);
	void InvokeSoloShortcut();
	FName PendingShortcut;
	FString CodeDraft;
	bool bHideTraffic=false;
	void SetSoloDrive(bool Enable);
	FString NoticeText, Typed;
	double NoticeUntil=0, LastTyped=0, ShortcutDue=0;
	float SaveElapsed=0, SavedClockRate=1;
	TWeakObjectPtr<ACameraActor> FreeCamera;
	bool IsFreeCamera() const;
	void StartFreeCamera(bool Photo);
	void ExitFreeCamera();
	void TickFreeCamera(float Dt);
	bool bPhotoCapture=false;
	float BeforePhotoTime=1;
	float TuneGravity=1, TuneGrip=1, TuneMass=1, TuneSpring=1, TuneJump=1, TuneWalk=1, TuneFov=0, TuneTime=1;
	bool bFreezeClock=false,bInvincible=false,bIndestructible=false,bInstant=false,bNoFall=false;
	bool bTrainerDirty=false;
#if SINGLE_PLAYER_OFFLINE
	bool bDriftMode=false, bStuntHelp=false;
#endif
	int32 Station=0, RadioTrack=0, HeardAdvances=0;
	float RadioTalkTime=0;
	bool bRadioPause=false;
	void TickRadio(float Dt);
	void TickDiscovery(float Dt);
	void NextTrack(int32 Dir);
	FString RadioName() const;
	FString TrackName() const;
	FString RadioBulletin() const;
	MRSim::FStamina Stamina;
	bool bInfiniteStamina=false;
	float DiscoveryTime=0;
	void TickSoloDrive(float Dt);
	// Drive By (MRSoloDrive.cpp). Arena and DriveSave exist only while the mode is on.
	void BankDriveRun();
	void SetDriveSlow(bool Slow);
	void StepDriveTool(int32 Dir);
	void TakeOutGuns();
	void PutAwayGuns();
	void TurnGunWheel();
	int32 DriveSlots() const { return MRDrive::ToolCount + (GetRules().Crowd ? 1 : 0); }
	// Drive By with other riders (MRDriveOnline.cpp). The server owns shields and score.
	void SetDuel(bool bOn);
	void TickDuel(float Dt);
	void GoToDuel();
	void DuelShot(const FRotator& View);
	void PlayOnline(uint8 Mode);
	void BuildDriveMenu();
	void CheckDuels();
	bool bDuel=false, bDuelFallen=false;
	double DuelSlowUntil=0, DuelAway=0;
	FString DuelBy; // who beat you last
	struct FDuelNews { FString Text; double At; bool bMine; };
	TArray<FDuelNews> DuelNews;
	float NpcWait=0;
	// Heroes & Villains (MRHeroMode.cpp). HeroMatch exists only while the mode is on.
	bool SetHeroes(int32 HeroId); // -1 leaves the mode
	void TickHeroes(float Dt);
	void SelfDestruct();
	int32 HeroHits() const;
	bool ShootNpc(const FVector& Eye,const FVector& Way,const FVector& Muzzle,float Least);
	void CheckHeroes();
	// Your garage (MRMyGarage.cpp).
	bool UseGarage();
	void TakeFromBay(int32 Bay);
	void BuildMyGarage();
	void CheckGarage();
	bool bAutopilot=false; // scripted checks steer
	/** What the get-off key would do here, if anything. */
	FString GarageOffer() const;
	UPROPERTY(Transient) TObjectPtr<class AMRHeroMatch> HeroMatch;
	FRotator HeroLook=FRotator::ZeroRotator;
	float HeroOverAt=0;
	bool bHeroFire=false, bHeroJump=false, bHeroSpawn=false;
	void RunPerfCapture();
	void OpenPhone();
	float TreadUsed=0;
	UPROPERTY(Transient) TObjectPtr<ACameraActor> PerfCamera;
	UPROPERTY(Transient) TObjectPtr<AMRDriveByArena> Arena;
	UPROPERTY(Transient) TObjectPtr<UMRDriveBySave> DriveSave;
	MRDrive::FSettings DriveAssist;
	bool bSoloDrive=false, bSelector=false, bAimHeld=false, bFireHeld=false, bDriveSlow=false;
	bool bDriveAssisted=false, bRunBanked=false, bDriveDemo=false;
	int32 DriveTool=0;
	double DriveHitFlash=0;
	FVector2D ToolCursor=FVector2D::ZeroVector;
	bool bActivityActive = false;
	FVector2D ActivityDestination = FVector2D::ZeroVector;
	float ActivityStarted = 0.f;
	void OnMenuUp(const FInputActionValue& V);
	void OnMenuDown(const FInputActionValue& V);
	void OnMenuLeft(const FInputActionValue& V);
	void OnMenuRight(const FInputActionValue& V);
	void OnMenuConfirm(const FInputActionValue& V);
	void OnMenuBack(const FInputActionValue& V);

	void BindAllActions();
	void ApplyInputContexts();
	void UpdateRidingInput(float DeltaTime);
	void ApplyProfileToVehicle();
	void RebuildMenu();
	void MoveSelection(int32 Dir);
	void SelectTab(int32 Index);
	void EditedText();
	bool MenuPointer(const FKey& K, EInputEvent Event);
	void TickMenu(float DeltaTime);
	void LeaveRider(bool bKeep);
	void BuildFriendsMenu();
	void BuildRooms();
	FString MyRoomName() const;
	void CheckRooms();
	void CheckReturn();
	void CheckFights();
	struct FMRRoomPick { uint32 Id = 0; FString Name, Host; } RoomTarget;
	FString RoomPassDraft;
	void OpenPerson(const FString& Name);
	void BeginRebind(FName Action);
	bool FinishRebind(const FKey& Key);
	void ApplyCustomisation(bool bRespawnVehicle);
	void SaveProfile();

	EMRMenuScreen Screen = EMRMenuScreen::None;
	TArray<EMRMenuScreen> ScreenStack;
	TArray<FMRMenuItem> Items;
	FText Title, Footer;
	TArray<FString> TabNames;
	TMap<EMRMenuScreen, int32> Tabs, Kept; // open tab and last selected row of each page
	TArray<FMRMenuHint> Hints;
	FString StatusText, StatusIcon, ConfirmHint, BackHint, RebindError;
	bool bMenuPad = false, bMenuReturning = false;
	int32 WorldPick = -1, ServicePick = -1, ClinicPick = 0;
	double ResetArmed = 0;
	FString Armed;        // the row waiting for its second press
	FString PersonName, FriendDraft, MeetDraft;
	// Map page and preview dragging
	FVector2D HubCentre = FVector2D::ZeroVector, PointerAt = FVector2D::ZeroVector, PointerFrom = FVector2D::ZeroVector;
	float HubCmPerPixel = 0.f;
	bool bPointerHeld = false, bPointerMap = false, bPointerMoved = false;
	// The rider as it was when the editor opened, for cancelling
	bool bRiderOpen = false;
	FMRRiderLook RiderBefore;
	FLinearColor JacketBefore, HelmetBefore;
	int32 Selected = 0;
	bool bAwaitingKey = false;
	FName RebindAction;
	bool bPlayerListHeld = false;

	FString JoinAddressDraft;
	FString JoinPasswordDraft, AllowDraft;

	bool bChatOpen = false;
	FString ChatDraft;
	TCHAR SkipChar = 0;   // the key that opened chat also arrives as a character: don't type it
	FString LoginName, LoginPassword, RegName, RegPassword, RegPassword2;
	bool bRememberLogin = true;
	FText LocalFormError;
	double LastMenuRefresh = 0.0;
	bool bPhotoTokenPasteFailed = false;
	bool bReversing = false;
	FName GarageVehicle;
	FString GarageQuery;
	bool bShortcut=false;

	TWeakObjectPtr<AMRRideVehicle> LastVehicle;
	float SmoothedSteer = 0.f;
	bool bInputBound = false;
	static bool bShownStartMenu;
};
