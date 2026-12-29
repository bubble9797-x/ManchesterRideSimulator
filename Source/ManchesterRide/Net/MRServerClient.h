#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Containers/Ticker.h"
#include "Net/MRNetTypes.h"
#include "Net/MRServerLink.h"
#include "World/MRWorldEnvironment.h"
#include "MRServerClient.generated.h"

class AMRRideVehicle;
class UAudioComponent;
class USoundWaveProcedural;
class IVoiceCapture;
class IVoiceEncoder;
class IVoiceDecoder;
class IFileHandle;
class UMRSaveGame;

UENUM()
enum class EMRServerState : uint8
{
	Offline,
	Connecting, // handshake with the server
	LoggingIn,  // account check
	Online,
	Updating,   // downloading a newer game from the server
	Returning,  // the connection dropped: trying again in a moment
	Failed,     // see GetErrorText()
};

enum class EMRLoginMode : uint8 { Password = 0, Register = 1, Saved = 2 };

struct FMRChatLine
{
	FString From;
	FString Text;
	uint8 Kind = 0; // MRNet::Chat*
	double Time = 0.0;
};

struct FMRServerRider
{
	uint16 Id = 0;
	uint8 Stunt=0;
	uint32 Freestyle=0;
	uint8 Damage=0;
	bool bOut=false;
	bool bDriveBy = false;
	uint8 Tags = 0;
	double ShieldUntil = 0;
	FString Name;
	bool bOp = false;
	FName VehicleId;
	FLinearColor Paint = FLinearColor::Red, Jacket = FLinearColor::Blue, Helmet = FLinearColor::White;
	FString LookCode;
	FString AppliedConfig;               // what the puppet was last built with
	TWeakObjectPtr<AMRRideVehicle> Actor;
	FMRNetRideState LastState;
	bool bHasState = false;
	int32 PingMs = 0;
	double LastVoiceTime = -100.0;
	TSharedPtr<IVoiceDecoder> Decoder;
	int32 HeroId = -1; // who they fight as, on a Heroes & Villains server
	FMRFightPose Fight;
	bool bFightPose = false;
	FMRDriveRider Drive;
};

/** How the server says you stand with another account. Values are part of the protocol. */
enum class EMRRelation : uint8 { None = 0, Friend = 1, Incoming = 2, Outgoing = 3, Blocked = 4 };

struct FMRFriend
{
	FString Name;
	EMRRelation Relation = EMRRelation::None;
	bool bOnline = false; // only ever known for friends
};

/** A shared meeting point: the ride-out you are on, or an invitation to one. */
struct FMRRideOut
{
	uint32 Id = 0;
	FString Host, Label;
	FVector2D Point = FVector2D::ZeroVector;
	TArray<TPair<FString, uint8>> Riders; // 0 invited, 1 coming, 2 lost connection
};

/** A server another rider hosts from their game. It runs inside the Manchester server. Id 0 is the main server. */
struct FMRRoom
{
	uint32 Id = 0;
	FString Name, Host;
	int32 Riders = 0, Max = 0;
	uint8 Mode = 0; // 0 free roam, 1 Heroes & Villains, 2 Drive By
	bool bLocked = false, bMine = false, bOwn = false; // bOwn: always open, hosted by the server itself
};

/**
 * The game's connection to the Manchester Ride dedicated server (Server/, Go): account login (remembered,
 * encrypted with Windows DPAPI), other riders as puppets, text chat, voice chat and game updates.
 * Runs alongside solo free roam: the world stays local, other riders are drawn from the server's states.
 */
UCLASS()
class MANCHESTERRIDE_API UMRServerClient : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	static UMRServerClient* Get(const UObject* WorldContext);

	void Connect(EMRLoginMode Mode, const FString& User, const FString& Password, bool bRemember = true);
	void Disconnect();
	bool HasSavedLogin() const { return !SavedUser.IsEmpty() && !SavedToken.IsEmpty(); }
	const FString& GetSavedUser() const { return SavedUser; }
	/** Log out on this PC: forgets the saved login (and tells the server to forget it too). */
	void ForgetSavedLogin();
	/** After a "server key changed" warning: accept the new key and join anyway. */
	void TrustNewServerKey();
	bool IsKeyMismatch() const { return bKeyMismatch; }
	bool NeedsLoginForm() const { return bNeedLoginForm; }
	FString GetAddress() const;

	void SendChat(const FString& Text);
	/** Fast travel to a spot already found clear. The server may refuse, and says why in the chat. False when one is already on its way. */
	bool AskToTravel(const FVector2D& Site, float Yaw);
	bool IsTravelling() const { return Travel && FPlatformTime::Seconds() < Travel->Until; }
	void SetPushToTalk(bool bDown) { bPushToTalk = bDown; }
	/** Call after changing voice settings in the profile. */
	void ApplyVoiceSettings();

	EMRServerState GetState() const { return State; }
	bool IsOnline() const { return State == EMRServerState::Online; }
	bool IsBusy() const { return State == EMRServerState::Connecting || State == EMRServerState::LoggingIn || State == EMRServerState::Updating || State == EMRServerState::Returning; }
	/** The connection dropped and the game is on its way back to where you were. */
	bool IsReturning() const { return Back.IsSet(); }
#if WITH_EDITOR
	void CutLink(bool bCut) { if (Link) Link->bCut = bCut; }
#endif
	FText GetStatusText() const { return StatusText; }
	FText GetErrorText() const { return ErrorText; }
	const TArray<FMRChatLine>& GetChat() const { return Chat; }
	const TMap<uint16, FMRServerRider>& GetRiders() const { return Riders; }
	const FString& GetMyName() const { return MyName; }
	bool IsOp() const { return bOp; }
	const FString& GetServerName() const { return ServerName; }
	const FString& GetMotd() const { return Motd; }
	FString RiderCount() const;
	uint32 Freestyle=0;
	uint32 TopStyle() const
	{
		uint32 Best=Freestyle;
		for(const auto& Pair : Riders) Best=FMath::Max(Best,Pair.Value.Freestyle);
		return Best;
	}
	int32 GetPingMs() const { return PingMs; }
	bool IsTransmitting() const { return bTransmitting; }

	bool IsRiderTalking(const FMRServerRider& R) const { return FPlatformTime::Seconds() - R.LastVoiceTime < 0.35; }
	FString GetFingerprint() const;
	/** True once, right after a successful login (the menu closes itself). */
	bool ConsumeJustJoined() { const bool b = bJustJoined; bJustJoined = false; return b; }

	// Friends and ride-outs. The server decides everything; these only ask and remember its answers.
	bool HasFriends() const { return IsOnline() && bSocialReady; }
	/** Online for a while without a friends list: an older server. */
	bool LacksFriends() const { return IsOnline() && !bSocialReady && FPlatformTime::Seconds() - OnlineSince > 6.0; }
	const TArray<FMRFriend>& GetFriends() const { return Friends; }
	EMRRelation RelationWith(const FString& Name) const;
	int32 WaitingRequests() const;
	const FMRRideOut& GetRideOut() const { return RideOut; }
	const TArray<FMRRideOut>& GetInvites() const { return Invites; }
	void Social(uint8 Action, const FString& Name);
	void ShareMeetingPoint(const FVector2D& Point, const FString& Label);
	void AnswerInvite(uint32 Id, bool bAccept);
	void LeaveRideOut();
	/** The next message to show the player, if any. */
	bool TakeNotice(FString& Out);
	/** Set once, when you have just accepted an invitation. */
	bool TakeMeetingPoint(FVector2D& Out);

	// Player servers (MRRooms.cpp)
	bool HasRooms() const { return IsOnline() && bRoomsReady; }
	bool LacksRooms() const { return IsOnline() && !bRoomsReady && FPlatformTime::Seconds() - OnlineSince > 6.0; }
	const TArray<FMRRoom>& GetRooms() const { return Rooms; }
	/** Where you are riding now. */
	const FMRRoom& GetRoom() const { return Room; }
	FString GetPlaceName() const { return Room.Id ? Room.Name : ServerName; }
	void AskForRooms();
	/** Opens your server, or changes it. Signs in first when that is still needed. */
	void HostRoom(const FString& Name, const FString& Password, int32 Most, uint8 Mode);
	void JoinRoom(uint32 Id, const FString& Password);
	/** Goes to the server's own place for a game type, signing in first when that is still needed. */
	void PlayOnline(uint8 Mode);
	bool IsGoingOnline() const { return WantedMode != 0; }
	void LeaveRoom();
	void CloseRoom();
	void KickFromRoom(const FString& Name);
	void SetRoomSky(int32 Weather, float Hours);
	bool ConsumeJustMoved() { const bool b = bJustMoved; bJustMoved = false; return b; }
	bool WasRefused() const { return bRoomSaidNo; }

	// Heroes & Villains with other riders (MRFights.cpp)
	bool MayFight() const { return HasRooms() && Room.Id && Room.Mode == 1; }
	uint16 GetMyId() const { return MyId; }
	int32 GetFightScore(int32 Side) const { return FightScore[Side & 1]; }
	TArray<FMRFightEvent> TakeFightEvents() { return MoveTemp(FightEvents); }
	void EnterFight(int32 HeroId);
	void LeaveFight();
	void SendFightPose(const FMRFightPose& P);
	void SendFightPower(int32 Power, const FVector& At, const FRotator& Aim);
	void SendFightHit(uint16 Target, float Damage, const FVector& Point, const FVector& Push);
	void SendFightDown(uint16 By);

	// Drive By with other riders (MRDuels.cpp)
	bool InDriveBy() const { return HasRooms() && Room.Id && Room.Mode == 2; }
	const FMRDriveRider& GetMyDrive() const { return MyDrive; }
	int32 GetDrivePlace() const { return DrivePlace; }
	bool IsDriveOver() const { return bDriveOver; }
	/** Seconds a hit has slowed you for since the last call. */
	float TakeDriveSlow() { const float T = DriveSlow; DriveSlow = 0.f; return T; }
	TArray<FMRDriveEvent> TakeDriveEvents() { return MoveTemp(DriveEvents); }
	void SendDriveShot(int32 Tool, int32 Parts, const FRotator& Aim, const TArray<uint16>& At);

	// Update download
	int64 GetUpdateReceived() const { return UpdReceivedBytes; }
	int64 GetUpdateSize() const { return UpdSize; }
	const FString& GetUpdateVersion() const { return UpdVersion; }
	double GetUpdateRate() const { return UpdRate; }
	bool IsVerifyingUpdate() const { return bUpdVerifying; }

private:
	bool Tick(float DeltaTime);
	void OnLinkUp();
	void HandleMessage(const std::vector<uint8_t>& M);
	void Fail(const FText& Why);
	void LoseLink(const FText& Why);
	void TryAgain();
	void ResetSession();
	void AddChat(uint8 Kind, const FString& From, const FString& Text);
	UMRSaveGame* Profile() const;
	AMRRideVehicle* LocalVehicle() const;
	void SendLook();
	struct FTravel { FVector2D Site; float Yaw; double Until; };
	TOptional<FTravel> Travel;
	void HandleSocial(MRNet::FReader& R);
	void HandleRoom(MRNet::FReader& R);
	void ForgetRooms();
	void HandleFight(MRNet::FReader& R);
	TArray<FMRFightEvent> FightEvents;
	int32 FightScore[2] = {};
	void HandleDrive(MRNet::FReader& R);
	void ForgetDrive();
	void FindWantedPlace();
	TArray<FMRDriveEvent> DriveEvents;
	FMRDriveRider MyDrive;
	int32 DrivePlace = 0;
	bool bDriveOver = false;
	float DriveSlow = 0.f;
	uint8 WantedMode = 0;       // the game type you asked to play
	void RestoreSky();
	void SetRelation(const FString& Name, EMRRelation Relation, bool bOnline);
	void UpdateRiders();
	void DestroyRider(FMRServerRider& R);
	void TickVoice(double Now);
	void PlayVoice(FMRServerRider& R, const uint8_t* Data, int32 Len);
	void StopVoice();
	void CheckOffer(MRNet::FReader& Reader);
	uint64 UpdateGeneration = 0;
	double UpdateRequestUntil = 0, LastChunkTime = 0;
	bool bCheckingOffer = false;
	void StartDownload(const FString& Version, uint32 Build, uint64 Size, const uint8_t* Sha, uint32 ChunkSize);
	void TickDownload(double Now);
	void OnChunk(uint32 Index, const uint8_t* Data, int32 Len);
	void FinishDownload();
	void CloseDownload(bool bDelete);
	void LoadSavedLogin();
	void SaveLogin(const FString& User, const FString& Token);

	FTSTicker::FDelegateHandle TickHandle;
	TUniquePtr<MRNet::FServerLink> Link;
	EMRServerState State = EMRServerState::Offline;
	FText StatusText, ErrorText;
	FString Host;
	int32 Port = 0;

	// login
	EMRLoginMode PendingMode = EMRLoginMode::Saved;
	FString PendingUser, PendingSecret;
	bool bRemember = true;
	FString SavedUser, SavedToken, SavedAddress;
	bool bKeyMismatch = false, bTrustNextKey = false, bNeedLoginForm = false, bJustJoined = false;
	FString PendingKeyHex;

	// session
	uint16 MyId = 0;
	FString MyName, ServerName, Motd;
	bool bOp = false;
	int32 MaxPlayers = 0;
	uint8 SentStyle=0;
	double NextStyle=0;

	int32 PingMs = 0;
	FString LastLook;
	double LastStateSent = 0.0, LastPing = 0.0;
	TMap<uint16, FMRServerRider> Riders;
	TArray<FMRChatLine> Chat;

	// friends (kept sorted by name)
	TArray<FMRFriend> Friends;
	TArray<FMRRideOut> Invites;
	FMRRideOut RideOut;
	TArray<FString> Notices;
	TOptional<FVector2D> NewMeetingPoint;
	bool bSocialReady = false;

	// player servers
	struct FWantedRoom { FString Name, Password; int32 Most = 0; uint8 Mode = 0; };
	struct FSky { EMRWeather Weather; float Hours; bool bLocked; };
	TArray<FMRRoom> Rooms, IncomingRooms;
	FMRRoom Room;
	TOptional<FWantedRoom> WantedRoom; // open this one once signed in
	TOptional<FSky> SkyBefore;         // your own weather, for when you come back
	bool bRoomsReady = false, bJustMoved = false, bRoomSaidNo = false;
	double RoomsAsked = 0.0;

	// After a dropped connection. All of it is only ever in memory.
	struct FBack
	{
		FMRRoom Room;      // the player server you were on; Id 0 is the main one
		FString Password, Place;
		int32 Tries = 0;
		double At = 0.0;    // the next try
		double Until = 0.0; // how long to keep looking for that server
	};
	TOptional<FBack> Back;
	FString SessionUser, SessionToken;  // this session's login, also when it is not kept on the PC
	FString RoomPassword, TriedPassword;
	TOptional<FString> MyRoomPassword;  // of the server you opened, to open it again if the relay restarted
	double OnlineSince = 0.0;

	// voice
	TSharedPtr<IVoiceCapture> VoiceCapture;
	TSharedPtr<IVoiceEncoder> VoiceEncoder;
	TArray<uint8> MicPcm;
	uint16 VoiceSeq = 0;
	bool bPushToTalk = false, bTransmitting = false;
	double LastLoudTime = -100.0;
	UPROPERTY(Transient) TMap<int32, TObjectPtr<UAudioComponent>> VoiceComps;
	UPROPERTY(Transient) TMap<int32, TObjectPtr<USoundWaveProcedural>> VoiceWaves;

	// update
	FString UpdVersion, UpdPath;
	uint32 UpdBuild = 0, UpdChunk = 1024, UpdChunks = 0, UpdHave = 0, UpdNextReq = 0;
	int64 UpdSize = 0, UpdReceivedBytes = 0;
	uint8 UpdSha[32] = {};
	TBitArray<> UpdGot;
	TMap<uint32, double> UpdOutstanding;
	double UpdWindow = 64.0, UpdStart = 0.0, UpdRate = 0.0, UpdRateT = 0.0;
	int64 UpdRateBytes = 0;
	bool bUpdVerifying = false;
	TUniquePtr<IFileHandle> UpdFile;
};
