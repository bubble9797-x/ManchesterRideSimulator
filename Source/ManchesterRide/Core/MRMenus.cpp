// What every menu page contains and does. AMRHUD draws it (Core/MRMenuView.cpp). See docs/MENUS.md.
#include "Core/MRPlayerController.h"

#include "ManchesterRide.h"
#include "Core/MRDriveBySave.h"
#include "Core/MRGameInstance.h"
#include "Core/MRGameState.h"
#include "Core/MRHUD.h"
#include "Core/MRModManager.h"
#include "Core/MRSaveGame.h"
#include "Core/MRSaves.h"
#include "Input/MRInputConfig.h"
#include "Net/MRNetworkSettings.h"
#include "Sim/Heroes.h"
#include "Sim/Tuning.h"
#include "Net/MRServerClient.h"
#include "Vehicles/MRRideVehicle.h"
#include "Vehicles/MRStunts.h"
#include "Vehicles/MRVehicleLibrary.h"
#include "World/MRDriveByArena.h"
#include "World/MRGarage.h"
#include "World/MRGeoWorld.h"
#include "World/MRHeroMatch.h"
#include "World/MRMapData.h"
#include "World/MRPhotoLayer.h"
#include "World/MRRouter.h"
#include "World/MRServiceStops.h"
#include "World/MRWorldEnvironment.h"
#include "HAL/PlatformApplicationMisc.h"
#include "InputActionValue.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetSystemLibrary.h"

namespace
{
	const FLinearColor BikePalette[] = {
		FLinearColor(0.75f, 0.06f, 0.06f), FLinearColor(0.04f, 0.10f, 0.40f), FLinearColor(0.05f, 0.35f, 0.08f),
		FLinearColor(0.85f, 0.65f, 0.02f), FLinearColor(0.90f, 0.30f, 0.02f), FLinearColor(0.90f, 0.90f, 0.90f),
		FLinearColor(0.02f, 0.02f, 0.02f), FLinearColor(0.30f, 0.30f, 0.32f), FLinearColor(0.30f, 0.05f, 0.45f),
		FLinearColor(0.02f, 0.40f, 0.40f), FLinearColor(0.85f, 0.25f, 0.45f), FLinearColor(0.45f, 0.85f, 0.05f),
	};
	const TCHAR* BikePaletteNames[] = { TEXT("Red"), TEXT("Navy"), TEXT("Racing green"), TEXT("Yellow"), TEXT("Orange"), TEXT("White"),
		TEXT("Black"), TEXT("Gunmetal"), TEXT("Purple"), TEXT("Teal"), TEXT("Pink"), TEXT("Lime") };
	constexpr int32 BikePaletteCount = UE_ARRAY_COUNT(BikePalette);

	int32 NearestBikeColour(const FLinearColor& C)
	{
		int32 Best = 0;
		float BestD = TNumericLimits<float>::Max();
		for (int32 i = 0; i < BikePaletteCount; ++i)
		{
			const float D = FVector(C.R - BikePalette[i].R, C.G - BikePalette[i].G, C.B - BikePalette[i].B).SizeSquared();
			if (D < BestD) { BestD = D; Best = i; }
		}
		return Best;
	}

	/** Cesium ion tokens are about 330 characters and are often copied with line breaks. */
	FString PasteToken()
	{
		FString S;
		FPlatformApplicationMisc::ClipboardPaste(S);
		S.ReplaceInline(TEXT("\r"), TEXT(""));
		S.ReplaceInline(TEXT("\n"), TEXT(""));
		return S.TrimStartAndEnd().Left(4096);
	}

	FString YesNo(bool b) { return b ? TEXT("On") : TEXT("Off"); }
	FString Fixed(float V, int32 Digits = 0) { return FString::Printf(TEXT("%.*f"), Digits, V); }
	FString Distance(double Cm) { return Cm >= 100000. ? FString::Printf(TEXT("%.1f km"), Cm / 100000.) : FString::Printf(TEXT("%.0f m"), Cm / 100.); }

	const TCHAR* const LevelNames[] = { TEXT("Low"), TEXT("Medium"), TEXT("High"), TEXT("Ultra") };

	/** Keys the riding controls always use, so no action may take them. */
	const TCHAR* ReservedKey(const FKey& K)
	{
		if (K == EKeys::A || K == EKeys::D || K == EKeys::Gamepad_LeftX) return TEXT("steering");
		if (K == EKeys::Up || K == EKeys::Down || K == EKeys::Gamepad_LeftY) return TEXT("leaning");
		if (K == EKeys::Gamepad_RightX || K == EKeys::Gamepad_RightY) return TEXT("looking around");
		if (K == EKeys::T || K == EKeys::Slash || K == EKeys::Enter) return TEXT("chat");
		if (K == EKeys::F8) return TEXT("Bluetooth settings");
		return nullptr;
	}
}

bool AMRPlayerController::IsPreviewScreen(EMRMenuScreen S)
{
	switch (S)
	{
	case EMRMenuScreen::Main: case EMRMenuScreen::Garage: case EMRMenuScreen::Rider: case EMRMenuScreen::Customise:
	case EMRMenuScreen::Heroes: case EMRMenuScreen::DriveBy: case EMRMenuScreen::GunBench: case EMRMenuScreen::MyGarage:
	case EMRMenuScreen::Designs: case EMRMenuScreen::Workshop: case EMRMenuScreen::Multiplayer: case EMRMenuScreen::Server: case EMRMenuScreen::ServerLogin:
	case EMRMenuScreen::ServerRegister: case EMRMenuScreen::Voice: case EMRMenuScreen::More: case EMRMenuScreen::Condition:
	case EMRMenuScreen::Host: case EMRMenuScreen::Join: case EMRMenuScreen::Browser: case EMRMenuScreen::Mods:
	case EMRMenuScreen::Friends: case EMRMenuScreen::AddFriend: case EMRMenuScreen::Riders: case EMRMenuScreen::Person: case EMRMenuScreen::RideOuts:
	case EMRMenuScreen::HostRoom: case EMRMenuScreen::RoomPassword:
		return true;
	default: return false;
	}
}

bool AMRPlayerController::IsNetworkScreen(EMRMenuScreen S)
{
	switch (S)
	{
	case EMRMenuScreen::Multiplayer: case EMRMenuScreen::Server: case EMRMenuScreen::Host: case EMRMenuScreen::Join:
	case EMRMenuScreen::Browser: case EMRMenuScreen::ServerLogin: case EMRMenuScreen::ServerRegister: case EMRMenuScreen::Voice:
	case EMRMenuScreen::Friends: case EMRMenuScreen::AddFriend: case EMRMenuScreen::Riders: case EMRMenuScreen::Person:
	case EMRMenuScreen::HostRoom: case EMRMenuScreen::RoomPassword:
		return true;
	default: return false;
	}
}

void AMRPlayerController::RebuildMenu()
{
	Items.Reset(); Hints.Reset(); TabNames.Reset();
	Footer = FText::GetEmpty();
	StatusIcon.Reset(); StatusText.Reset();
	ConfirmHint = TEXT("Select"); BackHint = TEXT("Back");
	UMRSaveGame* P = GetProfile();
	UMRGameInstance* GI = GetMRGameInstance();
	if (!P || !GI) return;
	UMRServerClient* SC = GetServer();
	const UMRNetworkSettings* NS = GetDefault<UMRNetworkSettings>();
	const bool bHost = HasAuthority(); // standalone or listen-server host
	const bool bOnline = SC && SC->IsOnline();
	const bool bSession = GI->IsInMultiplayer();

	auto Add = [this](const FString& Icon, const FString& Label, const FString& Value, TFunction<void()> Confirm, TFunction<void(int32)> Adjust = nullptr) -> FMRMenuItem&
	{
		FMRMenuItem& I = Items.AddDefaulted_GetRef();
		I.Icon = Icon; I.Label = FText::FromString(Label); I.Value = FText::FromString(Value);
		I.OnConfirm = MoveTemp(Confirm); I.OnAdjust = MoveTemp(Adjust);
		return I;
	};
	auto Open = [&](const FString& Icon, const FString& Label, EMRMenuScreen Next, const FString& Help = FString()) -> FMRMenuItem&
	{
		FMRMenuItem& I = Add(Icon, Label, FString(), [this, Next]() { OpenMenu(Next); });
		I.bOpens = true; I.Help = Help;
		return I;
	};
	auto Info = [&](const FString& Label, const FString& Value = FString()) -> FMRMenuItem&
	{
		FMRMenuItem& I = Add(FString(), Label, Value, nullptr);
		I.bEnabled = false;
		return I;
	};
	auto Field = [&](const FString& Label, FString& Target, const FString& Placeholder, int32 MaxLen, bool bPassword = false) -> FMRMenuItem&
	{
		FMRMenuItem& I = Add(FString(), Label, Placeholder, [this]() { MoveSelection(+1); });
		I.EditText = &Target; I.MaxLen = MaxLen; I.bPassword = bPassword;
		return I;
	};
	auto Flag = [&](const FString& Label, bool& Value, const FString& Help = FString(), TFunction<void()> After = nullptr) -> FMRMenuItem&
	{
		bool* Ptr = &Value;
		FMRMenuItem& I = Add(FString(), Label, YesNo(Value), nullptr, [Ptr, After](int32) { *Ptr = !*Ptr; if (After) After(); });
		I.Help = Help;
		return I;
	};
	auto Ratio = [&](const FString& Label, float& Value, float Low, float High, float Step, int32 Digits, const FString& Help = FString(), TFunction<void()> After = nullptr) -> FMRMenuItem&
	{
		float* Ptr = &Value;
		FMRMenuItem& I = Add(FString(), Label, Fixed(Value, Digits), nullptr, [Ptr, Low, High, Step, After](int32 D) { *Ptr = FMath::Clamp(*Ptr + D * Step, Low, High); if (After) After(); });
		I.Help = Help;
		return I;
	};
	auto Volume = [&](const FString& Label, float& Value, float High = 1.f, TFunction<void()> After = nullptr) -> FMRMenuItem&
	{
		float* Ptr = &Value;
		const float Step = High > 1.f ? .1f : .05f;
		return Add(FString(), Label, FString::Printf(TEXT("%d%%"), FMath::RoundToInt(Value * 100.f)), nullptr,
			[Ptr, High, Step, After](int32 D) { *Ptr = FMath::Clamp(*Ptr + D * Step, 0.f, High); if (After) After(); });
	};
	auto Percent = [&](const FString& Label, int32& Value, const FString& Help = FString()) -> FMRMenuItem&
	{
		int32* Ptr = &Value;
		FMRMenuItem& I = Add(FString(), Label, FString::Printf(TEXT("%d%%"), Value), nullptr, [Ptr](int32 D) { *Ptr = FMath::Clamp(*Ptr + 5 * D, 0, 100); });
		I.Help = Help;
		return I;
	};
	auto Choice = [&](const FString& Label, int32& Value, const TArray<FString>& Names, const FString& Help = FString()) -> FMRMenuItem&
	{
		int32* Ptr = &Value;
		const int32 Count = Names.Num();
		FMRMenuItem& I = Add(FString(), Label, Names[FMath::Clamp(Value, 0, Count - 1)], nullptr, [Ptr, Count](int32 D) { *Ptr = (FMath::Clamp(*Ptr, 0, Count - 1) + Count + D) % Count; });
		I.Help = Help;
		return I;
	};
	/** A bike palette colour: arrows step through it, and the swatches beside the preview pick one directly. */
	auto Paint = [&](const FString& Icon, const FString& Label, FLinearColor& Value, TFunction<void()> After) -> FMRMenuItem&
	{
		FLinearColor* Ptr = &Value;
		const int32 Now = NearestBikeColour(Value);
		FMRMenuItem& I = Add(Icon, Label, BikePaletteNames[Now], nullptr, [Ptr, After](int32 D)
		{
			*Ptr = BikePalette[(NearestBikeColour(*Ptr) + D + BikePaletteCount) % BikePaletteCount];
			if (After) After();
		});
		I.Swatches.Append(BikePalette, BikePaletteCount);
		I.Swatch = Now;
		I.OnSwatch = [Ptr, After](int32 N) { if (N >= 0 && N < BikePaletteCount) { *Ptr = BikePalette[N]; if (After) After(); } };
		return I;
	};
	auto Hint = [&](const FKey& Key, const FKey& Pad, const FString& Label, TFunction<void()> Run = nullptr, const FString& Icon = FString())
	{
		Hints.Add({ Key, Pad, Label, MoveTemp(Run), Icon });
	};
	auto TabHint = [&]() { Hint(EKeys::Tab, EKeys::Gamepad_RightShoulder, TEXT("Next section"), [this]() { SelectTab(Tabs.FindRef(Screen) + 1); }); };
	const auto Reapply = [this]() { ApplyProfileToVehicle(); };
	const auto ApplyVoice = [this]() { if (UMRServerClient* S = GetServer()) S->ApplyVoiceSettings(); SaveProfile(); };
	const FString Presence = bOnline ? FString::Printf(TEXT("Online as %s"), *SC->GetMyName()) : SC && SC->IsBusy() ? FString(TEXT("Connecting"))
		: bSession ? FString(GI->IsHosting() ? TEXT("Hosting") : TEXT("In a session")) : FString();
	StatusText = Presence.IsEmpty() ? FString(TEXT("Solo")) : Presence;
	if (IsNetworkScreen(Screen)) { StatusIcon = TEXT("cloud"); if (Presence.IsEmpty()) StatusText = TEXT("Offline"); }
	const int32 Tab = Tabs.FindRef(Screen);

	switch (Screen)
	{
	case EMRMenuScreen::Trainer:
	case EMRMenuScreen::Codes:
	case EMRMenuScreen::Condition:
	case EMRMenuScreen::Phone:
		BuildLocalMenu();
		break;

	case EMRMenuScreen::Friends:
	case EMRMenuScreen::AddFriend:
	case EMRMenuScreen::Riders:
	case EMRMenuScreen::Person:
	case EMRMenuScreen::RideOuts:
		BuildFriendsMenu();
		break;

	case EMRMenuScreen::DriveBy:
		BuildDriveMenu();
		break;

	case EMRMenuScreen::HostRoom:
	case EMRMenuScreen::RoomPassword:
		BuildRooms();
		break;

	case EMRMenuScreen::Main:
	{
		Title = FText::FromString(TEXT("Manchester Ride Simulator"));
		if (const AMRWorldEnvironment* Env = AMRWorldEnvironment::Get(this))
		{
			const int32 Minutes = int32(Env->GetTimeOfDayHours() * 60.f) % 1440;
			StatusText = FString::Printf(TEXT("%s  /  %02d:%02d"), GI->IsTestDistrictSelected() ? TEXT("Test district") : TEXT("Manchester"), Minutes / 60, Minutes % 60);
			StatusIcon = TEXT("cloud");
		}
		Add(TEXT("play"), TEXT("Free roam"), FString(), [this]() { SetSoloDrive(false); SetHeroes(-1); CloseMenu(); });
		{
			FMRMenuItem& D = Open(TEXT("road"), TEXT("Drive By"), EMRMenuScreen::DriveBy, TEXT("Other riders on a server, or waves of drones on your own."));
			D.Extra = bDuel ? SC->GetRoom().Name : bSoloDrive ? FString(TEXT("Solo")) : FString(TEXT("Online or solo"));
			if (HeroMatch) Add(TEXT("star"), TEXT("Leave Heroes & Villains"), FString(), [this]() { SetHeroes(-1); CloseMenu(); }).Extra = HeroMatch->IsOnline() ? SC->GetRoom().Name : FString(TEXT("Solo"));
			else
			{
				FMRMenuItem& H = Open(TEXT("star"), TEXT("Heroes & Villains"), EMRMenuScreen::Heroes, TEXT("Fight three against three in the streets, or other riders on a server for it."));
				H.Extra = IsOfflineSession() ? FString(TEXT("Solo")) : SC && SC->MayFight() ? SC->GetRoom().Name : FString(TEXT("Online or solo"));
			}
		}
		FMRMenuItem& Net = Open(TEXT("users"), TEXT("Multiplayer"), EMRMenuScreen::Multiplayer);
		const int32 Asks = bOnline ? SC->WaitingRequests() + SC->GetInvites().Num() : 0;
		Net.Extra = Asks ? FString::Printf(TEXT("%d waiting"), Asks) : Presence;
		Open(TEXT("map"), TEXT("Map & activities"), EMRMenuScreen::Map);
		Open(TEXT("garage"), TEXT("Garage"), EMRMenuScreen::Garage);
		Open(TEXT("helmet"), TEXT("Rider"), EMRMenuScreen::Rider);
		Open(TEXT("settings"), TEXT("Settings"), EMRMenuScreen::Settings);
		Open(TEXT("more"), TEXT("More"), EMRMenuScreen::More);
		BackHint = TEXT("Resume");
		const UMRInputConfig* C = UMRInputConfig::Get();
		if (GetRules().Phone) Hint(C->GetKeyboardKey("Phone"), C->GetGamepadKey("Phone"), TEXT("Phone"), [this]() { CloseMenu(); OpenPhone(); });
#if SINGLE_PLAYER_OFFLINE
		if (CanPlaySolo()) Hint(C->GetKeyboardKey("Trainer"), C->GetGamepadKey("Trainer"), TEXT("Trainer"), [this]() { OpenMenu(EMRMenuScreen::Trainer); });
#endif
		break;
	}

	case EMRMenuScreen::Map:
	{
		Title = FText::FromString(TEXT("Map & activities"));
		StatusText = TEXT("Greater Manchester");
		const AMRRideVehicle* V = GetVehicle();
		const FVector2D Here = V ? FVector2D(V->GetActorLocation()) : FVector2D::ZeroVector;
		auto Venue = [&](const FString& Icon, const FString& Label, const FString& Short, FVector2D At) -> FMRMenuItem&
		{
			FMRMenuItem& I = Add(Icon, Label, FString(), [this, At]() { SetWaypoint(At); });
			I.Point = At; I.PointName = Short;
			return I;
		};
		Venue(TEXT("flag"), TEXT("Western race circuit"), TEXT("Race circuit"), FVector2D(-3059200, -268800)).bPinned = true;
		Venue(TEXT("park"), TEXT("Eastern dirt & skate park"), TEXT("Dirt park"), FVector2D(2163200, -755200)).bPinned = true;
		FMRMenuItem& Home = Venue(TEXT("home"), TEXT("My garage"), TEXT("My garage"), AMRGarage::Entrance());
		Home.bPinned = Home.bAbove = true;
		if (CanPlaySolo())
		{
			const int32 StopCount = UE_ARRAY_COUNT(MRService::Stops), ClinicCount = UE_ARRAY_COUNT(MRService::Clinics);
			if (ServicePick < 0)
			{
				ServicePick = int32(&MRService::Nearest(Here) - MRService::Stops);
				for (int32 i = 1; i < ClinicCount; ++i)
					if (FVector2D::DistSquared(Here, MRService::Clinics[i]) < FVector2D::DistSquared(Here, MRService::Clinics[ClinicPick])) ClinicPick = i;
			}
			const auto& Stop = MRService::Stops[ServicePick];
			FMRMenuItem& Service = Venue(TEXT("wrench"), TEXT("Service stops"), Stop.Street, Stop.Location);
			Service.Value = FText::FromString(Stop.Street);
			Service.OnAdjust = [this, StopCount](int32 D) { ServicePick = (ServicePick + D + StopCount) % StopCount; };
			FMRMenuItem& Clinic = Venue(TEXT("cross"), TEXT("Clinics"), TEXT("Clinic"), MRService::Clinics[ClinicPick]);
			Clinic.Value = FText::FromString(Distance(FVector2D::Distance(Here, MRService::Clinics[ClinicPick])));
			Clinic.OnAdjust = [this, ClinicCount](int32 D) { ClinicPick = (ClinicPick + D + ClinicCount) % ClinicCount; };
		}
		Open(TEXT("users"), TEXT("Ride-outs"), EMRMenuScreen::RideOuts);
		Add(TEXT("pin"), TEXT("Set waypoint"), FString(), [this]() { SetWaypoint(HubCentre); }).bRule = true;
		if (bHasWaypoint)
		{
			if (GetRules().Travel && !bActivityActive) Add(TEXT("play"), TEXT("Fast travel to waypoint"), FString(), [this]() { TeleportToWaypoint(); });
			Add(TEXT("close"), TEXT("Clear waypoint"), FString(), [this]() { ClearWaypoint(); });
		}
		if (bActivityActive) Add(TEXT("timer"), TEXT("Cancel timed route"), FString(), [this]() { bActivityActive = false; });
		else
		{
			const FString Best = P->BestActivitySeconds > 0 ? FString::Printf(TEXT("Best %.1f s"), P->BestActivitySeconds) : FString();
			Add(TEXT("timer"), TEXT("Timed route"), FString(), [this]()
			{
				if (!bHasWaypoint || !GetVehicle() || FVector2D::Distance(FVector2D(GetVehicle()->GetActorLocation()), Waypoint) <= 10000.f)
				{
					LocalNotice(TEXT("Set a waypoint more than 100 m away first"));
					return;
				}
				ResetTrainer(); ActivityDestination = Waypoint; ActivityStarted = GetWorld()->GetTimeSeconds();
				SetSoloDrive(false); bActivityActive = true; CloseMenu();
			}).Extra = Best;
		}
		ConfirmHint = Items.IsValidIndex(Selected) && Items[Selected].Point.IsSet() ? TEXT("Set waypoint") : TEXT("Select");
		Hint(EKeys::Invalid, EKeys::Gamepad_RightX, TEXT("Pan"), nullptr, TEXT("mouse"));
		Hint(EKeys::MouseScrollUp, EKeys::Gamepad_RightTriggerAxis, TEXT("Zoom"));
		break;
	}

	case EMRMenuScreen::More:
	{
		Title = FText::FromString(TEXT("More"));
		if (!bSession && !bOnline && AMRGeoWorld::HasGeoData())
		{
			if (WorldPick < 0) WorldPick = GI->IsTestDistrictSelected() ? 1 : 0;
			FMRMenuItem& W = Add(TEXT("pin"), TEXT("World"), WorldPick ? TEXT("Test district") : TEXT("Manchester"),
				[this, GI]() { if ((WorldPick == 1) != GI->IsTestDistrictSelected()) GI->OpenWorld(WorldPick == 1); },
				[this](int32) { WorldPick = 1 - WorldPick; });
			W.Help = (WorldPick == 1) != GI->IsTestDistrictSelected() ? TEXT("Press Enter to load this world.") : TEXT("You are here.");
		}
		if (GetRules().Phone) Add(TEXT("phone"), TEXT("Smartphone"), FString(), [this]() { CloseMenu(); OpenPhone(); });
		if (CanPlaySolo())
		{
			Open(TEXT("wrench"), TEXT("Rider condition & repairs"), EMRMenuScreen::Condition);
#if SINGLE_PLAYER_OFFLINE
			Open(TEXT("dumbbell"), TEXT("Offline trainer"), EMRMenuScreen::Trainer);
#endif
		}
		Open(TEXT("map"), TEXT("Mods & custom maps"), EMRMenuScreen::Mods);
		Open(TEXT("star"), TEXT("Credits"), EMRMenuScreen::Credits).bRule = true;
		Add(TEXT("close"), TEXT("Self-destruct"), FString(), [this]() { CloseMenu(); SelfDestruct(); }).Help = TEXT("Blows you up, bike and all. You are back a few seconds later. Or hold K while playing.");
		Add(TEXT("exit"), TEXT("Exit game"), FString(), [this]() { SaveProfile(); UKismetSystemLibrary::QuitGame(this, this, EQuitPreference::Quit, false); });
		break;
	}

	case EMRMenuScreen::Server:
	case EMRMenuScreen::ServerLogin:
	case EMRMenuScreen::ServerRegister:
	{
		if (!SC) break;
		const EMRServerState St = SC->GetState();
		const bool bBusy = SC->IsBusy();
		auto Problem = [&]()
		{
			if (!LocalFormError.IsEmpty()) Info(LocalFormError.ToString()).Extra = TEXT("!");
			else if (St == EMRServerState::Failed && !SC->GetErrorText().IsEmpty()) Info(SC->GetErrorText().ToString()).Extra = TEXT("!");
			else if ((bBusy || St == EMRServerState::Offline) && !SC->GetStatusText().IsEmpty()) Info(SC->GetStatusText().ToString());
		};
		if (Screen == EMRMenuScreen::ServerLogin)
		{
			Title = FText::FromString(TEXT("Log in"));
			Field(TEXT("Name"), LoginName, TEXT("Your account name"), 16);
			Field(TEXT("Password"), LoginPassword, TEXT("Your password"), 64, true);
			Add(FString(), TEXT("Stay logged in on this PC"), YesNo(bRememberLogin), nullptr, [this](int32) { bRememberLogin = !bRememberLogin; });
			if (bBusy) Add(TEXT("close"), TEXT("Cancel"), FString(), [SC]() { SC->Disconnect(); });
			else Add(TEXT("play"), TEXT("Log in and join"), FString(), [this, SC]()
			{
				LocalFormError = FText::GetEmpty();
				if (LoginName.TrimStartAndEnd().IsEmpty() || LoginPassword.IsEmpty()) { LocalFormError = FText::FromString(TEXT("Type your name and password first.")); return; }
				SC->Connect(EMRLoginMode::Password, LoginName, LoginPassword, bRememberLogin);
			});
			Problem();
			FMRMenuItem& Other = Add(TEXT("add"), TEXT("Create an account instead"), FString(), [this]() { RegName = LoginName; Screen = EMRMenuScreen::Server; OpenMenu(EMRMenuScreen::ServerRegister); });
			Other.bRule = Other.bOpens = true;
			break;
		}
		if (Screen == EMRMenuScreen::ServerRegister)
		{
			Title = FText::FromString(TEXT("Create account"));
			Field(TEXT("Name"), RegName, TEXT("3 to 16 letters, numbers or _"), 16);
			Field(TEXT("Password"), RegPassword, TEXT("At least 6 characters"), 64, true);
			Field(TEXT("Password again"), RegPassword2, TEXT("The same again"), 64, true);
			Add(FString(), TEXT("Stay logged in on this PC"), YesNo(bRememberLogin), nullptr, [this](int32) { bRememberLogin = !bRememberLogin; });
			if (bBusy) Add(TEXT("close"), TEXT("Cancel"), FString(), [SC]() { SC->Disconnect(); });
			else Add(TEXT("play"), TEXT("Create account and join"), FString(), [this, SC]()
			{
				LocalFormError = FText::GetEmpty();
				const FString N = RegName.TrimStartAndEnd();
				bool bNameOk = N.Len() >= 3 && N.Len() <= 16;
				for (TCHAR Ch : N) bNameOk = bNameOk && ((FChar::IsAlnum(Ch) && Ch < 128) || Ch == TEXT('_'));
				if (!bNameOk) LocalFormError = FText::FromString(TEXT("Names are 3 to 16 letters, numbers or _ (no spaces)."));
				else if (RegPassword.Len() < 6) LocalFormError = FText::FromString(TEXT("Passwords need at least 6 characters."));
				else if (RegPassword != RegPassword2) LocalFormError = FText::FromString(TEXT("The two passwords are different. Type them again."));
				else SC->Connect(EMRLoginMode::Register, N, RegPassword, bRememberLogin);
			});
			Problem();
			Info(TEXT("Use a password you don't use anywhere else. The server keeps only a scrambled copy, and the connection is encrypted.")).bRule = true;
			break;
		}

		Title = FText::FromString(TEXT("Manchester server"));
		switch (St)
		{
		case EMRServerState::Online:
			Info(TEXT("Server"), SC->GetServerName());
			Info(TEXT("Logged in as"), SC->GetMyName() + (SC->IsOp() ? TEXT("  (operator)") : TEXT("")));
			Info(TEXT("Riders online"), SC->RiderCount());
			Info(TEXT("Ping"), FString::Printf(TEXT("%d ms"), SC->GetPingMs()));
			Add(TEXT("chat"), TEXT("Chat"), FString(), [this]() { CloseMenu(); OpenChat(FString()); }).Help = SC->IsOp() ? TEXT("Press T while riding. Operators: /help lists the commands.") : TEXT("Press T while riding.");
			Open(TEXT("mic"), TEXT("Voice chat"), EMRMenuScreen::Voice);
			Add(TEXT("exit"), TEXT("Leave the server"), FString(), [SC]() { SC->Disconnect(); }).bRule = true;
			Add(TEXT("close"), TEXT("Log out on this PC"), FString(), [SC]() { SC->ForgetSavedLogin(); SC->Disconnect(); });
			break;
		case EMRServerState::Updating:
			Info(FString::Printf(TEXT("The server has game version %s. Downloading it now. When it is done the game closes, updates itself and comes back to the server."), *SC->GetUpdateVersion()));
			Info(TEXT("Downloaded"), SC->IsVerifyingUpdate() ? FString(TEXT("Checking")) : FString::Printf(TEXT("%.0f / %.0f MB"), SC->GetUpdateReceived() / 1048576.0, SC->GetUpdateSize() / 1048576.0));
			if (!SC->IsVerifyingUpdate()) Info(TEXT("Speed"), FString::Printf(TEXT("%.1f MB/s"), SC->GetUpdateRate() / 1048576.0));
			Add(TEXT("close"), TEXT("Cancel"), FString(), [SC]() { SC->Disconnect(); });
			break;
		case EMRServerState::Connecting:
		case EMRServerState::LoggingIn:
		case EMRServerState::Returning:
			Info(SC->GetStatusText().ToString());
			Add(TEXT("close"), TEXT("Cancel"), FString(), [SC]() { SC->Disconnect(); });
			break;
		default:
			if (bSession) Info(TEXT("You are in a hosted or joined session. Leave it first on the Multiplayer page."));
			else
			{
				if (SC->IsKeyMismatch())
					Add(TEXT("check"), TEXT("Trust the server's new key and join"), FString(), [this, SC]()
					{
						SC->TrustNewServerKey();
						if (SC->HasSavedLogin()) SC->Connect(EMRLoginMode::Saved, FString(), FString());
						else OpenMenu(EMRMenuScreen::ServerLogin);
					});
				if (SC->HasSavedLogin())
				{
					Add(TEXT("play"), FString::Printf(TEXT("Join as %s"), *SC->GetSavedUser()), FString(), [SC]() { SC->Connect(EMRLoginMode::Saved, FString(), FString()); });
					Open(TEXT("users"), TEXT("Log in as someone else"), EMRMenuScreen::ServerLogin);
					Add(TEXT("close"), FString::Printf(TEXT("Log out %s on this PC"), *SC->GetSavedUser()), FString(), [SC]() { SC->ForgetSavedLogin(); });
				}
				else
				{
					Open(TEXT("play"), TEXT("Log in"), EMRMenuScreen::ServerLogin);
					Open(TEXT("add"), TEXT("Create an account"), EMRMenuScreen::ServerRegister, TEXT("First time here? It takes a name and a password."));
				}
			}
			Info(TEXT("Address"), SC->GetAddress()).bRule = true;
			Problem();
			break;
		}
		break;
	}

	case EMRMenuScreen::Voice:
	{
		Title = FText::FromString(TEXT("Voice chat"));
		static const TCHAR* Modes[] = { TEXT("Off"), TEXT("Push to talk"), TEXT("Open mic") };
		Add(FString(), TEXT("Microphone"), Modes[FMath::Min<int32>(P->VoiceMode, 2)], nullptr, [P, ApplyVoice](int32 D) { P->VoiceMode = uint8((P->VoiceMode + D + 3) % 3); ApplyVoice(); }).Help = TEXT("Push to talk: hold V.");
		Add(FString(), TEXT("Hear voices from"), P->VoiceRange == 0 ? TEXT("Everyone") : TEXT("Riders near you"), nullptr, [P, ApplyVoice](int32) { P->VoiceRange = P->VoiceRange ? 0 : 1; ApplyVoice(); }).Help = TEXT("Near means within 150 m.");
		Volume(TEXT("Voice volume"), P->VoiceVolume, 2.f, ApplyVoice);
		Volume(TEXT("Microphone volume"), P->MicVolume, 3.f, ApplyVoice);
		if (!bOnline) Info(TEXT("These settings apply on the Manchester server."));
		break;
	}

	case EMRMenuScreen::Multiplayer:
	{
		Title = FText::FromString(TEXT("Multiplayer"));
		auto Social = [&]()
		{
			FMRMenuItem& F = Open(TEXT("star"), TEXT("Friends"), EMRMenuScreen::Friends, bOnline ? TEXT("Friends, requests and blocked riders.") : TEXT("Friends belong to your Manchester server account. Join it to see them."));
			if (const int32 Waiting = bOnline ? SC->WaitingRequests() : 0) F.Extra = Waiting == 1 ? FString(TEXT("1 request")) : FString::Printf(TEXT("%d requests"), Waiting);
			if (!bOnline) return;
			FMRMenuItem& R = Open(TEXT("flag"), TEXT("Ride-outs"), EMRMenuScreen::RideOuts, TEXT("Share a meeting point and invite friends to it."));
			if (const int32 Invites = SC->GetInvites().Num()) R.Extra = Invites == 1 ? FString(TEXT("1 invitation")) : FString::Printf(TEXT("%d invitations"), Invites);
			else if (SC->GetRideOut().Id) R.Extra = SC->GetRideOut().Label;
		};
		if (bSession)
		{
			const AMRGameState* GS = GetWorld()->GetGameState<AMRGameState>();
			if (GS) Info(GS->SessionName, FString::Printf(TEXT("%d / %d riders"), GS->PlayerArray.Num(), GS->MaxPlayers));
			if (bHost)
			{
				Info(TEXT("Listening on UDP port"), FString::FromInt(P->HostPort));
				Add(TEXT("link"), TEXT("Copy invite address"), FString(), [this, P]()
				{
					if (P->PlayitPublicAddress.IsEmpty()) { LocalNotice(TEXT("Set your public address in Host a session first")); return; }
					FPlatformApplicationMisc::ClipboardCopy(*P->PlayitPublicAddress);
					LocalNotice(TEXT("Address copied"));
				}).Help = P->PlayitPublicAddress;
				Add(TEXT("timer"), TEXT("Wheelie competition"), FString(), [this]() { ServerStartCompetition(EMRCompetition::LongestWheelie, 120.f); CloseMenu(); }).Extra = TEXT("2 min");
				Add(TEXT("star"), TEXT("Trick competition"), FString(), [this]() { ServerStartCompetition(EMRCompetition::TrickScore, 180.f); CloseMenu(); }).Extra = TEXT("3 min");
			}
			Social();
			Add(TEXT("exit"), TEXT("Leave session"), FString(), [GI]() { GI->LeaveSession(); });
		}
		else
		{
			Open(TEXT("globe"), TEXT("Manchester server"), EMRMenuScreen::Server, bOnline ? TEXT("You are connected. Chat, voice and leaving are in here.")
				: SC && SC->HasSavedLogin() ? TEXT("Join with your saved login.") : TEXT("Log in or create an account to ride together."));
			FMRMenuItem& Browse = Open(TEXT("list"), TEXT("Server browser"), EMRMenuScreen::Browser, TEXT("Servers other riders are hosting, your favourites and recent ones."));
			if (bOnline && SC->GetRoom().Id) Browse.Extra = SC->GetRoom().Name;
			Open(TEXT("server"), bOnline && SC->GetRoom().bMine ? TEXT("Your server") : TEXT("Host a server"), EMRMenuScreen::HostRoom, TEXT("Open your own server from here. It shows in everyone's server browser."));
			Social();
			const bool bRelay = bOnline || (SC && SC->IsBusy());
			if (!bRelay)
			{
				Open(TEXT("link"), TEXT("Join by address"), EMRMenuScreen::Join, TEXT("Enter an address a friend gave you."));
				const EMRConnectError E = GI->GetLastError();
				if (E == EMRConnectError::Timeout || E == EMRConnectError::Disconnected || E == EMRConnectError::ServerUnavailable)
					Add(TEXT("play"), TEXT("Reconnect"), FString(), [GI]() { GI->Reconnect(); }).Help = GI->GetLastJoinAddress();
			}
			Open(TEXT("mic"), TEXT("Voice chat"), EMRMenuScreen::Voice, TEXT("Microphone, range and volume."));
		}
		if (!GI->GetStatusText().IsEmpty()) Info(GI->GetStatusText().ToString());
		break;
	}

	case EMRMenuScreen::Host:
	{
		Title = FText::FromString(TEXT("Host a session"));
		Field(TEXT("Session name"), P->SessionName, TEXT("Name riders see"), 40);
		Add(FString(), TEXT("UDP port"), FString::FromInt(P->HostPort), nullptr, [P](int32 D) { P->HostPort = FMath::Clamp(P->HostPort + D, 1024, 65535); });
		Add(FString(), TEXT("Most riders"), FString::FromInt(P->HostMaxPlayers), nullptr, [P, NS](int32 D) { P->HostMaxPlayers = FMath::Clamp(P->HostMaxPlayers + D, 2, NS->MaxPlayersCeiling); });
		static const TCHAR* Who[] = { TEXT("Anyone"), TEXT("Password"), TEXT("Named riders") };
		Add(FString(), TEXT("Who can join"), P->HostVisibility == EMRSessionVisibility::Public ? Who[0] : P->HostVisibility == EMRSessionVisibility::Private ? Who[1] : Who[2], nullptr,
			[P](int32 D) { P->HostVisibility = static_cast<EMRSessionVisibility>((static_cast<int32>(P->HostVisibility) + D + 3) % 3); });
		Field(TEXT("Password"), P->HostPassword, TEXT("None"), 64, true);
		FMRMenuItem& Name = Field(TEXT("Add a named rider"), AllowDraft, TEXT("Player name"), 24);
		Name.OnConfirm = [this, P]()
		{
			const FString N = AllowDraft.TrimStartAndEnd();
			if (N.IsEmpty()) { MoveSelection(+1); return; }
			P->FriendsList.AddUnique(N);
			AllowDraft.Reset();
			SaveProfile();
		};
		Name.Help = TEXT("Used when only named riders can join. Press Enter to add.");
		for (const FString& N : P->FriendsList)
			Add(TEXT("close"), N, FString(), [this, P, N]() { P->FriendsList.Remove(N); SaveProfile(); }).Help = TEXT("Press Enter to remove this name.");
		Field(TEXT("Public address"), P->PlayitPublicAddress, TEXT("From your Playit dashboard"), 200);
		Add(TEXT("play"), TEXT("Start hosting"), FString(), [this, GI]() { SaveProfile(); CloseMenu(); GI->HostSession(); }).bRule = true;
		Info(FString::Printf(TEXT("Playit.gg: run its agent, add a UDP tunnel to local port %d, then share the tunnel address."), P->HostPort));
		break;
	}

	case EMRMenuScreen::Join:
		Title = FText::FromString(TEXT("Join by address"));
		Field(TEXT("Address"), JoinAddressDraft, TEXT("name.gl.at.ply.gg:12345"), 200);
		Field(TEXT("Password"), JoinPasswordDraft, TEXT("None"), 64, true);
		Add(TEXT("play"), TEXT("Connect"), FString(), [this, GI]() { GI->JoinByAddress(JoinAddressDraft.TrimStartAndEnd(), JoinPasswordDraft); });
		Add(TEXT("star"), TEXT("Add to favourites"), FString(), [this, P]()
		{
			FString H; int32 Port;
			const FString Address = JoinAddressDraft.TrimStartAndEnd();
			if (!UMRGameInstance::ParseAddress(Address, H, Port)) { LocalNotice(TEXT("Type a valid address first")); return; }
			if (P->Favourites.ContainsByPredicate([&](const FMRServerEntry& E) { return E.Address == Address; })) { LocalNotice(TEXT("Already a favourite")); return; }
			FMRServerEntry E; E.Address = Address; E.Name = Address; P->Favourites.Add(E);
			SaveProfile();
			LocalNotice(TEXT("Added to favourites"));
		});
		if (GI->IsJoining() || !GI->GetStatusText().IsEmpty()) Info(GI->GetStatusText().ToString());
		break;

	case EMRMenuScreen::Browser:
	{
		Title = FText::FromString(TEXT("Server browser"));
		const bool bFavourites = Tab == 1;
		TabNames = { TEXT("Servers"), TEXT("Favourites"), TEXT("Recent") };
		TabHint();
		if (Tab == 0) { BuildRooms(); break; }
		if (bOnline || (SC && SC->IsBusy())) { Info(TEXT("Leave the Manchester server to join one of these.")); break; }
		if (bFavourites)
		{
			for (const FMRServerEntry& E : P->Favourites)
				Add(TEXT("star"), E.Name, FString(), [this, GI, Addr = E.Address]() { GI->JoinByAddress(Addr, JoinPasswordDraft); });
			if (P->Favourites.IsEmpty()) Info(TEXT("No favourites yet. Add one from Join by address or from Recent."));
		}
		else
		{
			for (const FMRServerEntry& E : P->RecentServers)
				Add(TEXT("timer"), E.Address, FText::AsDate(E.LastJoined).ToString(), [this, GI, Addr = E.Address]() { GI->JoinByAddress(Addr, JoinPasswordDraft); });
			if (P->RecentServers.IsEmpty()) Info(TEXT("Sessions you join by address appear here."));
		}
		if ((bFavourites ? P->Favourites : P->RecentServers).Num())
		{
			ConfirmHint = TEXT("Join");
			Hint(EKeys::Delete, EKeys::Gamepad_FaceButton_Top, bFavourites ? TEXT("Remove") : TEXT("Favourite"), [this, P, bFavourites]()
			{
				if (bFavourites) { if (P->Favourites.IsValidIndex(Selected)) P->Favourites.RemoveAt(Selected); }
				else if (P->RecentServers.IsValidIndex(Selected))
				{
					const FString Addr = P->RecentServers[Selected].Address;
					if (!P->Favourites.ContainsByPredicate([&](const FMRServerEntry& E) { return E.Address == Addr; }))
					{
						FMRServerEntry E; E.Address = Addr; E.Name = Addr; P->Favourites.Add(E);
						LocalNotice(TEXT("Added to favourites"));
					}
				}
				SaveProfile();
			});
		}
		break;
	}

	case EMRMenuScreen::Garage:
	{
		Title = FText::FromString(TEXT("Garage"));
		StatusText = TEXT("All vehicles free"); StatusIcon.Reset();
		FMRMenuItem& Search = Add(TEXT("search"), FString(), TEXT("Search brand or model"), [this]() { if (Items.Num() > 1) MoveSelection(1); });
		Search.EditText = &GarageQuery;
		Search.MaxLen = 40;
		Search.OnEdit = [this]() { RebuildMenu(); };
		auto Normal = [](FString Str)
		{
			FString Out;
			for (TCHAR Ch : Str.ToLower()) if (FChar::IsAlnum(Ch)) Out.AppendChar(Ch);
			return Out;
		};
		struct FEntry { FName Id; FString Name, Key, Alias; };
		static const TArray<FEntry> Index = [Normal]()
		{
			TArray<FEntry> Rows;
			for (const auto& Bike : UMRVehicleLibrary::GetAllVehicles())
			{
				const FString Name = Bike.DisplayName.ToString();
				Rows.Add(FEntry{ Bike.Id, Name, Normal(Name), Normal(Bike.Id.ToString()) });
			}
			Rows.Sort([](const FEntry& A, const FEntry& B) { return A.Key < B.Key; });
			return Rows;
		}();
		Hint(EKeys::Invalid, EKeys::Gamepad_RightX, TEXT("Drag to rotate"), nullptr, TEXT("mouse"));
		const FString Query = Normal(GarageQuery);
		if (!Query.IsEmpty())
		{
			int32 Count = 0;
			for (int32 Pass = 0; Pass < 2; ++Pass) for (const auto& Row : Index)
			{
				if (Row.Key.StartsWith(Query) != (Pass == 0) || (!Row.Key.Contains(Query) && !Row.Alias.Contains(Query))) continue;
				++Count;
				Add(FString(), Row.Name, FString(), [this, BikeId = Row.Id]() { GarageVehicle = BikeId; GarageQuery.Reset(); Selected = 3; }).bOpens = true;
			}
			StatusText = Count == 1 ? FString(TEXT("1 match")) : FString::Printf(TEXT("%d matches"), Count);
			if (!Count) Info(TEXT("No matches. Try a shorter name."));
			BackHint = TEXT("Clear search");
			break;
		}
		FMRVehicleInfo VI;
		UMRVehicleLibrary::GetVehicleInfo(GarageVehicle, VI);
		Add(FString(), TEXT("Category"), VI.Category.ToString(), nullptr, [this](int32 D) { GarageVehicle = UMRVehicleLibrary::CycleCategory(GarageVehicle, D); });
		Add(FString(), TEXT("Vehicle"), VI.DisplayName.ToString(), nullptr, [this](int32 D) { int32 I, N; GarageVehicle = UMRVehicleLibrary::CycleWithinCategory(GarageVehicle, D, I, N); });
		FMRMenuItem& Ride = Add(TEXT("play"), TEXT("Ride this vehicle"), FString(), [this, P]()
		{
			P->VehicleId = GarageVehicle;
			if (const FLinearColor* Saved = P->PaintPerVehicle.Find(GarageVehicle)) { P->PaintColor = *Saved; P->FrameColor = *Saved; }
			ApplyCustomisation(true);
			CloseMenu();
		});
		Ride.Help = GarageVehicle == P->VehicleId ? FString() : FString(TEXT("The picture shows the vehicle you are riding now."));
		Ride.PointName = TEXT("Frame");
		Ride.Swatches.Append(BikePalette, BikePaletteCount);
		Ride.Swatch = NearestBikeColour(P->FrameColor);
		Ride.OnSwatch = [this, P](int32 N)
		{
			if (N < 0 || N >= BikePaletteCount) return;
			P->FrameColor = P->PaintColor = BikePalette[N];
			if (AMRRideVehicle* V = GetVehicle()) V->PreviewBikeColours(P->FrameColor, P->RimColor, P->PlasticColor);
		};
		Open(TEXT("tune"), TEXT("Customise bike"), EMRMenuScreen::Customise).bRule = true;
		Open(TEXT("wrench"), TEXT("Workshop"), EMRMenuScreen::Workshop, TEXT("Speed, jumps, grip, brakes and electric conversion kits for the vehicle you are riding."));
		Open(TEXT("layers"), TEXT("Saved designs"), EMRMenuScreen::Designs);
		Open(TEXT("helmet"), TEXT("Edit rider"), EMRMenuScreen::Rider);
		Open(TEXT("home"), TEXT("My garage"), EMRMenuScreen::MyGarage, TEXT("Your own building on Faraday Street: what stands in it, and the way there."));
		Info(FString::Printf(TEXT("%s  /  %.0f kg with rider  /  limited to %.0f mph"), *VI.Powertrain.ToString(), VI.MassKg, VI.GovernedTopSpeedMph)).bRule = true;
		Info(VI.Description.ToString());
		break;
	}

	case EMRMenuScreen::Customise:
	{
		Title = FText::FromString(TEXT("Customise bike"));
		StatusText = TEXT("Live preview"); StatusIcon.Reset();
		const auto Show = [this, P]() { if (AMRRideVehicle* V = GetVehicle()) V->PreviewBikeColours(P->FrameColor, P->RimColor, P->PlasticColor); };
		Paint(FString(), TEXT("Frame colour"), P->FrameColor, [P, Show]() { P->PaintColor = P->FrameColor; Show(); });
		Paint(FString(), TEXT("Rim colour"), P->RimColor, Show);
		Paint(FString(), TEXT("Plastic colour"), P->PlasticColor, Show);
		Paint(FString(), TEXT("Paint"), P->PaintColor, nullptr).Help = TEXT("Applied the next time you choose Ride this vehicle.");
		static const TCHAR* Guards[] = { TEXT("Solid"), TEXT("Bands"), TEXT("Slashes") };
		Add(FString(), TEXT("Rear guard"), Guards[FMath::Clamp(P->GuardPattern, 0, 2)], nullptr, [P](int32 D) { P->GuardPattern = (P->GuardPattern + D + 3) % 3; });
		Add(FString(), TEXT("Sticker style"), FString::Printf(TEXT("Style %d"), P->StickerStyle + 1), nullptr, [P](int32 D) { P->StickerStyle = static_cast<uint8>((P->StickerStyle + D + 4) % 4); });
		Volume(TEXT("Sticker position"), P->StickerPosition);
		Field(TEXT("Number plate"), P->NumberPlate, TEXT("Up to 8 characters"), 8);
		Hint(EKeys::Invalid, EKeys::Gamepad_RightX, TEXT("Drag to rotate"), nullptr, TEXT("mouse"));
		break;
	}

	case EMRMenuScreen::MyGarage: BuildMyGarage(); break;

	case EMRMenuScreen::Heroes:
	{
		Title = FText::FromString(TEXT("Heroes & Villains"));
		const bool bRiders = SC && SC->MayFight();
		StatusText = bRiders ? FString::Printf(TEXT("%s  /  first to %d"), *SC->GetRoom().Name, MRHero::WinScore) : FString::Printf(TEXT("Three against three  /  first to %d"), MRHero::WinScore);
		ConfirmHint = TEXT("Fight");
		for (int32 I = 0; I < MRHero::Count; ++I)
		{
			const MRHero::FHero& H = MRHero::Hero(I);
			FMRMenuItem& Row = Add(H.Villain ? TEXT("block") : TEXT("star"), UTF8_TO_TCHAR(H.Name), UTF8_TO_TCHAR(H.Title), [this, I]() { if (SetHeroes(I)) CloseMenu(); });
			Row.bRule = I == MRHero::PerSide;
			Row.Help = FString::Printf(TEXT("%s: %s Powers: %s, %s and %s."), H.Villain ? TEXT("Villain") : TEXT("Hero"), UTF8_TO_TCHAR(H.About), UTF8_TO_TCHAR(H.Powers[0].Name), UTF8_TO_TCHAR(H.Powers[1].Name), UTF8_TO_TCHAR(H.Powers[2].Name));
		}
		if (!bRiders)
		{
			FMRMenuItem& Net = Add(TEXT("users"), TEXT("Play online"), FString(), [this]() { PlayOnline(1); });
			Net.bRule = true; Net.Help = TEXT("Against other riders on the Manchester server. Choose who to be when you get there.");
		}
		break;
	}

	case EMRMenuScreen::GunBench:
	{
		Title = FText::FromString(TEXT("Gun bench"));
		if (!Arena || !DriveSave) { Info(TEXT("Start Drive By to work on its guns.")); break; }
		if (DriveTool >= MRDrive::ToolCount) DriveTool = 0; // the NPC gun has no parts
		const int32 Gun = DriveTool, Code = Arena->Sim.Mods[Gun];
		StatusText = UTF8_TO_TCHAR(MRDrive::Tool(Gun).Hint);
		Add(FString(), TEXT("Gun"), UTF8_TO_TCHAR(MRDrive::Tool(Gun).Name), nullptr, [this](int32 D) { DriveTool = Arena->Sim.Cycle(DriveTool, D, DriveSave->Career); }).Help = bDuel ? TEXT("Online, every gun is open to everyone.") : TEXT("Guns unlock with points from solo runs.");
		auto Set = [this, Gun](int32 New)
		{
			DriveSave->GunParts.SetNumZeroed(MRDrive::ToolCount);
			Arena->Sim.Mods[Gun] = DriveSave->GunParts[Gun] = New;
			MRSaves::Save(DriveSave, UMRDriveBySave::SlotName);
		};
		for (int32 Slot = 0; Slot < MRDrive::GunSlots; ++Slot)
		{
			const int32 Part = MRDrive::PartOf(Code, Slot);
			FMRMenuItem& Row = Add(FString(), UTF8_TO_TCHAR(MRDrive::SlotName(Slot)), UTF8_TO_TCHAR(MRDrive::PartName(Slot, Part)), nullptr,
				[Set, Slot, Part, Code](int32 D) { Set(MRDrive::WithPart(Code, Slot, (Part + D + MRDrive::GunParts) % MRDrive::GunParts)); });
			Row.Help = Part ? UTF8_TO_TCHAR(MRDrive::PartHint(Slot, Part)) : TEXT("Three parts to choose from. Each gives something and costs something.");
		}
		if (Code) Add(TEXT("tune"), TEXT("Back to standard"), FString(), [Set]() { Set(0); });
		const MRDrive::FTool Stock = MRDrive::Tool(Gun), Now = MRDrive::Fit(Stock, Code);
		auto Compare = [&](const TCHAR* Label, float New, float Old, const TCHAR* Unit)
		{
			return Info(Label, FMath::IsNearlyEqual(New, Old, .005f) ? FString::Printf(TEXT("%.1f%s"), New, Unit) : FString::Printf(TEXT("%.1f%s, was %.1f"), New, Unit, Old));
		};
		const float Scale = bDuel ? MRDrive::DuelDamage[Gun] / Stock.Damage : 1.f;
		Compare(TEXT("Damage"), bDuel ? FMath::Min(Now.Damage * Scale, MRDrive::DuelMost) : Now.Damage, Stock.Damage * Scale, TEXT(""));
		Items.Last().bRule = true;
		Compare(TEXT("Shots a second"), 1.f / Now.Wait, 1.f / Stock.Wait, TEXT(""));
		Compare(TEXT("Charge for each"), Now.Cost, Stock.Cost, TEXT("%"));
		Compare(TEXT("Range"), Now.Range, Stock.Range, TEXT(" m"));
		break;
	}

	case EMRMenuScreen::Workshop:
	{
		Title = FText::FromString(TEXT("Workshop"));
		AMRRideVehicle* V = GetVehicle();
		const FName Id = V ? V->GetVehicleId() : P->VehicleId;
		const MRSim::FVehicleParams* Stock = UMRVehicleLibrary::FindParams(Id);
		FMRVehicleInfo VI;
		UMRVehicleLibrary::GetVehicleInfo(Id, VI);
		StatusText = VI.DisplayName.ToString(); StatusIcon.Reset();
		if (!Stock) { Info(TEXT("Choose a vehicle in the garage first.")); break; }
		const MRSim::FTune Tune = MRSim::FTune::FromCode(uint32(P->VehicleTune.FindRef(Id)));
		// A finished run belongs to the parts it was ridden with, so parts stay put while one is timed.
		const bool bLocked = GetPlayMode() == MRSim::EPlayMode::TimedRoute;
		auto Fit = [this, P, Id](MRSim::FTune T)
		{
			T.Clean();
			if (T.Code()) P->VehicleTune.Add(Id, int32(T.Code())); else P->VehicleTune.Remove(Id);
			if (AMRRideVehicle* Ride = GetVehicle(); Ride && Ride->GetVehicleId() == Id)
			{
				Ride->SetTune(int32(T.Code()));
				Ride->PreviewBikeColours(P->FrameColor, P->RimColor, P->PlasticColor);
			}
			SaveProfile();
		};
		auto Part = [&](const FString& Label, int MRSim::FTune::* Slot, const TArray<FString>& Names, const FString& Help)
		{
			const int32 Count = Names.Num();
			FMRMenuItem& I = Add(FString(), Label, Names[FMath::Clamp(Tune.*Slot, 0, Count - 1)], nullptr, [Tune, Slot, Count, Fit](int32 D)
			{
				MRSim::FTune T = Tune;
				T.*Slot = (T.*Slot + D + Count) % Count;
				Fit(T);
			});
			I.Help = Help;
			if (bLocked) { I.bEnabled = false; I.Help = TEXT("Finish the timed run first."); }
		};
		using T = MRSim::FTune;
		const bool bPedal = MRSim::CanFitKit(*Stock), bPetrol = Stock->Powertrain.Type == MRSim::EPowertrain::Combustion;
		const TArray<FString> Stage = { TEXT("Standard"), TEXT("Stage 1"), TEXT("Stage 2"), TEXT("Stage 3") };
		if (bPedal)
			Part(TEXT("Conversion kit"), &T::Kit, { TEXT("None"), TEXT("250 W legal"), TEXT("750 W hub"), TEXT("1500 W throttle"), TEXT("5000 W extreme") },
				TEXT("Turns a pedal bike electric. The first two help while you pedal, the last two have a throttle."));
		Part(bPetrol ? TEXT("Engine") : bPedal && !Tune.Kit ? TEXT("Drivetrain") : TEXT("Motor"), &T::Power, Stage, TEXT("More power and a higher top speed."));
		Part(TEXT("Suspension"), &T::Suspension, Stage, TEXT("Firmer and better damped. Lands bigger jumps and hops higher."));
		Part(TEXT("Tyres"), &T::Tyres, Stage, TEXT("More grip in corners, under braking and off the line."));
		Part(TEXT("Brakes"), &T::Brakes, Stage, TEXT("Stops in less distance."));
		Part(TEXT("Lighter parts"), &T::Weight, Stage, TEXT("Takes weight off the vehicle."));
		Part(TEXT("Gearing"), &T::Gearing, { TEXT("Standard"), TEXT("Quick start"), TEXT("Top speed") }, TEXT("Trade pulling power for speed, or the other way round."));
		if (Tune.Code() && !bLocked) Add(TEXT("tune"), TEXT("Back to standard"), FString(), [Fit]() { Fit(MRSim::FTune()); });
		const MRSim::FVehicleParams Now = MRSim::ApplyTune(*Stock, Tune);
		auto Limit = [](const MRSim::FVehicleParams& Q)
		{
			const bool bMotor = Q.Powertrain.Type == MRSim::EPowertrain::ElectricThrottle;
			return FMath::RoundToInt((bMotor ? FMath::Min(Q.TopSpeed, Q.Powertrain.MotorCutoffSpeed) : Q.TopSpeed) * 2.23694f);
		};
		Info(FString::Printf(TEXT("Limited to %d mph  /  standard %d mph"), Limit(Now), Limit(*Stock))).bRule = true;
		Info(FString::Printf(TEXT("%.0f kg with rider  /  lands %.0f%% harder"), Now.Mass, (Now.LandingStrength - 1.f) * 100.f));
		Hint(EKeys::Invalid, EKeys::Gamepad_RightX, TEXT("Drag to rotate"), nullptr, TEXT("mouse"));
		break;
	}

	case EMRMenuScreen::Designs:
		Title = FText::FromString(TEXT("Saved designs"));
		StatusText = TEXT("Live preview"); StatusIcon.Reset();
		Add(TEXT("save"), TEXT("Save this design"), FString(), [this, P]()
		{
			P->SavedFrameColor = P->FrameColor; P->SavedRimColor = P->RimColor; P->SavedPlasticColor = P->PlasticColor;
			P->SavedStickerStyle = P->StickerStyle; P->SavedStickerPosition = P->StickerPosition; P->SavedNumberPlate = P->NumberPlate;
			P->bHasSavedBikeDesign = true;
			SaveProfile();
			LocalNotice(TEXT("Design saved"));
		}).Help = TEXT("Colours, stickers and plate. It replaces the design saved before.");
		if (P->bHasSavedBikeDesign)
		{
			Add(TEXT("layers"), TEXT("Load saved design"), FString(), [this, P]()
			{
				P->FrameColor = P->SavedFrameColor; P->RimColor = P->SavedRimColor; P->PlasticColor = P->SavedPlasticColor;
				P->StickerStyle = P->SavedStickerStyle; P->StickerPosition = P->SavedStickerPosition; P->NumberPlate = P->SavedNumberPlate;
				if (AMRRideVehicle* V = GetVehicle()) V->PreviewBikeColours(P->FrameColor, P->RimColor, P->PlasticColor);
				SaveProfile();
				LocalNotice(TEXT("Design loaded"));
			}).Help = FString::Printf(TEXT("%s frame, %s rims, %s plastics, plate %s"), BikePaletteNames[NearestBikeColour(P->SavedFrameColor)],
				BikePaletteNames[NearestBikeColour(P->SavedRimColor)], BikePaletteNames[NearestBikeColour(P->SavedPlasticColor)], *P->SavedNumberPlate).ToLower();
		}
		else Info(TEXT("You have not saved a design yet."));
		break;

	case EMRMenuScreen::Rider:
	{
		Title = FText::FromString(TEXT("Rider"));
		StatusText = TEXT("Live preview"); StatusIcon.Reset();
		TabNames = { TEXT("Body"), TEXT("Gear"), TEXT("Colours") };
		FMRRiderLook& L = P->RiderLook;
		// Every change previews live on your rider. Save keeps it and shows it to other players. Leaving puts the old look back.
		auto Preview = [this, P]()
		{
			P->RiderLook.Sanitise();
			if (AMRRideVehicle* V = GetVehicle())
			{
				V->PreviewColours(P->PaintColor, P->JacketColor, P->HelmetColor);
				V->SetRiderLook(P->RiderLook);
			}
		};
		auto Pick = [&](const FString& Icon, const FString& Label, uint8& Value, const TArray<FString>& Names) -> FMRMenuItem&
		{
			uint8* Ptr = &Value;
			const int32 Count = Names.Num();
			return Add(Icon, Label, Names.IsValidIndex(Value) ? Names[Value] : FString(), nullptr, [Ptr, Count, Preview](int32 D) { *Ptr = static_cast<uint8>((*Ptr + D + Count) % Count); Preview(); });
		};
		auto Shade = [&](const FString& Icon, const FString& Label, uint8& Value, const TArray<FString>& Names, const TArray<FLinearColor>& Colours)
		{
			uint8* Ptr = &Value;
			FMRMenuItem& I = Pick(Icon, Label, Value, Names);
			I.Swatches = Colours; I.Swatch = Value;
			I.OnSwatch = [Ptr, Preview](int32 N) { *Ptr = static_cast<uint8>(N); Preview(); };
		};
		const TArray<FString>& Names = FMRRiderLook::PaletteNames();
		const TArray<FLinearColor>& Colours = FMRRiderLook::Palette();
		if (Tab == 0)
		{
			Pick(TEXT("users"), TEXT("Build"), L.Body, FMRRiderLook::BodyNames());
			Add(TEXT("tune"), TEXT("Height"), FString::Printf(TEXT("%d cm"), L.HeightCm), nullptr, [&L, Preview](int32 D) { L.HeightCm = static_cast<uint8>(FMath::Clamp<int32>(L.HeightCm + D * 2, 150, 200)); Preview(); });
			Shade(FString(), TEXT("Skin tone"), L.SkinTone, FMRRiderLook::SkinToneNames(), FMRRiderLook::SkinTones());
			Pick(FString(), TEXT("Hair"), L.HairStyle, FMRRiderLook::HairStyles());
			Shade(FString(), TEXT("Hair colour"), L.HairColour, FMRRiderLook::HairColourNames(), FMRRiderLook::HairColours());
			Pick(FString(), TEXT("Facial hair"), L.FacialHair, FMRRiderLook::FacialHairNames());
		}
		else if (Tab == 1)
		{
			Pick(TEXT("helmet"), TEXT("Helmet"), L.HelmetStyle, FMRRiderLook::HelmetStyles());
			Shade(TEXT("visor"), TEXT("Visor & goggles"), L.Visor, FMRRiderLook::VisorNames(), FMRRiderLook::VisorColours());
			Pick(TEXT("shirt"), TEXT("Top"), L.TopStyle, FMRRiderLook::TopStyles());
			Shade(TEXT("legs"), TEXT("Trousers"), L.Legs, Names, Colours);
			Shade(TEXT("glove"), TEXT("Gloves"), L.Gloves, Names, Colours);
			Shade(TEXT("shoe"), TEXT("Shoes"), L.Shoes, Names, Colours);
			Pick(TEXT("bag"), TEXT("Bag"), L.Backpack, FMRRiderLook::BackpackNames());
		}
		else
		{
			Paint(TEXT("helmet"), TEXT("Helmet"), P->HelmetColor, Preview);
			Paint(TEXT("shirt"), TEXT("Top"), P->JacketColor, Preview);
			Shade(TEXT("tune"), TEXT("Stripes & trim"), L.Accent, Names, Colours);
		}
		Add(FString(), TEXT("Save rider"), FString(), [this]() { LeaveRider(true); OnMenuBack(FInputActionValue()); }).bRule = true;
		Add(FString(), TEXT("Reset to default"), FString(), [P, Preview]()
		{
			const UMRSaveGame* Fresh = GetDefault<UMRSaveGame>();
			P->RiderLook = FMRRiderLook(); P->JacketColor = Fresh->JacketColor; P->HelmetColor = Fresh->HelmetColor;
			Preview();
		});
		if (bRiderOpen && (RiderBefore.Encode() != L.Encode() || !JacketBefore.Equals(P->JacketColor) || !HelmetBefore.Equals(P->HelmetColor))) BackHint = TEXT("Cancel changes");
		TabHint();
		Hint(EKeys::R, EKeys::Gamepad_FaceButton_Top, TEXT("Randomise"), [P, Preview]() { P->RiderLook = FMRRiderLook::Random(FMath::Rand()); Preview(); });
		Hint(EKeys::Invalid, EKeys::Gamepad_RightX, TEXT("Drag to rotate"), nullptr, TEXT("mouse"));
		break;
	}

	case EMRMenuScreen::Settings:
	{
		Title = FText::FromString(TEXT("Settings"));
		TabNames = { TEXT("Controls"), TEXT("Riding"), TEXT("Graphics"), TEXT("Audio"), TEXT("World"), TEXT("Accessibility"), TEXT("Profile") };
		TabHint();
		Hint(EKeys::Right, EKeys::Gamepad_DPad_Right, TEXT("Change"));
		const auto Rebind = [P]() { UMRInputConfig::Get()->Rebuild(P->KeyBindings, P->bInvertLookY); };
		switch (Tab)
		{
		case 0:
			Open(FString(), TEXT("Key bindings"), EMRMenuScreen::Controls, TEXT("Every action, for keyboard and controller."));
			Ratio(TEXT("Steering sensitivity"), P->SteerSensitivity, .3f, 2.f, .1f, 1, FString(), Reapply);
			Ratio(TEXT("Brake sensitivity"), P->BrakeSensitivity, .3f, 2.f, .1f, 1);
			Ratio(TEXT("Wheelie sensitivity"), P->WheelieSensitivity, .3f, 2.f, .1f, 1, TEXT("How strongly leaning moves the front wheel."));
			Ratio(TEXT("Camera sensitivity"), P->CameraSensitivity, .2f, 3.f, .1f, 1, FString(), Reapply);
			Ratio(TEXT("Stick dead zone"), P->StickDeadZone, 0.f, .4f, .02f, 2, TEXT("Raise it if a controller stick drifts."));
			Flag(TEXT("Invert look"), P->bInvertLookY, FString(), Rebind);
			Flag(TEXT("Controller vibration"), P->bVibration, FString(), [this, P]() { SetDisableHaptics(!P->bVibration); });
			Flag(TEXT("Steering wheel mode"), P->bSteeringWheelMode, TEXT("Smoother steering for a wheel and pedals."), Rebind);
			break;
		case 1:
		{
			static const TCHAR* Assist[] = { TEXT("Casual"), TEXT("Balanced"), TEXT("Realistic") };
			static const TCHAR* AssistHelp[] = { TEXT("Balance help, and no looping out."), TEXT("Some balance help."), TEXT("No help at all.") };
			const int32 A = FMath::Clamp<int32>(P->WheelieAssist, 0, 2);
			Add(FString(), TEXT("Wheelie & stunt assist"), Assist[A], nullptr, [this, P](int32 D) { P->WheelieAssist = static_cast<uint8>(FMath::Clamp<int32>(P->WheelieAssist + D, 0, 2)); ApplyProfileToVehicle(); }).Help = AssistHelp[A];
			Flag(TEXT("Automatic clutch"), P->bAutoClutch, TEXT("Motorbikes only."), Reapply);
			Flag(TEXT("Automatic gears"), P->bAutoShift, FString(), Reapply);
			Flag(TEXT("Landing assist"), P->bLandingAssist, FString(), Reapply);
			Flag(TEXT("ABS on the front wheel"), P->bABS, FString(), Reapply);
			Flag(TEXT("Rider stamina"), P->bStamina, TEXT("Solo riding only."));
			Flag(TEXT("Damage affects handling"), P->bWearEnabled, TEXT("Solo riding only."));
			Ratio(TEXT("Rider recovery speed"), P->RecoveryRate, .25f, 4.f, .25f, 2);
			if (bSoloDrive && DriveSave) Flag(TEXT("Drive By slow motion while focusing"), DriveSave->bSlowFocus);
			break;
		}
		case 2:
		{
			Add(FString(), TEXT("Graphics preset"), UMRGameInstance::GraphicsPresetName(P->GraphicsPreset).ToString(), nullptr,
				[GI, P](int32 D) { GI->ApplyGraphicsPreset(FMath::Clamp(P->GraphicsPreset + D, -1, 4)); }).Help = P->GraphicsPreset == 4 ? TEXT("Adjust individual settings for a custom preset.") : TEXT("Choose Custom to adjust individual settings.");
			if (P->GraphicsPreset == 4)
			{
				auto Level = [&](const FString& Label, int32& Value)
				{
					int32* Ptr = &Value;
					Add(FString(), Label, LevelNames[FMath::Clamp(Value, 0, 3)], nullptr, [GI, Ptr](int32 D) { *Ptr = FMath::Clamp(*Ptr + D, 0, 3); GI->ApplyGraphicsPreset(4); });
				};
				Level(TEXT("Shadow quality"), P->CustomShadows);
				Level(TEXT("Reflections"), P->CustomReflections);
				Level(TEXT("Effects quality"), P->CustomEffects);
				Add(FString(), TEXT("Resolution scale"), FString::Printf(TEXT("%d%%"), P->CustomScale), nullptr, [GI, P](int32 D) { P->CustomScale = FMath::Clamp(P->CustomScale + D * 5, 50, 100); GI->ApplyGraphicsPreset(4); });
			}
			Choice(TEXT("Weather effects"), P->WeatherDetail, { TEXT("Basic"), TEXT("Standard"), TEXT("Detailed") });
			Flag(TEXT("Rain streaks and phone drops"), P->bRainStreaks);
			Ratio(TEXT("Visible damage"), P->DamageEffects, 0.f, 1.f, .1f, 1);
			if (HasDriveGuns() && DriveSave) Ratio(TEXT("Drive By effects"), DriveSave->Effects, 0.f, 1.f, .1f, 1);
			// The photoreal map is a session setting: the host (or a solo player) decides, friends who join follow.
			AMRGameState* PhotoGS = GetWorld()->GetGameState<AMRGameState>();
			if (!AMRPhotoLayer::IsAvailable()) Info(TEXT("Photoreal map"), TEXT("Not in this build")); // packaged games: Cesium is editor only
			else if (!bHost) Info(TEXT("Photoreal map (set by host)"), YesNo(PhotoGS && PhotoGS->bPhotoMap));
			else
			{
				Add(FString(), TEXT("Photoreal map"), YesNo(P->bPhotoMap), nullptr, [P, PhotoGS](int32)
				{
					P->bPhotoMap = !P->bPhotoMap;
					if (PhotoGS) PhotoGS->SetPhotoMap(P->bPhotoMap, P->PhotoMapToken);
				}).Help = P->PhotoMapToken.IsEmpty() ? TEXT("Google 3D tiles. Needs your own Cesium ion token, below.") : TEXT("Google 3D tiles, streamed with your own token.");
				// Only the last four characters are ever shown.
				Add(FString(), TEXT("Cesium ion token"), P->PhotoMapToken.IsEmpty() ? FString(TEXT("Not set")) : FString::Printf(TEXT("Ends in %s"), *P->PhotoMapToken.Right(4)), [this, P, PhotoGS]()
				{
					const FString Tok = PasteToken();
					// Cesium ion tokens are JWTs: three base64url parts starting "eyJ".
					bPhotoTokenPasteFailed = !(Tok.StartsWith(TEXT("eyJ")) && Tok.Len() > 100 && !Tok.Contains(TEXT(" ")));
					if (bPhotoTokenPasteFailed) return;
					P->PhotoMapToken = Tok;
					SaveProfile();
					if (P->bPhotoMap && PhotoGS) PhotoGS->SetPhotoMap(true, Tok);
				}).Help = bPhotoTokenPasteFailed ? TEXT("There is no token on the clipboard. Copy it on ion.cesium.com, then press Enter again.") : TEXT("Copy your token on ion.cesium.com, then press Enter to paste it.");
			}
			break;
		}
		case 3:
			Volume(TEXT("Rain and thunder"), P->RainVolume);
			Volume(TEXT("Radio"), P->RadioVolume);
			Flag(TEXT("Radio from the bike"), P->bBikeSpeaker, TEXT("On: 3D sound from the bike. Off: in the helmet."));
			Flag(TEXT("Radio bulletins"), P->bRadioTalk);
			Choice(TEXT("Helmet sound"), P->HelmetAudio, { TEXT("Off"), TEXT("First person"), TEXT("Always") }, TEXT("Muffles the outside as a helmet does."));
			Add(FString(), TEXT("Microphone"), P->VoiceMode == 0 ? TEXT("Off") : P->VoiceMode == 1 ? TEXT("Push to talk") : TEXT("Open mic"), nullptr, [P, ApplyVoice](int32 D) { P->VoiceMode = uint8((P->VoiceMode + D + 3) % 3); ApplyVoice(); }).Help = TEXT("Push to talk: hold V on the Manchester server.");
			Add(FString(), TEXT("Hear voices from"), P->VoiceRange == 0 ? TEXT("Everyone") : TEXT("Riders near you"), nullptr, [P, ApplyVoice](int32) { P->VoiceRange = P->VoiceRange ? 0 : 1; ApplyVoice(); });
			Volume(TEXT("Voice volume"), P->VoiceVolume, 2.f, ApplyVoice);
			Volume(TEXT("Microphone volume"), P->MicVolume, 3.f, ApplyVoice);
			break;
		case 4:
			if (bHost)
			{
				const AMRWorldEnvironment* Env = AMRWorldEnvironment::Get(this);
				const int32 W = Env ? static_cast<int32>(Env->GetWeather()) : 0;
				const float H = Env ? Env->GetTimeOfDayHours() : 12.f;
				Add(FString(), TEXT("Weather"), Env ? AMRWorldEnvironment::WeatherName(Env->GetWeather()).ToString() : FString(), nullptr, [this, W](int32 D) { ServerSetEnvironment((W + D + 7) % 7, -1.f); });
				Add(FString(), TEXT("Time of day"), FString::Printf(TEXT("%02d:00"), FMath::FloorToInt(H)), nullptr, [this, H](int32 D) { ServerSetEnvironment(-1, FMath::Fmod(FMath::FloorToFloat(H) + D + 24.f, 24.f)); });
			}
			else Info(TEXT("The host sets the weather and time."));
			Flag(TEXT("Traffic"), P->bTraffic, TEXT("Cars, vans and buses in solo riding."));
			if (P->bTraffic) Percent(TEXT("Traffic amount"), P->TrafficPercent, TEXT("Solo riding only."));
			Percent(TEXT("Pedestrians"), P->PedestrianPercent, TEXT("Solo riding only."));
			Choice(TEXT("City trams"), P->TramFrequency, { TEXT("Off"), TEXT("Every 180 s"), TEXT("Every 120 s"), TEXT("Every 75 s") }, TEXT("Solo riding only."));
			break;
		case 5:
		{
			int32* Size = &P->MenuTextSize;
			Add(FString(), TEXT("Menu text size"), FString::Printf(TEXT("%d%%"), P->MenuTextSize), nullptr, [Size](int32 D) { *Size = FMath::Clamp(*Size + D * 10, 80, 140); });
			Flag(TEXT("Menu movement"), P->bMenuMotion, TEXT("Sliding and fading between pages and rows."));
			Choice(TEXT("Lightning flashes"), P->LightningFlash, { TEXT("Off"), TEXT("Soft"), TEXT("Bright") }, TEXT("Off keeps the thunder."));
			Choice(TEXT("Camera effects"), P->CameraEffects, { TEXT("Off"), TEXT("Reduced"), TEXT("Full") }, TEXT("Motion blur, grain and vignette."));
			Flag(TEXT("Blur behind the phone"), P->bPhoneBlur);
			Choice(TEXT("Injuries"), P->Injuries, { TEXT("Off"), TEXT("Blood"), TEXT("Full") }, TEXT("Full shows broken bones and lost limbs after hard crashes."));
			break;
		}
		default:
		{
			FMRMenuItem& Name = Field(TEXT("Player name"), P->PlayerName, TEXT("Your name"), 24);
			Name.OnEdit = [this, P]() { const FString N = P->PlayerName.TrimStartAndEnd(); if (!N.IsEmpty()) SetName(N); };
			Name.Help = TEXT("Used in sessions you host or join. The Manchester server uses your account name.");
			Info(TEXT("Best wheelie"), FString::Printf(TEXT("%.1f m"), P->BestWheelieDistance));
			Info(TEXT("Best trick score"), FString::FromInt(P->BestTrickScore));
			Info(TEXT("Best freestyle score"), FString::FromInt(P->BestStyle));
			Info(TEXT("Best timed route"), P->BestActivitySeconds > 0 ? FString::Printf(TEXT("%.1f s"), P->BestActivitySeconds) : FString(TEXT("None yet")));
			break;
		}
		}
		break;
	}

	case EMRMenuScreen::Controls:
	{
		Title = FText::FromString(TEXT("Controls"));
		StatusIcon = TEXT("settings"); StatusText = TEXT("Settings  /  Controls");
		UMRInputConfig* C = UMRInputConfig::Get();
		const bool bTrainer = CanPlaySolo();
		TabNames = { TEXT("Riding"), TEXT("Tricks & stunts"), TEXT("Camera"), TEXT("Phone & media") };
		if (bTrainer) TabNames.Add(TEXT("Trainer"));
		TabNames.Add(TEXT("Steering wheel"));
		if (HasDriveGuns()) TabNames.Add(TEXT("Drive By"));
		const FString Section = TabNames[FMath::Clamp(Tab, 0, TabNames.Num() - 1)];
		auto SectionOf = [&](const UMRInputConfig::FBindable& B) -> const TCHAR*
		{
			if (B.bCombat) return TEXT("Drive By");
			if (B.Action == C->Trainer) return TEXT("Trainer");
			if (B.Action == C->Handset || B.Action == C->MediaNext || B.Action == C->MediaPause) return TEXT("Phone & media");
			if (B.Action == C->CameraToggle || B.Action == C->Replay || B.Action == C->OpenMap || B.Action == C->PlayerList) return TEXT("Camera");
			if (B.Action == C->StuntWheel || C->Quick.Contains(B.Action)) return TEXT("Tricks & stunts");
			return TEXT("Riding");
		};
		for (const UMRInputConfig::FBindable& B : C->GetBindables())
		{
			if (Section != SectionOf(B)) continue;
			const FName Name = B.Name;
			FMRMenuItem& I = Add(FString(), B.Label.ToString(), FString(), [this, Name]() { BeginRebind(Name); });
			I.bKeys = true;
			if (bAwaitingKey && RebindAction == Name) { I.Value = FText::FromString(TEXT("Press a key or button")); I.Help = TEXT("A keyboard key changes the keyboard column. A button changes the controller column. Esc cancels."); }
			else
			{
				I.Value = FText::FromString(AMRHUD::KeyName(C->GetKeyboardKey(Name)));
				I.Extra = AMRHUD::KeyName(C->GetGamepadKey(Name));
				I.Help = RebindError;
			}
		}
		auto Fixed2 = [&](const FString& Label, const FString& Keyboard, const FString& Pad)
		{
			FMRMenuItem& I = Info(Label, Keyboard);
			I.Extra = Pad; I.bKeys = true;
		};
		ConfirmHint = TEXT("Rebind");
		if (Section == TEXT("Riding"))
		{
			Fixed2(TEXT("Steer"), TEXT("A   D"), TEXT("Left stick"));
			Fixed2(TEXT("Lean back / forward"), TEXT("Down   Up"), TEXT("Left stick"));
			Fixed2(TEXT("Menu"), TEXT("Esc"), TEXT("Menu"));
			Fixed2(TEXT("Chat / talk, on the server"), TEXT("T   V"), FString());
		}
		else if (Section == TEXT("Camera"))
		{
			Fixed2(TEXT("Look around"), TEXT("Mouse"), TEXT("Right stick"));
			Info(TEXT("Free camera and photo mode are in the offline trainer. Move with WASD, Q and E, or the sticks and bumpers. The wheel or D-pad zooms. Enter takes the picture and Esc leaves."));
		}
		else if (Section == TEXT("Phone & media"))
		{
			Fixed2(TEXT("Bluetooth settings"), TEXT("F8"), FString());
			Info(TEXT("Park to open your phone. The media keys also work with the phone closed."));
		}
		else if (Section == TEXT("Trainer"))
			Info(TEXT("Solo only. You can also type a cheat code while riding, or use Enter a code in the trainer."));
		else if (Section == TEXT("Drive By"))
			Info(TEXT("Hold aim, then use the tool. Scroll, or hold the tool wheel, to switch."));
		else if (Section == TEXT("Steering wheel"))
		{
			ConfirmHint = TEXT("Change");
			Flag(TEXT("Steering wheel mode"), P->bSteeringWheelMode, TEXT("Smoother steering for a wheel and pedals."), [P]() { UMRInputConfig::Get()->Rebuild(P->KeyBindings, P->bInvertLookY); });
			Ratio(TEXT("Steering sensitivity"), P->SteerSensitivity, .3f, 2.f, .1f, 1, FString(), Reapply);
			Ratio(TEXT("Dead zone"), P->StickDeadZone, 0.f, .4f, .02f, 2);
			Info(TEXT("The wheel steers as the controller's left stick. Set the pedals under Riding: Throttle and Front brake."));
		}
		else if (Section == TEXT("Tricks & stunts"))
		{
			Flag(TEXT("Freestyle scoring"), P->bFreestyle);
			if (P->TrickSlots.Num() != 6) P->TrickSlots = { 1,2,3,4,5,6 };
			for (int32 i = 0; i < 6; ++i)
			{
				const int32 Id = FMath::Clamp(P->TrickSlots[i], 1, 30);
				Add(FString(), FString::Printf(TEXT("Favourite %d"), i + 1), MRStunts::List[Id].Label, nullptr, [P, i, Id](int32 D) { P->TrickSlots[i] = 1 + (Id - 1 + D + 30) % 30; });
			}
			Info(TEXT("Hold the trick wheel and aim with the mouse or right stick. Release to pick, or tap to cancel. Next changes page. Camera is on pages 1 and 3, and Replay on page 2."));
			for (int32 i = 1; i <= 30; ++i)
			{
				const auto& D = MRStunts::List[i];
				FMRMenuItem& I = Info(D.Label, FString::Printf(TEXT("%s%d"), i <= 10 ? TEXT("") : i <= 20 ? TEXT("Alt + ") : TEXT("Ctrl + Alt + "), i % 10));
				I.Extra = FString::Printf(TEXT("%s, %d pts"), *FString(MRStunts::FitText(D.Fit)), D.Points);
				I.bKeys = true;
			}
		}
		TabHint();
		const bool bArmed = FPlatformTime::Seconds() < ResetArmed;
		Hint(EKeys::Delete, EKeys::Gamepad_FaceButton_Top, bArmed ? TEXT("Press again to reset") : TEXT("Reset defaults"), [this, P]()
		{
			if (FPlatformTime::Seconds() >= ResetArmed) { ResetArmed = FPlatformTime::Seconds() + 4.; return; }
			ResetArmed = 0; RebindError.Reset();
			P->KeyBindings.Reset();
			UMRInputConfig::Get()->Rebuild(P->KeyBindings, P->bInvertLookY);
			ApplyInputContexts();
			SaveProfile();
			LocalNotice(TEXT("All controls are back to their defaults"));
		});
		break;
	}

	case EMRMenuScreen::Mods:
		Title = FText::FromString(TEXT("Mods & custom maps"));
		Info(FMRModManager::GetStatus() + TEXT("."));
		Info(TEXT("Put .pak files in the Mods folder, then restart the game. Custom maps work solo and in private sessions, never on the Manchester server.")).bRule = true;
		Info(TEXT("To build one, use Tools/mods/build_mod.ps1 with UnrealPak."));
		Info(TEXT("To open a map, press the ` key and type: MRMap Mods/YourMap"));
		break;

	case EMRMenuScreen::Credits:
		Title = FText::FromString(TEXT("Credits"));
		Info(TEXT("Manchester Ride Simulator, an open-world riding project"));
		Info(TEXT("Built with Unreal Engine 5"));
		Info(TEXT("Map data \u00A9 OpenStreetMap contributors, available under the ODbL")).bRule = true;
		Info(TEXT("Photo textures: ambientCG.com (CC0 public domain)"));
		Info(TEXT("Terrain: Tilezen Terrain Tiles (AWS Open Data), derived from SRTM / EU-DEM"));
		Info(TEXT("Multiplayer tunnelling: Playit.gg (no affiliation)"));
		Info(TEXT("Vehicle brand and model names are trademarks of their owners, used for identification only. No affiliation or endorsement. Handling figures are modelled on each type, not manufacturer data.")).bRule = true;
		break;

	default: break;
	}

	if (GI->GetLastError() != EMRConnectError::None && (Screen == EMRMenuScreen::Multiplayer || Screen == EMRMenuScreen::Join || Screen == EMRMenuScreen::Browser))
		Info(GI->GetLastErrorText().ToString()).Extra = TEXT("!");
	if (!Items.IsValidIndex(Selected) || !Items[Selected].bEnabled)
	{
		int32 Near = INDEX_NONE;
		for (int32 i = 0; i < Items.Num(); ++i)
			if (Items[i].bEnabled && (Near == INDEX_NONE || FMath::Abs(i - Selected) < FMath::Abs(Near - Selected))) Near = i;
		Selected = Near == INDEX_NONE ? 0 : Near;
	}
}

// ---------------------------------------------------------------------------
// Sections, text and the rider editor
// ---------------------------------------------------------------------------

void AMRPlayerController::SelectTab(int32 Index)
{
	const int32 Count = TabNames.Num();
	if (Count == 0 || bAwaitingKey) return;
	Tabs.Add(Screen, (Index % Count + Count) % Count);
	Selected = 0;
	RebindError.Reset(); ResetArmed = 0;
	RebuildMenu();
}

int32 AMRPlayerController::SwatchRow() const
{
	if (Items.IsValidIndex(Selected) && Items[Selected].Swatches.Num()) return Selected;
	return Screen == EMRMenuScreen::Garage ? Items.IndexOfByPredicate([](const FMRMenuItem& I) { return I.Swatches.Num() > 0; }) : INDEX_NONE;
}

void AMRPlayerController::EditedText()
{
	LocalFormError = FText::GetEmpty();
	if (!Items.IsValidIndex(Selected)) return;
	const TFunction<void()> Edited = Items[Selected].OnEdit; // the call may rebuild Items
	if (Edited) Edited();
}

void AMRPlayerController::LeaveRider(bool bKeep)
{
	if (!bRiderOpen) return;
	bRiderOpen = false;
	UMRSaveGame* P = GetProfile();
	if (!P) return;
	if (bKeep)
	{
		SaveProfile();
		ServerSetRiderLook(P->RiderLook, P->JacketColor, P->HelmetColor);
		return;
	}
	P->RiderLook = RiderBefore; P->JacketColor = JacketBefore; P->HelmetColor = HelmetBefore;
	if (AMRRideVehicle* V = GetVehicle())
	{
		V->PreviewColours(P->PaintColor, P->JacketColor, P->HelmetColor);
		V->PreviewBikeColours(P->FrameColor, P->RimColor, P->PlasticColor);
		V->SetRiderLook(P->RiderLook);
	}
}

// ---------------------------------------------------------------------------
// Rebinding
// ---------------------------------------------------------------------------

void AMRPlayerController::BeginRebind(FName Action)
{
	RebindError.Reset();
	bAwaitingKey = true;
	RebindAction = Action;
}

/** False: the key was refused and RebindError says why. Two actions never end up on one key. */
bool AMRPlayerController::FinishRebind(const FKey& Key)
{
	UMRSaveGame* P = GetProfile();
	UMRInputConfig* C = UMRInputConfig::Get();
	const auto* Mine = C->GetBindables().FindByPredicate([this](const UMRInputConfig::FBindable& B) { return B.Name == RebindAction; });
	if (!P || !Mine) return false;
	const bool bPad = Key.IsGamepadKey();
	if (const TCHAR* Use = ReservedKey(Key))
	{
		RebindError = FString::Printf(TEXT("%s is kept for %s. Choose another."), *AMRHUD::KeyName(Key), Use);
		return false;
	}
	auto Store = [&](FName Action, const FKey& K)
	{
		FMRKeyBinding* B = P->KeyBindings.FindByPredicate([&](const FMRKeyBinding& E) { return E.Action == Action; });
		if (!B) { B = &P->KeyBindings.AddDefaulted_GetRef(); B->Action = Action; }
		(bPad ? B->Gamepad : B->Keyboard) = K;
	};
	const FKey Old = bPad ? C->GetGamepadKey(RebindAction) : C->GetKeyboardKey(RebindAction);
	// Drive By keys sit above the riding keys on purpose, so only actions in the same set can clash.
	for (const auto& Other : C->GetBindables())
	{
		if (Other.Name == RebindAction || Other.bCombat != Mine->bCombat) continue;
		if ((bPad ? C->GetGamepadKey(Other.Name) : C->GetKeyboardKey(Other.Name)) != Key) continue;
		if (!Old.IsValid())
		{
			RebindError = FString::Printf(TEXT("%s is already %s. Change that one first."), *AMRHUD::KeyName(Key), *Other.Label.ToString());
			return false;
		}
		Store(Other.Name, Old);
		LocalNotice(FString::Printf(TEXT("Swapped with %s, now %s"), *Other.Label.ToString(), *AMRHUD::KeyName(Old)));
	}
	Store(RebindAction, Key);
	C->Rebuild(P->KeyBindings, P->bInvertLookY);
	SaveProfile();
	return true;
}

// ---------------------------------------------------------------------------
// Pointer, map and preview movement
// ---------------------------------------------------------------------------

bool AMRPlayerController::MenuPointer(const FKey& K, EInputEvent Event)
{
	const AMRHUD* View = GetHUD<AMRHUD>();
	FVector2D At;
	if (!View || !GetMousePosition(At.X, At.Y)) return false;
	if (Screen == EMRMenuScreen::Map && View->MapArea.bIsValid && View->MapArea.IsInside(At) && Event == IE_Pressed && (K == EKeys::MouseScrollUp || K == EKeys::MouseScrollDown))
	{
		// Zoom about the pointer, so the place under it stays put.
		const FVector2D From = At - View->MapArea.GetCenter();
		const float Before = HubCmPerPixel;
		HubCmPerPixel = FMath::Clamp(HubCmPerPixel * (K == EKeys::MouseScrollUp ? .8f : 1.25f), 40.f, 20000.f);
		HubCentre += From * (Before - HubCmPerPixel);
		return true;
	}
	if (K == EKeys::MouseScrollUp || K == EKeys::MouseScrollDown)
	{
		if (Event == IE_Pressed) MoveSelection(K == EKeys::MouseScrollUp ? -1 : 1);
		return true;
	}
	if (K == EKeys::RightMouseButton && Screen == EMRMenuScreen::Map && Event == IE_Pressed) { ClearWaypoint(); RebuildMenu(); return true; }
	if (K != EKeys::LeftMouseButton) return false;
	if (Event == IE_Released)
	{
		if (bPointerHeld && bPointerMap && !bPointerMoved && View->MapArea.bIsValid)
		{
			SetWaypoint(HubCentre + (At - View->MapArea.GetCenter()) * HubCmPerPixel);
			RebuildMenu();
		}
		bPointerHeld = false;
		return true;
	}
	if (Event != IE_Pressed) return true;
	const FMRMenuHit* Hit = View->HitAt(At);
	if (!Hit)
	{
		bPointerMap = Screen == EMRMenuScreen::Map && View->MapArea.bIsValid && View->MapArea.IsInside(At);
		bPointerHeld = bPointerMap || IsPreviewScreen(Screen);
		bPointerMoved = false;
		PointerAt = PointerFrom = At;
		return true;
	}
	const FMRMenuHit H = *Hit; // actions below may rebuild the page
	switch (H.Part)
	{
	case EMRMenuPart::Tab: SelectTab(H.Index); break;
	case EMRMenuPart::Confirm: OnMenuConfirm(FInputActionValue()); break;
	case EMRMenuPart::Back: OnMenuBack(FInputActionValue()); break;
	case EMRMenuPart::ZoomIn: HubCmPerPixel = FMath::Max(40.f, HubCmPerPixel * .7f); break;
	case EMRMenuPart::ZoomOut: HubCmPerPixel = FMath::Min(20000.f, HubCmPerPixel / .7f); break;
	case EMRMenuPart::Hint:
		if (Hints.IsValidIndex(H.Index) && Hints[H.Index].Run)
		{
			const EMRMenuScreen Before = Screen;
			const TFunction<void()> Run = Hints[H.Index].Run;
			Run();
			if (Screen == Before) RebuildMenu();
		}
		break;
	case EMRMenuPart::Swatch:
		if (const int32 Row = SwatchRow(); Items.IsValidIndex(Row) && Items[Row].OnSwatch)
		{
			const TFunction<void(int32)> Set = Items[Row].OnSwatch;
			Set(H.Index);
			RebuildMenu();
		}
		break;
	default:
		if (!Items.IsValidIndex(H.Index) || !Items[H.Index].bEnabled) break;
		Selected = H.Index;
		if (H.Part == EMRMenuPart::Less) OnMenuLeft(FInputActionValue());
		else if (H.Part == EMRMenuPart::More) OnMenuRight(FInputActionValue());
		else if (!Items[Selected].EditText) OnMenuConfirm(FInputActionValue()); // a click on a text box only puts the cursor there
		break;
	}
	return true;
}

void AMRPlayerController::TickMenu(float DeltaTime)
{
	if (!IsMenuOpen() || Screen == EMRMenuScreen::Phone) return;
	const AMRHUD* View = GetHUD<AMRHUD>();
	FVector2D At;
	const bool bMouse = GetMousePosition(At.X, At.Y);
	const FVector2D Moved = bMouse ? At - PointerAt : FVector2D::ZeroVector;
	if (bMouse && !Moved.IsNearlyZero())
	{
		if (bPointerHeld && !IsInputKeyDown(EKeys::LeftMouseButton)) bPointerHeld = false;
		if (bPointerHeld)
		{
			bPointerMoved |= FVector2D::Distance(At, PointerFrom) > 6.;
			if (bPointerMap && bPointerMoved) HubCentre -= Moved * HubCmPerPixel;
			else if (!bPointerMap && GetVehicle()) GetVehicle()->TurnPreview(Moved.X * .35f, -Moved.Y * .2f);
		}
		else if (View && !bAwaitingKey && !IsEditingText())
		{
			// The row under a moving pointer is the selected one.
			const FMRMenuHit* Hit = View->HitAt(At);
			const bool bRow = Hit && (Hit->Part == EMRMenuPart::Row || Hit->Part == EMRMenuPart::Less || Hit->Part == EMRMenuPart::More);
			if (bRow && Hit->Index != Selected && Items.IsValidIndex(Hit->Index) && Items[Hit->Index].bEnabled && !Items[Hit->Index].EditText)
			{
				Selected = Hit->Index;
				if (Screen == EMRMenuScreen::Map) RebuildMenu();
			}
		}
		PointerAt = At;
	}
	const float X = GetInputAnalogKeyState(EKeys::Gamepad_RightX), Y = GetInputAnalogKeyState(EKeys::Gamepad_RightY);
	const FVector2D Stick(FMath::Abs(X) > .2f ? X : 0.f, FMath::Abs(Y) > .2f ? Y : 0.f);
	if (Screen == EMRMenuScreen::Map)
	{
		HubCentre += FVector2D(Stick.X, -Stick.Y) * HubCmPerPixel * 700.f * DeltaTime;
		const float Zoom = GetInputAnalogKeyState(EKeys::Gamepad_LeftTriggerAxis) - GetInputAnalogKeyState(EKeys::Gamepad_RightTriggerAxis)
			+ (IsInputKeyDown(EKeys::PageDown) || IsInputKeyDown(EKeys::Subtract) ? 1.f : 0.f) - (IsInputKeyDown(EKeys::PageUp) || IsInputKeyDown(EKeys::Add) ? 1.f : 0.f);
		if (FMath::Abs(Zoom) > .1f) HubCmPerPixel = FMath::Clamp(HubCmPerPixel * FMath::Exp(Zoom * 1.6f * DeltaTime), 40.f, 20000.f);
	}
	else if (IsPreviewScreen(Screen) && GetVehicle() && !Stick.IsZero()) GetVehicle()->TurnPreview(Stick.X * 140.f * DeltaTime, Stick.Y * 60.f * DeltaTime);

	// Status, progress and the clock change while a page is open.
	const double Now = FPlatformTime::Seconds();
	if (Now - LastMenuRefresh > .25 && !bAwaitingKey)
	{
		LastMenuRefresh = Now;
		RebuildMenu();
	}
}
