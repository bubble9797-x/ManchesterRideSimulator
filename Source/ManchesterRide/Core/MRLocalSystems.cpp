#include "Core/MRPlayerController.h"
#include "Core/MRGameInstance.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "ProfilingDebugging/CsvProfiler.h"
#include "HAL/PlatformMemory.h"
#include "RHI.h"
#include "Core/MRSaveGame.h"
#include "Input/MRInputConfig.h"
#include "Vehicles/MRPhone.h"
#include "Vehicles/MRVehicleLibrary.h"
#include "Vehicles/MRRideVehicle.h"
#include "World/MRWorldEnvironment.h"
#include "World/MRGeoWorld.h"
#include "World/MRRouter.h"
#include "Sim/TrafficRules.h"
#include "World/MRServiceStops.h"
#include "World/MRLandmarks.h"
#include "World/MRSignals.h"
#include "World/MRDriveByArena.h"
#include "EnhancedInputSubsystems.h"
#include "Core/MRDriveBySave.h"
#include "Sim/RadioSynth.h"
#include "Kismet/GameplayStatics.h"
#include "InputActionValue.h"
#include "UnrealClient.h"
#include "Net/MRServerClient.h"

#if SINGLE_PLAYER_OFFLINE
namespace
{
	const TCHAR* const Commands[]={TEXT("HEALME"),TEXT("FIXBIKE"),TEXT("MANNYRAIN"),TEXT("SLOWTIME"),TEXT("NOTRAFFIC"),TEXT("SUNSHINE"),TEXT("MIDNIGHT")};
	FString Phrase(const UMRSaveGame* P,const TCHAR* Default)
	{
		FString Code=P->SoloCodes.FindRef(Default).TrimStartAndEnd().ToUpper();
		if (Code.Len()<3 || Code.Len()>16) return Default;
		for (TCHAR Ch : Code) if (Ch<'A' || Ch>'Z') return Default;
		return Code;
	}
}
#endif

void AMRPlayerController::LocalNotice(FString Message)
{
	NoticeText=MoveTemp(Message);
	NoticeUntil=FPlatformTime::Seconds()+2.5;
}

void AMRPlayerController::ChangeClock(float Scale)
{
#if SINGLE_PLAYER_OFFLINE
	if (!CanPlaySolo()) return;
	TuneTime=FMath::Clamp(Scale,.1f,2.f);
	UGameplayStatics::SetGlobalTimeDilation(this,TuneTime);
	bTrainerDirty=true;
#endif
}

void AMRPlayerController::ResetTrainer()
{
#if SINGLE_PLAYER_OFFLINE
	if (bFreezeClock) if (auto* Env=AMRWorldEnvironment::Get(this)) Env->SetTimeScale(SavedClockRate);
	ExitFreeCamera();
	if (TuneTime!=1) UGameplayStatics::SetGlobalTimeDilation(this,1);
	TuneGravity=TuneGrip=TuneSpring=TuneMass=TuneTime=TuneJump=TuneWalk=1;
	TuneFov=0;
	bFreezeClock=bInvincible=bIndestructible=bInstant=bNoFall=bHideTraffic=bTrainerDirty=false;
	bDriftMode=bStuntHelp=bInfiniteStamina=false;
	DriveAssist={};
	ShortcutDue=0; PendingShortcut=NAME_None;
	if (auto* V=GetVehicle()) V->LocalRide={};
	Typed.Reset();
#endif
}

void AMRPlayerController::TickLocalSystems(float Dt)
{
	auto* V=GetVehicle();
	auto* P=GetProfile();
	if (ShortcutDue>0)
	{
		if (!V || IsMenuOpen() || bChatOpen || bMapOpen || bWheelVisible || bPlayerListHeld || !CanPlaySolo())
		{
			ShortcutDue=0; PendingShortcut=NAME_None; Typed.Reset();
		}
		else if (FPlatformTime::Seconds()>=ShortcutDue) InvokeSoloShortcut();
	}
	TickRadio(Dt);
	if (auto* Env=AMRWorldEnvironment::Get(this); Env && P)
		Env->SetLocalView(P->LightningFlash,P->CameraEffects,Screen==EMRMenuScreen::Phone && P->bPhoneBlur,
			P->GraphicsPreset>0 && (Screen==EMRMenuScreen::Settings || Screen==EMRMenuScreen::Controls || Screen==EMRMenuScreen::Trainer || Screen==EMRMenuScreen::Codes || Screen==EMRMenuScreen::Credits));
	if (!V || !P || !CanPlaySolo())
	{
		if (bTrainerDirty) ResetTrainer();
		if (V) V->LocalRide={};
		if (Screen==EMRMenuScreen::Trainer || Screen==EMRMenuScreen::Codes || Screen==EMRMenuScreen::Condition) CloseMenu();
		if (V) V->TakeImpact();
		Typed.Reset();
		Stamina={};
		return;
	}
	auto& T=V->LocalRide;
	T.SuppressRecords=bTrainerDirty || !GetRules().Records;
	T.TrackImpacts=!V->IsReplayPlaying();
	for(int32 I=0;I<5;++I) T.Hurt[I]=P->RegionHours.IsValidIndex(I)?MRSim::Soreness(P->RegionHours[I]):0.f;
	T.Walk=1.f;
	const auto Id=V->GetVehicleId();
#if SINGLE_PLAYER_OFFLINE
	T.GravityScale=TuneGravity; T.Grip=TuneGrip; T.Mass=TuneMass; T.Spring=TuneSpring; T.Jump=TuneJump; T.Walk=TuneWalk;
	T.FovOffset=TuneFov; T.NoFall=bNoFall; T.Instant=bInstant;
	T.Drift=bDriftMode; T.StuntHelp=bStuntHelp;
#endif
	TickDiscovery(Dt);
	{
		using MRSim::EPowertrain;
		const auto& In=V->GetRiderInput();
		const auto Drive=V->GetParams().Powertrain.Type;
		float Effort=0;
		if (V->IsOnFoot())
		{
			const bool Moving=FMath::Abs(In.Throttle-In.FrontBrake)+FMath::Abs(In.Steer)>.1f;
			T.Winded=!Stamina.CanSprint();
			const bool Sprint=Moving && (In.bStand || In.bWheelie) && !T.Winded;
			Effort=Sprint?1.3f:Moving?.35f:0.f;
		}
		else if (Drive==EPowertrain::Pedal || Drive==EPowertrain::PedalAssist)
			Effort=In.Throttle*(Drive==EPowertrain::PedalAssist?.7f:1.f)*(In.bStand?1.15f:1.f);
		if (!P->bStamina || bInfiniteStamina) Stamina={};
		else Stamina.Tick(Effort,Dt);
		T.Legs=Stamina.Power();
	}
	const auto Hit=V->TakeImpact();
	if (Hit.Pending && T.TrackImpacts)
	{
		P->LastImpactSpeed=Hit.Forward; P->LastImpactVertical=Hit.Vertical;
		P->LastRegion=Hit.Region();
		if (!bInvincible) P->RecordCondition(Hit);
		if (P->bWearEnabled && !bIndestructible) P->RecordDamage(Id,Hit);
		SaveProfile();
		LocalNotice(FString::Printf(TEXT("Recovery %.1fh   /   Wear %.0f%%"),P->RecoveryHours,100*P->ReadDamage(Id).Average()));
	}
	if (P->bWearEnabled && !bIndestructible && T.TrackImpacts && !V->IsOnFoot())
	{
		const auto& S=V->GetSimState();
		TreadUsed+=MRSim::TyreUse(S.Speed,S.bRearSliding || S.bFrontLocked,S.bBurnout,Dt);
		if (TreadUsed>=.002f) { P->UseTyres(Id,TreadUsed); TreadUsed=0; }
	}
	T.Parts=P->bWearEnabled?P->ReadDamage(Id):MRSim::FPartWear{};
	T.Alignment=P->BikeAlignment.FindRef(Id);
	T.Fx=FMath::Clamp(P->DamageEffects,0.f,1.f);
	T.Dirt=P->ClothingDirt;
	if (P->RecoveryHours>0)
	{
		const auto* Env=AMRWorldEnvironment::Get(this);
		P->AdvanceRecovery(Dt*(Env?Env->ClockRate():1));
		T.Walk*=1.f-.25f*FMath::Min(1.f,P->RecoveryHours/12.f);
		SaveElapsed+=Dt;
		if (SaveElapsed>=60 || P->RecoveryHours==0) { SaveElapsed=0; SaveProfile(); }
	}
}

FString AMRPlayerController::RadioName() const
{
	return Station?FString(UTF8_TO_TCHAR(MRRadio::Station(Station).Name)):FString(TEXT("System audio"));
}

FString AMRPlayerController::TrackName() const
{
	if (!Station) return FString();
	const auto& Song=MRRadio::Station(Station).Tracks[RadioTrack%MRRadio::TrackCount];
	return FString::Printf(TEXT("%s / %s"),UTF8_TO_TCHAR(Song.Title),UTF8_TO_TCHAR(Song.Artist));
}

void AMRPlayerController::NextTrack(int32 Dir)
{
	RadioTrack=(RadioTrack+Dir+MRRadio::TrackCount)%MRRadio::TrackCount;
	bRadioPause=false;
	LocalNotice(TrackName());
}

// Written bulletins with a station chime. There is no recorded or synthesised speech.
FString AMRPlayerController::RadioBulletin() const
{
	const auto* Env=AMRWorldEnvironment::Get(this);
	const auto* P=GetProfile();
	const FString Name=RadioName()+TEXT(": ");
	if (!Env || !P) return Name+TEXT("you're riding with us");
	const float Hour=Env->GetTimeOfDayHours();
	switch (FMath::RandRange(0,3))
	{
	case 0:
		if (Env->GetWeather()==EMRWeather::Storm) return Name+TEXT("storm over the city, find some shelter");
		if (Env->RainLevel()>.1f) return Name+TEXT("rain across Manchester, take care on the cobbles");
		if (Env->GetRoadWetness()>.2f) return Name+TEXT("it has stopped raining, but roads are still wet");
		if (Env->GetWeather()==EMRWeather::Fog) return Name+TEXT("fog on the canals, lights on please");
		return Name+TEXT("dry roads in the city centre, enjoy it while it lasts");
	case 1:
		if (P->TramFrequency>0) return Name+TEXT("trams are running through Piccadilly Gardens");
		return Name+TEXT("no trams in the centre at the moment");
	case 2:
		if (P->bTraffic && P->TrafficPercent>=70) return Name+TEXT("traffic is heavy, leave yourself some room");
		return Name+TEXT("traffic is moving well around the centre");
	default:
		return Name+FString::Printf(TEXT("it's %02d:%02d, this is %s"),int32(Hour)%24,int32(Hour*60)%60,UTF8_TO_TCHAR(MRRadio::Station(Station).Genre));
	}
}

void AMRPlayerController::TickRadio(float Dt)
{
	auto* V=GetVehicle();
	const auto* P=GetProfile();
	if (!V || !P) return;
	if (const int32 Ended=V->RadioAdvances(); Ended!=HeardAdvances)
	{
		// A new vehicle starts its own counter at zero.
		if (Ended>HeardAdvances && Station) NextTrack(1);
		HeardAdvances=Ended;
	}
	const bool Playing=Station && !bRadioPause;
	const bool Helmet=P->HelmetAudio==2 || (P->HelmetAudio==1 && V->GetCameraMode()==EMRCameraMode::FirstPerson);
	V->SetRadio(Station,RadioTrack,Playing?P->RadioVolume:0.f,P->bBikeSpeaker,Helmet && !V->IsOnFoot());
	if (!Playing || !P->bRadioTalk) { RadioTalkTime=0; return; }
	RadioTalkTime+=Dt;
	if (RadioTalkTime<75 || IsMenuOpen() || bMapOpen || bChatOpen || NoticeUntil>FPlatformTime::Seconds()) return;
	RadioTalkTime=0;
	V->RadioChime();
	LocalNotice(RadioBulletin());
	NoticeUntil=FPlatformTime::Seconds()+6;
}

void AMRPlayerController::TickDiscovery(float Dt)
{
	DiscoveryTime+=Dt;
	if (DiscoveryTime<1) return;
	DiscoveryTime=0;
	auto* P=GetProfile();
	const auto* V=GetVehicle();
	if (!P || !V || !AMRGeoWorld::Find(this)) return;
	const FVector2D Here(V->GetActorLocation());
	for (const auto& Place:MRLandmarks::Places)
	{
		if (P->Discovered.Contains(FName(Place.Name)) || FVector2D::Distance(Here,MRLandmarks::Location(Place))>MRLandmarks::Range) continue;
		P->Discovered.Add(FName(Place.Name));
		SaveProfile();
		LocalNotice(FString::Printf(TEXT("Discovered %s"),Place.Name));
		return;
	}
}

void AMRPlayerController::Media(bool Skip)
{
	if (Station)
	{
		if (Skip) { NextTrack(1); return; }
		bRadioPause=!bRadioPause;
		LocalNotice(bRadioPause?FString(TEXT("Radio paused")):TrackName());
	}
	else LocalNotice(MRPhone::MediaKey(Skip)?TEXT("Sent system media command"):TEXT("Media control unavailable"));
}

bool AMRPlayerController::RunCode(const FString& Text,bool Exact)
{
#if SINGLE_PLAYER_OFFLINE
	auto* P=GetProfile();
	auto* Env=AMRWorldEnvironment::Get(this);
	if (!P || !Env || !CanPlaySolo() || !GetVehicle()) return false;
	for (int I=0;I<7;++I)
	{
		const FString Sequence=Phrase(P,Commands[I]);
		if (Exact?Text!=Sequence:!Text.EndsWith(Sequence)) continue;
		switch(I)
		{
		case 0: P->ResetCondition();break;
		case 1: P->RepairBike(GetVehicle()->GetVehicleId());break;
		case 2: Env->SetWeather(EMRWeather::HeavyRain,true);break;
		case 3: ChangeClock(TuneTime==1?.4f:1.f);break;
		case 4: bHideTraffic=!bHideTraffic;break;
		case 5: Env->SetWeather(EMRWeather::Clear,true);break;
		case 6: Env->SetTimeOfDay(0);break;
		}
		bTrainerDirty=true; Typed.Reset(); ShortcutDue=0; PendingShortcut=NAME_None;
		SaveProfile();
		LocalNotice(Sequence+((I==3 && TuneTime==1)||(I==4 && !bHideTraffic)?TEXT(" off"):TEXT(" applied")));
		return true;
	}
#endif
	return false;
}

void AMRPlayerController::OpenPhone()
{
	if (!GetVehicle() || FMath::Abs(GetVehicle()->GetSpeedMps())>.5f || !GetRules().Phone) LocalNotice(TEXT("Park in free roam to open phone"));
	else OpenMenu(EMRMenuScreen::Phone);
}

void AMRPlayerController::InvokeSoloShortcut()
{
	const FName Action=PendingShortcut;
	ShortcutDue=0; PendingShortcut=NAME_None; Typed.Reset();
	if (!CanPlaySolo() || IsMenuOpen() || bMapOpen || bChatOpen || !GetVehicle()) return;
	if (Action=="Map") OnOpenMap(FInputActionValue());
	else if (Action=="Phone") OpenPhone();
	else if (Action=="MediaNext" || Action=="MediaPause") Media(Action=="MediaNext");
}

bool AMRPlayerController::LocalKey(const FKey& Key)
{
	if (bChatOpen || bMapOpen || bPlayerListHeld || bWheelVisible || bAwaitingKey || !GetVehicle()) { Typed.Reset(); return false; }
	auto* C=UMRInputConfig::Get();
	auto Is=[&](FName Action){return Key==C->GetKeyboardKey(Action)||Key==C->GetGamepadKey(Action);};
	if (IsMenuOpen())
	{
		Typed.Reset();
		if ((Screen==EMRMenuScreen::Phone && Is("Phone")) || (Screen==EMRMenuScreen::Trainer && Is("Trainer"))) {CloseMenu();return true;}
		return false;
	}
#if SINGLE_PLAYER_OFFLINE
	if (CanPlaySolo())
	{
		if (Is("Trainer")) {OpenMenu(EMRMenuScreen::Trainer);return true;}
		const double Now=FPlatformTime::Seconds();
		if (Now-LastTyped>1.6) Typed.Reset();
		const FString Letter=Key.ToString().ToUpper();
		const bool Alpha=Letter.Len()==1 && FChar::IsAlpha(Letter[0]);
		if (Alpha)
		{
			Typed=(Typed+Letter).Right(16);
			LastTyped=Now;
			if (RunCode(Typed,false)) return true;
		}
		bool StartsCode=false;
		if (const auto* Profile=GetProfile(); Profile && Alpha)
		{
			for (auto* Default:Commands)
			{
				const FString Code=Phrase(Profile,Default);
				StartsCode|=Code.StartsWith(Letter);
				for (int Len=FMath::Min(Typed.Len(),Code.Len()-1);Len>=2;--Len)
				{
					if (!Typed.EndsWith(Code.Left(Len))) continue;
					// The key belongs to a code. Don't also open the map, change camera or send media.
					ShortcutDue=0; PendingShortcut=NAME_None;
					return true;
				}
			}
		}
		if (ShortcutDue>0)
		{
			InvokeSoloShortcut();
			if (IsMenuOpen() || bMapOpen) return true;
			if (Alpha) Typed=Letter;
		}
		if (StartsCode)
		{
			for (const FName Action : {FName("Map"),FName("MediaNext"),FName("MediaPause"),FName("Phone")})
			{
				if (!Is(Action)) continue;
				PendingShortcut=Action;
				ShortcutDue=Now+.35;
				return true;
			}
		}
	}
#endif
	if (Is("Phone"))
	{
		OpenPhone();
		return true;
	}
	if (Is("MediaNext") || Is("MediaPause")) {Media(Is("MediaNext"));return true;}
	return false;
}

void AMRPlayerController::OpenWebPage()
{
	if (PhoneHome()) LastApp=Selected;
	PhonePage=MRHandset::EPage::Web;
	Selected=0;
	// Automated checks look at the page itself, never at the internet.
	bool bQuiet=FApp::IsUnattended();
#if WITH_EDITOR
	bQuiet&=!FParse::Param(FCommandLine::Get(),TEXT("MRWebCheck"));
#endif
	if (bQuiet || !MRPhone::BrowserAvailable()) return;
	bWebShown=MRPhone::OpenBrowser(GetWorld());
	if (!bWebShown) LocalNotice(TEXT("The phone browser could not open"));
}

void AMRPlayerController::TickPhone()
{
	// The browser sits on the phone's screen. When the rider leaves it, the phone goes back to its apps.
#if WITH_EDITOR
	// -MRWebCheck: back out while the browser is still starting, then open it and leave it on the phone for a picture.
	static const bool bWebCheck=FParse::Param(FCommandLine::Get(),TEXT("MRWebCheck"));
	static double Began=0; static int32 Step=0;
	if (bWebCheck && GetVehicle())
	{
		if (Began==0) Began=FPlatformTime::Seconds();
		const double T=FPlatformTime::Seconds()-Began;
		auto Say=[](bool bGood,const TCHAR* What){UE_LOG(LogTemp,Display,TEXT("WebCheck %s %s"),bGood?TEXT("PASS"):TEXT("FAIL"),What);};
		if (Step==0 && T>8) { ++Step; OpenPhone(); OpenWebPage(); Say(bWebShown,TEXT("the browser starts")); }
		else if (Step==1 && T>8.5) { ++Step; OnMenuBack(FInputActionValue()); Say(PhonePage!=MRHandset::EPage::Web,TEXT("backing out while it starts")); }
		else if (Step==2 && T>18) { ++Step; Say(!bWebShown && !MRPhone::BrowserShown(),TEXT("it stays away after backing out")); OpenWebPage(); }
		else if (Step==3 && T>22) { ++Step; Say(bWebShown && MRPhone::BrowserShown(),TEXT("it opens again")); }
		else if (Step==4 && T>30) { ++Step; OnMenuBack(FInputActionValue()); }
		else if (Step==5 && T>33) { ++Step; Say(!bWebShown && !MRPhone::BrowserShown() && Screen==EMRMenuScreen::Phone,TEXT("back puts it away and keeps the phone")); }
		else if (Step==6 && T>34) FPlatformMisc::RequestExit(false);
	}
#endif
	// Backed out while the browser was still starting: put it away as soon as it appears.
	if (bWebShown && !(Screen==EMRMenuScreen::Phone && PhonePage==MRHandset::EPage::Web)) MRPhone::HideBrowser();
	if (!bWebShown || MRPhone::BrowserShown()) return;
	bWebShown=false;
	if (Screen==EMRMenuScreen::Phone && PhonePage==MRHandset::EPage::Web) ShowPhoneHome();
}

void AMRPlayerController::BuildLocalMenu()
{
	auto* P=GetProfile();
	auto* V=GetVehicle();
	if (!P || !V) return;
	const FName Id=V->GetVehicleId();
	auto Row=[this](FString Label,FString Value,TFunction<void()> Confirm={},TFunction<void(int32)> Adjust={})
	{
		auto& I=Items.AddDefaulted_GetRef();
		I.Label=FText::FromString(Label); I.Value=FText::FromString(Value);
		I.bEnabled=bool(Confirm)||bool(Adjust);
		I.OnConfirm=MoveTemp(Confirm); I.OnAdjust=MoveTemp(Adjust);
	};
	auto Slider=[&](FString Name,float& Property,float Low,float High,float Step)
	{
		float* Ptr=&Property;
		Row(Name,(Screen==EMRMenuScreen::Phone?FString::Printf(TEXT("< %.2f >"),Property):FString::Printf(TEXT("%.2f"),Property)),{},[this,Ptr,Low,High,Step](int D){
			*Ptr=FMath::Clamp(*Ptr+D*Step,Low,High);
			if (Screen==EMRMenuScreen::Trainer) bTrainerDirty=true;
		});
	};
	auto Switch=[&](FString Label,bool& Value)
	{
		bool* Ptr=&Value;
		Row(Label,Value?TEXT("On"):TEXT("Off"),[this,Ptr](){ *Ptr=!*Ptr; if(Screen==EMRMenuScreen::Trainer)bTrainerDirty=true; });
	};
	auto* Env=AMRWorldEnvironment::Get(this);
	if (Screen==EMRMenuScreen::Phone)
	{
		using MRHandset::EPage;
		const FString Channel=RadioName();
		auto Page=[this](EPage Next){return [this,Next](){LastApp=Selected; PhonePage=Next; Selected=0;};};
		Title=FText::FromString(TEXT("Manchester"));
		Footer=FText::FromString(TEXT("Home"));
		if (PhonePage==EPage::Home)
		{
			// The order is MRHandset::EApp.
			Row(TEXT("My ride"),TEXT("Ride details"),Page(EPage::Vehicle));
			Row(TEXT("Music"),TEXT("Opens in Windows"),[this](){
				Station=0; FPlatformProcess::LaunchURL(TEXT("https://music.apple.com/"),nullptr,nullptr);
			});
			Row(TEXT("Camera"),TEXT("Photo mode"),[this](){
				if (GetRules().FreeCamera) StartFreeCamera(true); else LocalNotice(TEXT("The camera works in solo free roam"));
			});
			Row(TEXT("Friends"),TEXT("Riders you know"),[this](){
				if (const auto* Relay=GetServer(); Relay && Relay->IsOnline()) OpenMenu(EMRMenuScreen::Friends);
				else LocalNotice(TEXT("Join a server to see your friends"));
			});
			Row(TEXT("Map"),TEXT("Navigation"),[this](){CloseMenu();OnOpenMap(FInputActionValue());});
			Row(TEXT("Web"),TEXT("Browser"),[this](){OpenWebPage();});
			Row(TEXT("Radio"),bRadioPause && Station?TEXT("Paused"):Channel,Page(EPage::Radio));
			if (Station && !bRadioPause) Items.Last().Extra=TEXT("on air");
			Row(TEXT("Settings"),P->bPhoneLight?TEXT("Day theme"):TEXT("Night theme"),Page(EPage::Settings));
			Footer=FText::FromString(TEXT("Close phone"));
		}
		else if (PhonePage==EPage::Radio)
		{
			Title=FText::FromString(TEXT("Radio"));
			auto Tune=[this](int D){Station=(Station+D+MRRadio::StationCount+1)%(MRRadio::StationCount+1);RadioTrack=0;bRadioPause=false;};
			Row(TEXT("Station"),Channel,[Tune](){Tune(1);},Tune);
			if (Station) Row(TEXT("On air"),UTF8_TO_TCHAR(MRRadio::Station(Station).Tracks[RadioTrack%MRRadio::TrackCount].Title),{},[this](int D){NextTrack(D);});
			Row(TEXT("Play / pause"),Station?(bRadioPause?TEXT("Paused"):TEXT("Playing")):TEXT("System"),[this](){Media(false);});
			Row(TEXT("Next track"),Station?FString(UTF8_TO_TCHAR(MRRadio::Station(Station).Genre)):FString(TEXT("System")),[this](){Media(true);});
			Slider(TEXT("Radio level"),P->RadioVolume,0,1,.05f);
			Row(TEXT("Speaker"),P->bBikeSpeaker?TEXT("On the bike"):TEXT("In helmet"),[P](){P->bBikeSpeaker=!P->bBikeSpeaker;});
		}
		else if (PhonePage==EPage::Vehicle)
		{
			Title=FText::FromString(TEXT("My vehicle"));
			FMRVehicleInfo Info;
			if (UMRVehicleLibrary::GetVehicleInfo(Id,Info))
			{
				Row(TEXT("Model"),Info.DisplayName.ToString());
				Row(TEXT("Class"),Info.Category.ToString());
				Row(TEXT("Drive"),Info.Powertrain.ToString());
				if (Info.bHasBattery) Row(TEXT("Battery"),FString::Printf(TEXT("%.0f Wh"),V->GetSimState().BatteryWh));
				if (Info.bHasFuel) Row(TEXT("Fuel"),FString::Printf(TEXT("%.1f L"),V->GetSimState().FuelLitres));
			}
			if (CanPlaySolo()) Row(TEXT("Condition"),FString::Printf(TEXT("%.0f%% wear"),100*P->ReadDamage(Id).Average()),
				[this](){OpenMenu(EMRMenuScreen::Condition);});
		}
		else if (PhonePage==EPage::Web)
		{
			Title=FText::FromString(TEXT("Web"));
			if (MRPhone::BrowserAvailable()) Row(TEXT("Open browser"),TEXT("On this phone"),[this](){OpenWebPage();});
			Row(TEXT("Windows browser"),TEXT("Outside the game"),[](){FPlatformProcess::LaunchURL(TEXT("https://www.google.co.uk/"),nullptr,nullptr);});
		}
		else
		{
			Title=FText::FromString(TEXT("Settings"));
			Switch(TEXT("Light theme"),P->bPhoneLight);
			Switch(TEXT("Blur background"),P->bPhoneBlur);
			Slider(TEXT("Radio level"),P->RadioVolume,0,1,.05f);
			Row(TEXT("Bluetooth"),TEXT("Windows"),[](){MRPhone::OpenSettings();});
		}
		if (PhonePage!=EPage::Home) Row(TEXT("Back to apps"),TEXT("Home"),[this](){ShowPhoneHome();});
		return;
	}
	if (!CanPlaySolo()) return;
	#if SINGLE_PLAYER_OFFLINE
	if (Screen==EMRMenuScreen::Codes)
	{
		Title=FText::FromString(TEXT("Cheat codes"));
		Row(TEXT("Restore default codes"),TEXT("Reset all"),[P](){P->SoloCodes.Reset();});
		for (auto* Code:Commands) P->SoloCodes.FindOrAdd(Code);
		for (auto* Code:Commands)
		{
			Row(Code,Code,[this](){MoveSelection(1);});
			auto& Item=Items.Last();
			Item.EditText=P->SoloCodes.Find(Code);
			Item.MaxLen=16;
		}
		Footer=FText::FromString(TEXT("3-16 letters per code. Leave empty for default. Use unique phrases."));
		return;
	}
#endif
	const bool Trainer=Screen==EMRMenuScreen::Trainer;
	Title=FText::FromString(Trainer?TEXT("Offline trainer"):TEXT("Condition & repairs"));
	auto Repair=[this,P,Id](){P->RepairBike(Id);SaveProfile();LocalNotice(TEXT("Vehicle repaired"));};
	auto Heal=[this,P](){P->ResetCondition(); SaveProfile(); LocalNotice(TEXT("Recovered"));};
	auto Clean=[this,P](){P->ClothingDirt=0; SaveProfile(); LocalNotice(TEXT("Clothing cleaned"));};
	if (!Trainer)
	{
		const auto Damage=P->ReadDamage(Id);
		Row(TEXT("Repair vehicle"),FString::Printf(TEXT("%.0f%% wear"),100*Damage.Average()),Repair);
		auto Condition=[&](const TCHAR* Name,float Wear)
		{
			Row(Name,FString::Printf(TEXT("%.0f%% condition"),100.f*(1.f-Wear)));
		};
		Condition(TEXT("Front wheel / fork"),Damage.Front);
		Condition(TEXT("Rear wheel / suspension"),Damage.Rear);
		Condition(TEXT("Tyres"),Damage.Tyre);
		Condition(TEXT("Bodywork"),Damage.Body);
		if(Damage.Left>0 || Damage.Right>0)
		{
			Condition(TEXT("Left side"),Damage.Left);
			Condition(TEXT("Right side"),Damage.Right);
		}
		Condition(TEXT("Drivetrain"),Damage.Drive);
		const FVector2D Here(V->GetActorLocation());
		const auto& Stop=MRService::Nearest(Here);
		const double DistanceCm=FVector2D::Distance(Here,Stop.Location);
		if(DistanceCm<=MRService::Radius)
			Row(TEXT("Garage / repair and wash"),Stop.Street,[this,P,Id](){
				auto* Current=GetVehicle();
				if(!CanPlaySolo() || !Current || Current->GetVehicleId()!=Id) return;
				if(!MRService::CanService(FVector2D(Current->GetActorLocation()),Current->GetSpeedMps()))
				{
					LocalNotice(TEXT("Park within 35 m of the garage"));
					return;
				}
				P->RepairBike(Id);
				P->ClothingDirt=0;
				SaveProfile();
				LocalNotice(TEXT("Vehicle repaired and jacket cleaned"));
			});
		else
			Row(TEXT("Route to garage (G)"),FString::Printf(TEXT("%s / %.0f m"),Stop.Street,DistanceCm*.01),
				[this,Target=Stop.Location](){SetWaypoint(Target);CloseMenu();});
		const auto& Centres=MRService::Clinics;
		int Nearest=0;
		for(int I=1;I<3;++I) if(FVector2D::Distance(Here,Centres[I])<FVector2D::Distance(Here,Centres[Nearest])) Nearest=I;
		const FVector2D Facility=Centres[Nearest];
		if(FVector2D::Distance(Here,Facility)<16000) Row(TEXT("Clinic"),TEXT("Receive care"),Heal);
		else Row(TEXT("Nearest clinic"),TEXT("Set route"),[this,Facility](){SetWaypoint(Facility);CloseMenu();});
		Row(TEXT("Rider recovery"),FString::Printf(TEXT("%.1f game hours left"),P->RecoveryHours));
		const TCHAR* Zones[]={TEXT("Torso"),TEXT("Left arm"),TEXT("Right arm"),TEXT("Legs"),TEXT("Back")};
		for(int32 Zone=0;Zone<5;++Zone)
			if(P->RegionHours.IsValidIndex(Zone) && P->RegionHours[Zone]>0)
				Row(Zones[Zone],FString::Printf(TEXT("%.1fh remaining"),P->RegionHours[Zone]));
		Row(TEXT("Clean clothing"),FString::Printf(TEXT("%.0f%% dirt"),100*P->ClothingDirt),Clean);
		const TCHAR* Region[]={TEXT("Front"),TEXT("Left"),TEXT("Right"),TEXT("Vertical"),TEXT("Rear")};
		Row(TEXT("Last impact estimate"),FString::Printf(TEXT("%s   %.1f m/s"),Region[FMath::Clamp(P->LastRegion,0,4)],std::hypot(P->LastImpactSpeed,P->LastImpactVertical)));
		Switch(TEXT("Mechanical wear"),P->bWearEnabled);
		Slider(TEXT("Visible bike damage"),P->DamageEffects,0,1,.1f);
		Slider(TEXT("Recovery speed"),P->RecoveryRate,.25f,4.f,.25f);
		Switch(TEXT("Traffic"),P->bTraffic);
		Row(TEXT("Traffic density"),FString::Printf(TEXT("%d%%"),P->TrafficPercent),{},[P](int D){P->TrafficPercent=FMath::Clamp(P->TrafficPercent+5*D,0,100);});
		const TCHAR* Intervals[]={TEXT("Off"),TEXT("Every 180 s"),TEXT("Every 120 s"),TEXT("Every 75 s")};
		Row(TEXT("City tram service"),Intervals[FMath::Clamp(P->TramFrequency,0,3)],{},[P](int D){P->TramFrequency=(FMath::Clamp(P->TramFrequency,0,3)+4+D)%4;});
		Row(TEXT("Pedestrian density"),FString::Printf(TEXT("%d%%"),P->PedestrianPercent),{},[P](int D){P->PedestrianPercent=FMath::Clamp(P->PedestrianPercent+5*D,0,100);});
		return;
	}
#if SINGLE_PLAYER_OFFLINE
	Row(TEXT("Edit cheat codes"),TEXT("Keyboard"),[this](){OpenMenu(EMRMenuScreen::Codes);});
	Row(TEXT("Enter a code"),TEXT("Type and press Enter"),[this](){
		if (CodeDraft.IsEmpty()) return;
		if (RunCode(CodeDraft.TrimStartAndEnd().ToUpper(),true)) CloseMenu();
		else LocalNotice(TEXT("Unknown code. Check Edit cheat codes."));
	});
	Items.Last().EditText=&CodeDraft;
	Items.Last().MaxLen=16;
	Row(TEXT("Reset trainer modifiers"),TEXT("Default handling"),[this](){ResetTrainer();});
	Row(TEXT("Player"),TEXT("Reset condition"),Heal);
	Row(TEXT("Clean clothing"),TEXT("Wash jacket"),Clean);
	Switch(TEXT("Ignore new injuries"),bInvincible);
	Switch(TEXT("Disable ragdoll"),bNoFall);
	Switch(TEXT("Instant remount"),bInstant);
	Switch(TEXT("Infinite stamina"),bInfiniteStamina);
	Slider(TEXT("Walk speed"),TuneWalk,.5f,3,.25f);
	Slider(TEXT("Jump strength"),TuneJump,.5f,2,.1f);
	if (HasDriveGuns())
	{
		Switch(TEXT("Drive By / full charge"),DriveAssist.FullCharge);
		Switch(TEXT("Drive By / shield never drains"),DriveAssist.Shielded);
		Switch(TEXT("Drive By / unlock every tool"),DriveAssist.AllTools);
		Slider(TEXT("Drive By / aim width"),DriveAssist.Assist,1,3,.25f);
		if (DriveSave) Slider(TEXT("Drive By / effects"),DriveSave->Effects,0,1,.1f);
	}
	Row(TEXT("Vehicle"),TEXT("Open garage"),[this](){OpenMenu(EMRMenuScreen::Garage);});
	Row(TEXT("Repair vehicle"),Id.ToString(),Repair);
	Switch(TEXT("Prevent new wear"),bIndestructible);
	Switch(TEXT("Drift under power"),bDriftMode);
	Switch(TEXT("Stunt balance and landing assist"),bStuntHelp);
	Slider(TEXT("Tyre grip"),TuneGrip,.4f,1.6f,.1f);
	Slider(TEXT("Spring stiffness"),TuneSpring,.65f,1.5f,.05f);
	Slider(TEXT("Vehicle mass"),TuneMass,.75f,1.5f,.05f);
	if (Env)
	{
		Row(TEXT("Clock"),FString::Printf(TEXT("%.1f h"),Env->GetTimeOfDayHours()),{},[Env](int D){Env->SetTimeOfDay(24+Env->GetTimeOfDayHours()+D);});
		Row(TEXT("Freeze clock"),bFreezeClock?TEXT("On"):TEXT("Off"),[this,Env](){
			if (!bFreezeClock) SavedClockRate=Env->ClockRate();
			bFreezeClock=!bFreezeClock; Env->SetTimeScale(bFreezeClock?0:SavedClockRate);bTrainerDirty=true;
		});
		Row(TEXT("Automatic weather"),Env->Automatic()?TEXT("On"):TEXT("Off"),[Env](){Env->SetWeather(Env->GetWeather(),Env->Automatic());});
		Row(TEXT("Weather"),Env->WeatherName(Env->GetWeather()).ToString(),{},[Env](int D){Env->SetWeather(EMRWeather((int(Env->GetWeather())+7+D)%7),true);});
	}
	Row(TEXT("Time scale"),FString::Printf(TEXT("%.1fx"),TuneTime),{},[this](int D){ChangeClock(TuneTime+.1f*D);});
	Slider(TEXT("Vehicle gravity"),TuneGravity,.25f,2.f,.125f);
	if (GetRules().FreeCamera)
	{
		Row(TEXT("Free camera"),TEXT("Esc / B to exit"),[this](){StartFreeCamera(false);});
		Row(TEXT("Photo mode"),TEXT("Enter / A to capture"),[this](){StartFreeCamera(true);});
	}
	Slider(TEXT("Chase FOV offset"),TuneFov,-20,20,2);
	if (AMRGeoWorld::Find(this) && GetRules().Travel)
	{
		auto Travel=[&](const TCHAR* Label,FVector2D Point)
		{
			Row(Label,TEXT("Fast travel"),[this,Point](){
				if (TryRoadTravel(Point,false)) CloseMenu();
			});
		};
		Travel(TEXT("Beetham Tower"),{-38000,41000});
		Travel(TEXT("Northern Quarter"),{58000,-46000});
		Travel(TEXT("Piccadilly Gardens"),{52248,-18144});
		Travel(TEXT("Deansgate"),{-29600,13000});
		Travel(TEXT("Castlefield"),{-70500,52000});
		Travel(TEXT("Manchester Town Hall"),{0,0});
		int32 Unknown=0;
		for (const auto& Place:MRLandmarks::Places)
		{
			if (P->Discovered.Contains(FName(Place.Name))) Travel(Place.Name,MRLandmarks::Location(Place));
			else ++Unknown;
		}
		if (Unknown) Row(TEXT("Undiscovered landmarks"),FString::Printf(TEXT("%d to find, ride near them"),Unknown));
	}
	Row(TEXT("World & damage"),TEXT("Density / recovery"),[this](){OpenMenu(EMRMenuScreen::Condition);});
	FString Phrases=TEXT("Codes to type while riding:");
	for (auto* Default:Commands) Phrases+=TEXT("  ")+Phrase(P,Default);
	Footer=FText::FromString(Phrases.Left(160));
#endif
}

#if WITH_EDITOR && SINGLE_PLAYER_OFFLINE
// Launched only by Tools/server/test_editor_relay.ps1 against its private loopback relay.
void AMRPlayerController::CheckLocalRelay()
{
	if (CheckPhase<0) return;
	auto* Relay=GetServer();
	auto* Ride=GetVehicle();
	auto Check=[](bool Passed,const TCHAR* Test)
	{
		if (Passed) { UE_LOG(LogTemp,Display,TEXT("RelayCheck PASS %s"),Test); }
		else { UE_LOG(LogTemp,Error,TEXT("RelayCheck FAIL %s"),Test); }
	};
	if (CheckPhase==0)
	{
		FString TempProfile;
		const bool Scratch=FParse::Value(FCommandLine::Get(),TEXT("UserDir="),TempProfile) &&
			FPaths::IsSamePath(FPaths::Combine(FPaths::ProjectSavedDir(),TEXT("Config")),
				FPaths::Combine(TempProfile,TEXT("Saved/Config"))) &&
			FPaths::FileExists(FPaths::Combine(TempProfile,TEXT("mr-relay-test.marker")));
		if (!Scratch || !Relay || !Relay->GetAddress().StartsWith(TEXT("127.0.0.1:")) ||
			Relay->HasSavedLogin() || !CanPlaySolo())
		{
			UE_LOG(LogTemp,Display,TEXT("RelayCheck scratch=%d loopback=%d fresh=%d solo=%d"),Scratch,
				Relay && Relay->GetAddress().StartsWith(TEXT("127.0.0.1:")),Relay && !Relay->HasSavedLogin(),CanPlaySolo());
			Check(false,TEXT("requires fresh loopback test profile")); CheckPhase=-1; return;
		}
		SetSoloDrive(true);
		ChangeClock(.5f); TuneGrip=1.45f; bNoFall=true;
		bDriftMode=bStuntHelp=true;
		Relay->Connect(EMRLoginMode::Register,TEXT("LocalRider"),FGuid::NewGuid().ToString(EGuidFormats::Digits),false);
		Check(Relay->IsBusy() && !CanPlaySolo() && !HasDriveGuns(),TEXT("entering relay blocks solo"));
		CheckPhase=1;
		return;
	}
	if (CheckPhase==1)
	{
		Check(!bTrainerDirty && TuneTime==1 && TuneGrip==1 && !bNoFall && !bSoloDrive &&
			!Ride->LocalRide.TrackImpacts && !Ride->LocalRide.NoFall && !bDriftMode && !bStuntHelp &&
			!Ride->LocalRide.Drift && !Ride->LocalRide.StuntHelp,TEXT("active overrides cleared"));
		CheckPhase=2;
	}
	if (CheckPhase==2)
	{
		if (Relay->IsBusy()) return;
		if (!Relay->IsOnline()) {Check(false,TEXT("loopback registration"));CheckPhase=-1;return;}
		Check(true,TEXT("loopback registration"));
		SetSoloDrive(true); ChangeClock(.2f);
		OpenMenu(EMRMenuScreen::Trainer);
		Check(!IsMenuOpen() && !LocalKey(EKeys::F5) && !bSoloDrive && TuneTime==1,TEXT("online blocks trainer and ring"));
		const FVector Before=Ride->GetActorLocation();
		SetWaypoint(FVector2D(-70500,52000));
		bActivityActive=true; TeleportToWaypoint(); bActivityActive=false;
		Check(bHasWaypoint && !Relay->IsTravelling() && Before.Equals(Ride->GetActorLocation()),TEXT("timed route online blocks map travel"));
		TeleportToWaypoint();
		Check(bHasWaypoint && Relay->IsTravelling(),TEXT("online map travel asks the server"));
		CheckPhase=3;
		return;
	}
	// The relay answers in real time, and frames here can run faster than that.
	static const bool bRefused=FParse::Param(FCommandLine::Get(),TEXT("MRNoTravel"));
	static bool bAnswered=false;
	if (!bAnswered)
	{
		static const double Began=FPlatformTime::Seconds();
		bAnswered=bRefused?Relay->GetChat().ContainsByPredicate([](const FMRChatLine& L){return L.Text.Contains(TEXT("Teleporting is switched off"));}):!bHasWaypoint;
		if (!bAnswered && FPlatformTime::Seconds()-Began<4) return;
		const bool bThere=FVector2D::Distance(FVector2D(Ride->GetActorLocation()),FVector2D(-70500,52000))<30000;
		if (bRefused) Check(bAnswered && bHasWaypoint && !bThere,TEXT("a server without teleports keeps the rider in place"));
		else Check(bAnswered && bThere,TEXT("online map travel arrives and clears the marker"));
		bAnswered=true;
		ClearWaypoint();
	}
	if (++CheckPhase<40) return;
	auto* Geo=AMRGeoWorld::Find(this);
	Check(Relay->IsOnline() && Geo && Geo->ActiveCityCounts()==FIntPoint(0,0),TEXT("online disables local traffic"));
	Relay->Disconnect();
	Check(CanPlaySolo() && !bTrainerDirty && !bSoloDrive,TEXT("clean disconnect"));
	// No saved login exists in the scratch profile. This exercises a local login failure.
	OpenMenu(EMRMenuScreen::Server);
	Relay->Connect(EMRLoginMode::Saved,FString(),FString(),false);
	Check(Relay->GetState()==EMRServerState::Failed && !CanPlaySolo(),TEXT("failed login blocks solo"));
	CloseMenu();
	Check(CanPlaySolo() && LocalKey(EKeys::F5) && Screen==EMRMenuScreen::Trainer,TEXT("offline restored after dismissal"));
	CloseMenu();
	CheckPhase=-1;
}

#if CSV_PROFILER
// Repeatable camera glide with full traffic for Tools/Measure-Performance.ps1. Isolated -UserDir only.
void AMRPlayerController::RunPerfCapture()
{
	auto* P=GetProfile();
	auto* Geo=AMRGeoWorld::Find(this);
	auto* Ride=GetVehicle();
	if(!P || !Geo || !Ride || CheckPhase<0) return;
	static double Began=0;
	static FVector From;
	if(CheckPhase==0)
	{
		if(!Geo->SettleStreaming(120)) { UE_LOG(LogTemp,Error,TEXT("MRPerf: streaming did not settle")); FPlatformMisc::RequestExit(false); return; }
		P->TrafficPercent=P->PedestrianPercent=100;
		int32 Preset=2,Sky=1;
		FParse::Value(FCommandLine::Get(),TEXT("MRPerf="),Preset);
		FParse::Value(FCommandLine::Get(),TEXT("ShotWeather="),Sky);
		GetMRGameInstance()->ApplyGraphicsPreset(FMath::Clamp(Preset,0,4));
		if(auto* Env=AMRWorldEnvironment::Get(this)) Env->SetWeather(EMRWeather(FMath::Clamp(Sky,0,6)),true);
		ConsoleCommand(TEXT("r.VSync 0"));
		ConsoleCommand(TEXT("t.MaxFPS 0"));
		From=Ride->GetActorLocation()+FVector(0,0,260);
		PerfCamera=GetWorld()->SpawnActor<ACameraActor>(From,FRotator::ZeroRotator);
		PerfCamera->GetCameraComponent()->bConstrainAspectRatio=false;
		SetViewTarget(PerfCamera);
		Began=FPlatformTime::Seconds();
		CheckPhase=1;
	}
	const double T=FPlatformTime::Seconds()-Began;
	// One full turn every 20 s while drifting 60 m along the street and back.
	const FVector Along=Ride->GetActorForwardVector();
	PerfCamera->SetActorLocationAndRotation(From+Along*3000*(1-FMath::Cos(T*2*PI/40)),FRotator(-6,Along.Rotation().Yaw+T*18,0));
	if(CheckPhase==1 && T>12) // shaders, streaming and exposure have settled
	{
		int32 Frames=900;
		FParse::Value(FCommandLine::Get(),TEXT("MRPerfFrames="),Frames);
		FCsvProfiler::Get()->BeginCapture(Frames);
		CheckPhase=2;
	}
	else if(CheckPhase==2 && T>13 && !FCsvProfiler::Get()->IsCapturing())
	{
		const auto Memory=FPlatformMemory::GetStats();
		FTextureMemoryStats Video;
		RHIGetTextureMemoryStats(Video);
		int32 W=0,H=0;
		GetViewportSize(W,H);
		UE_LOG(LogTemp,Display,TEXT("MRPerf: %dx%d, RAM %llu MB (peak %llu), streamed textures %lld MB, card %lld MB"),W,H,
			Memory.UsedPhysical>>20,Memory.PeakUsedPhysical>>20,Video.StreamingMemorySize>>20,Video.DedicatedVideoMemory>>20);
		CheckPhase=-1;
		FPlatformMisc::RequestExit(false);
	}
}
#endif

// Watches full-density traffic for two complete signal cycles. Isolated -UserDir only.
void AMRPlayerController::CheckCityTraffic()
{
	auto* P=GetProfile();
	auto* Geo=AMRGeoWorld::Find(this);
	if (!P || !Geo || CheckPhase<0) return;
	P->TrafficPercent=P->PedestrianPercent=100;
	// The simulated clock runs many times faster than disk and worker threads. Without this the
	// observation window can pass before any road is loaded.
	if (!bCheckSettled)
	{
		if (!Geo->SettleStreaming(120))
		{
			UE_LOG(LogTemp,Error,TEXT("CityCheck FAIL streaming did not settle"));
			CheckPhase=-1;
			return;
		}
		bCheckSettled=true;
	}
	if(FParse::Param(FCommandLine::Get(),TEXT("MRStreetCheck")))
	{
		if(GetWorld()->GetTimeSeconds()<22) return;
		CheckPhase=-1;
		// Sherratt Street. Check the actual cooked road collision against bare terrain.
		const auto Terrain=AMRGeoWorld::GetTerrain();
		const FVector2D Centre(100449,-73237);
		const FVector2D Along=FVector2D(401,842).GetSafeNormal();
		auto Sample=[&](double Distance)
		{
			const FVector2D XY=Centre+Along*Distance;
			const FVector Base(XY,Terrain?Terrain->GroundZ(XY.X,XY.Y):0.f);
			FHitResult Hit;
			FCollisionQueryParams Query(SCENE_QUERY_STAT(MRStreetCheck),true,GetVehicle());
			if(!GetWorld()->LineTraceSingleByChannel(Hit,Base+FVector(0,0,65),Base-FVector(0,0,15),ECC_Visibility,Query)
				|| !Hit.GetComponent() || !Hit.GetComponent()->ComponentHasTag(TEXT("MRGroundLayer"))) return -1000.;
			return Hit.ImpactPoint.Z-Base.Z;
		};
		const double Crest=Sample(0),Shoulder=Sample(90),Flat=Sample(230);
		if(Flat>5 && Crest-Flat>4 && Crest-Flat<10 && Shoulder>Flat && Shoulder<Crest)
		{
			UE_LOG(LogTemp,Display,TEXT("StreetCheck PASS Sherratt heights %.2f %.2f %.2f cm"),Flat,Shoulder,Crest);
		}
		else
		{
			UE_LOG(LogTemp,Error,TEXT("StreetCheck FAIL Sherratt heights %.2f %.2f %.2f cm"),Flat,Shoulder,Crest);
		}
		return;
	}
#if WITH_EDITOR
	if (TickShotTour()) return;
	if (FParse::Param(FCommandLine::Get(),TEXT("MRSunkCheck")))
	{
		// Every cutting, underpass and tunnel in the road network: a rider-sized box goes through it both ways.
		// -MRPart=0/3 does the first third. One cell at a time, so that the cells behind can go.
		// With -MRRaised it is every road that climbs to a bridge instead, and -MREvery=5 looks in every fifth cell only.
		FString Part;
		static int32 Mine=0,Of=1;
		static TMap<FIntPoint,TArray<int32>> Places; // by cell
		static TArray<FIntPoint> Keys;
		static TArray<uint8> Ways; // roads per node: where one stops, a wall may stand
		static int32 Edges=0,Blocked=0,Unsettled=0,NoFloor=0,Next=-1,Cells=0;
		static double Metres=0,Start=0;
		static TSet<FIntPoint> Seen;
		if (Next<0 && FParse::Value(FCommandLine::Get(),TEXT("MRPart="),Part)) { FString A,B; if (Part.Split(TEXT("/"),&A,&B)) { Mine=FCString::Atoi(*A); Of=FMath::Max(1,FCString::Atoi(*B)); } }
		const auto G=FMRRouteGraph::Get();
		auto* V=GetVehicle();
		if (!G || !V) return;
		if (Next<0) Ways.SetNumZeroed(G->Nodes.Num());
		if (Next<0) for (const auto& E:G->Edges) { if (Ways[E.A]<9) ++Ways[E.A]; if (Ways[E.B]<9) ++Ways[E.B]; }
		static const bool bRaised=FParse::Param(FCommandLine::Get(),TEXT("MRRaised"));
		// With -MRMotorways it is every motorway and slip road, in strips across its whole width, and a step of 10 cm counts.
		static const bool bFast=FParse::Param(FCommandLine::Get(),TEXT("MRMotorways"));
		if (Next<0) for (int32 e=0;e<G->Edges.Num();++e)
			if (bFast ? G->Edges[e].Motorway() : bRaised ? !G->Edges[e].Motorway() && !MRCity::FRoad{G->Edges[e].Flags}.Sunk() && (G->DeckZ.Contains(G->Edges[e].First) || G->DeckZ.Contains(G->Edges[e].First+G->Edges[e].Num-1)) : MRCity::FRoad{G->Edges[e].Flags}.Sunk())
			{
				const FVector2f M=G->Points[G->Edges[e].First];
				Places.FindOrAdd(FIntPoint(FMath::FloorToInt32(M.X/25600),FMath::FloorToInt32(M.Y/25600))).Add(e);
			}
		if (Next<0)
		{
			Places.GetKeys(Keys);
			Keys.Sort([](const FIntPoint& A,const FIntPoint& B){ return A.X==B.X?A.Y<B.Y:A.X<B.X; });
			// -MRCells=3_0,-1_-3 looks at those cells only.
			if (FString Only; FParse::Value(FCommandLine::Get(),TEXT("MRCells="),Only,false))
			{
				TArray<FString> Names;
				Only.ParseIntoArray(Names,TEXT(","));
				Keys.RemoveAll([&](const FIntPoint& C){ return !Names.Contains(FString::Printf(TEXT("%d_%d"),C.X,C.Y)); });
			}
			if (int32 Every=1; FParse::Value(FCommandLine::Get(),TEXT("MREvery="),Every) && Every>1)
			{
				int32 K=0,Offset=0;
				FParse::Value(FCommandLine::Get(),TEXT("MROffset="),Offset); Keys.RemoveAll([&](const FIntPoint&){ return K++%Every!=Offset; });
			}
			// Each process takes one stretch of the county, not every third cell: neighbours share what is loaded.
			Next=Keys.Num()*Mine/Of; Cells=Keys.Num()*(Mine+1)/Of-Next; Mine=Next+Cells;
			Start=FPlatformTime::Seconds();
		}
		if (Next<Mine)
		{
			static bool bThere=false;
			const auto& List=Places[Keys[Next]];
			if (!bThere) { V->TeleportRider(FVector2D(G->Points[G->Edges[List[0]].First]),0); bThere=true; return; }
			bThere=false; ++Next;
			if (Next%4==0) CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
			if (!Geo->SettleStreaming(60)) { ++Unsettled; return; }
			for (const int32 e:List)
			{
				const auto& E=G->Edges[e];
				++Edges;
				const float Half=MRCity::FRoad{E.Flags}.Width()*.5f, Side=FMath::Max(0.f,FMath::Min(150.f,Half-130.f));
				for (int32 i=0;i+1<E.Num;++i)
				{
					const float* Z0=G->DeckZ.Find(E.First+i); const float* Z1=G->DeckZ.Find(E.First+i+1);
					if (!bFast && (!Z0 || !Z1)) continue;
					const FVector2D Pa(G->Points[E.First+i]),Pb(G->Points[E.First+i+1]);
					float Ga=0,Gb=0;
					AMRGeoWorld::GetGroundHeight(Pa.X,Pa.Y,Ga); AMRGeoWorld::GetGroundHeight(Pb.X,Pb.Y,Gb);
					const FVector A(Pa,Z0?*Z0:Ga),B(Pb,Z1?*Z1:Gb);
					if (FVector::Dist2D(A,B)<1) continue;
					const FVector Dir=(B-A).GetSafeNormal2D(), Left(Dir.Y,-Dir.X,0);
					Metres+=FVector::Dist(A,B)/100;
					TArray<float,TInlineAllocator<12>> Strips;
					if (bFast) { const int32 N=FMath::Max(2,FMath::CeilToInt32((Half*2-160)/250)); for (int32 k=0;k<=N;++k) Strips.Add(FMath::Lerp(80-Half,Half-80,float(k)/N)); }
					else { Strips.Add(-Side); if (Side!=0) Strips.Add(Side); }
					for (const float Lane:Strips)
					{
						for (const bool Back:{false,true})
						{
							const double Stop0=i==0 && Ways[E.A]<2?100:0,Stop1=i+2==E.Num && Ways[E.B]<2?100:0;
							if (Stop0+Stop1>0 && FVector::Dist2D(A,B)<Stop0+Stop1+20) continue;
							const FVector A1=A+(B-A).GetSafeNormal()*Stop0,B1=B-(B-A).GetSafeNormal()*Stop1;
								const FVector From=(Back?B1:A1)+Left*Lane,To=(Back?A1:B1)+Left*Lane;
								auto Group=[](const FHitResult& H)
								{
									if (H.GetComponent()) for (const FName& Tag:H.GetComponent()->ComponentTags) if (Tag.GetComparisonIndex()==FName(TEXT("MRGroup")).GetComparisonIndex()) return FString::FromInt(Tag.GetNumber()-1);
									return FString();
								};
								auto Stops=[](const FHitResult& H){ return H.GetComponent() && H.GetComponent()->GetCollisionResponseToChannel(ECC_Pawn)==ECR_Block; };
								auto Report=[&](const FVector& At,const FHitResult& H,double Up)
								{
									const FIntPoint Cell(FMath::FloorToInt32(At.X/300),FMath::FloorToInt32(At.Y/300));
									if (Seen.Contains(Cell)) return;
									Seen.Add(Cell); ++Blocked;
									// -MRProbe prints the surface along and across the way at each spot, in cm from the height there.
									static const bool bProbe=FParse::Param(FCommandLine::Get(),TEXT("MRProbe"));
									if (bProbe && Blocked<=400)
									{
										const FVector D1=(Back?-Dir:Dir);
										for (int32 Axis=0;Axis<2;++Axis)
										{
											FString Line;
											for (int32 k=-16;k<=16;++k)
											{
												const FVector P=At+(Axis?Left:D1)*(k*50.0);
												TArray<FHitResult> Hs; FString Mark=TEXT("--");
												GetWorld()->LineTraceMultiByObjectType(Hs,FVector(P.X,P.Y,At.Z+140),FVector(P.X,P.Y,At.Z-300),FCollisionObjectQueryParams(ECC_WorldStatic),FCollisionQueryParams(NAME_None,false,V));
												FString All; int32 Got=0;
												for (const auto& X:Hs) if (Stops(X) && Got++<3) All+=FString::Printf(TEXT("%s%.0f:%s"),Got>1?TEXT("/"):TEXT(""),X.ImpactPoint.Z-At.Z,*Group(X));
												Line+=TEXT(" ")+(Got?All:Mark);
											}
											UE_LOG(LogTemp,Display,TEXT("Probe %s%s"),Axis?TEXT("across"):TEXT("along"),*Line);
										}
										const double F0=FVector::Dist2D(A,FVector(At.X,At.Y,0))/FMath::Max(1.0,FVector::Dist2D(A,B));
										UE_LOG(LogTemp,Display,TEXT("Probe way %d seg %d/%d half %.0f lane %.0f at %.2f of %.0f cm, line %.0f %.0f, ground %.0f %.0f, deck %d %d, ways %d %d"),e,i,E.Num-2,Half,Lane,F0,FVector::Dist2D(A,B),A.Z-At.Z,B.Z-At.Z,Ga-At.Z,Gb-At.Z,Z0?1:0,Z1?1:0,int32(Ways[E.A]),int32(Ways[E.B]));
									}
									if (Blocked<=400) UE_LOG(LogTemp,Display,TEXT("Sunk: blocked at (%.0f, %.0f) %s, kind %u, group %s, %.0f cm up, normal %.2f %.2f %.2f%s"),At.X,At.Y,Back?TEXT("backwards"):TEXT("forwards"),MRCity::FRoad{E.Flags}.Kind(),*Group(H),Up,H.ImpactNormal.X,H.ImpactNormal.Y,H.ImpactNormal.Z,H.bStartPenetrating?TEXT(" (inside it)"):TEXT(""));
								};
								// What a wheel stands on: the highest surface not above Top. It is a ball, as a line would fall through the hair between two pieces of road.
								bool bOn=false;
								auto Road=[&](const FVector& On,double Top,FHitResult& Out)
								{
									TArray<FHitResult> Hits;
									GetWorld()->SweepMultiByObjectType(Hits,FVector(On.X,On.Y,Top+12),FVector(On.X,On.Y,Top-(bFast && !bOn?400:300)),FQuat::Identity,FCollisionObjectQueryParams(ECC_WorldStatic),FCollisionShape::MakeSphere(12),FCollisionQueryParams(NAME_None,false,V));
									// The edge of a wide carriageway may lie well below its middle, next to a lower one; down there only a road counts.
									for (const auto& H:Hits) if (Stops(H) && !H.bStartPenetrating) { Out=H; const int32 Kind=FCString::Atoi(*Group(H)); return H.ImpactPoint.Z>=Top-300 || (Kind>=1 && Kind<=6); }
									return false;
								};
								// Along the surface itself, half a metre at a time: no step over 35 cm, and nothing in the way of the rider above it.
								const int32 Steps=FMath::Max(1,FMath::CeilToInt32(FVector::Dist2D(From,To)/50));
								double Z=From.Z;
								double Rise=0;
								for (int32 k=0;k<=Steps;++k)
								{
									const FVector Here=FMath::Lerp(From,To,double(k)/Steps),Q=FMath::Lerp(From,To,double(FMath::Max(0,k-1))/Steps);
									FHitResult Floor;
									if (!Road(Here,bOn?Z+60:Here.Z+(bFast?210:110),Floor)) // roads drawn into each other take the higher one, up to 2 m above their own line
									{
										if (bOn || k==0) { ++NoFloor; if (NoFloor<=20) UE_LOG(LogTemp,Display,TEXT("Sunk: no road surface at (%.0f, %.0f), kind %u"),Here.X,Here.Y,MRCity::FRoad{E.Flags}.Kind()); }
										bOn=false;
										continue;
									}
									const double Now=Floor.ImpactPoint.Z,Was=bOn?Z:Now;
									if (Now-Was-(bFast?FMath::Clamp(Rise,0.,10.):0.)>(bFast?10:35)) Report(Here,Floor,Now-Was);
									Rise=Now-Was;
									TArray<FHitResult> Hits;
									GetWorld()->SweepMultiByObjectType(Hits,FVector(Q.X,Q.Y,Was+110),FVector(Here.X,Here.Y,Now+110+(k?0:1)),Dir.ToOrientationQuat(),FCollisionObjectQueryParams(ECC_WorldStatic),FCollisionShape::MakeBox(FVector(40,28,50)),FCollisionQueryParams(NAME_None,false,V));
									for (const auto& H:Hits)
									{
										if (!Stops(H) || (!H.bStartPenetrating && FMath::Abs(H.ImpactNormal.Z)>.65)) continue;
										const FVector At=H.bStartPenetrating?Here:H.ImpactPoint;
										Report(At,H,H.bStartPenetrating?110:At.Z-Now);
									}
									Z=Now; bOn=true;
								}
						}
					}
				}
			}
			return;
		}
		CheckPhase=-1;
		UE_LOG(LogTemp,Display,TEXT("Sunk: %d roads, %.0f m in %d cells, %d blocked spots, %d without a surface, %d cells not loaded, %.0f s"),Edges,Metres,Cells,Blocked,NoFloor,Unsettled,FPlatformTime::Seconds()-Start);
		auto Check=[](bool Passed,const TCHAR* Test)
		{
			if(Passed) { UE_LOG(LogTemp,Display,TEXT("CityCheck PASS %s"),Test); }
			else { UE_LOG(LogTemp,Error,TEXT("CityCheck FAIL %s"),Test); }
		};
		Check(((Edges>50 && Metres>1000) || FCString::Strifind(FCommandLine::Get(),TEXT("MRCells="))) && Edges && !Unsettled,TEXT("sunk roads looked at"));
		Check(!Blocked,bFast?TEXT("nothing stands in the way on a motorway"):bRaised?TEXT("nothing stands in the way on a raised road"):TEXT("nothing stands in the way in an underpass"));
		Check(!NoFloor,TEXT("a road surface all the way through"));
		FPlatformMisc::RequestExit(false);
		return;
	}
	if (FParse::Param(FCommandLine::Get(),TEXT("MRKerbCheck")))
	{
		// Rides on and off the kerbs of the streets near -StartLatLon, and parks across them: how long does a wheel hang in the air?
		struct FSpot { FVector2D Edge,Along,Out; };
		static TArray<FSpot> Spots; static int32 Case=-1,Crashes=0,Rides=0,Floating=0,Parked=0,Badly=0; static double Since=0,Hung=0,Longest=0,Worst=0,WorstPark=0;
		constexpr int32 PerSpot=14;
		static const float Speeds[3]={3,7,12},Angles[2]={30,70};
		const auto G=FMRRouteGraph::Get(); auto* V=GetVehicle();
		const double Now=GetWorld()->GetTimeSeconds();
		if (!G || !V || Now<4) return;
		if (Case<0)
		{
			if (!Geo->SettleStreaming(60)) return;
			const FVector2D Here(V->GetActorLocation());
			auto Height=[&](const FVector2D& P){ FHitResult H; float Z=0; AMRGeoWorld::GetGroundHeight(P.X,P.Y,Z); return GetWorld()->LineTraceSingleByChannel(H,FVector(P,Z+150),FVector(P,Z-100),ECC_Visibility,FCollisionQueryParams(NAME_None,false,V))?H.ImpactPoint.Z:-1e9; };
			for (const auto& E:G->Edges)
			{
				const MRCity::FRoad Way{E.Flags};
				if (Way.Kind()>2 || Way.Roundabout() || Way.Bridge() || Way.Width()<500 || Spots.Num()>=6) continue;
				for (int32 i=0;i+1<E.Num;++i)
				{
					const FVector2D A(G->Points[E.First+i]),B(G->Points[E.First+i+1]),M=(A+B)*.5,D=(B-A).GetSafeNormal();
					if (FVector2D::Distance(A,B)<4000 || FVector2D::Distance(M,Here)>45000 || Spots.ContainsByPredicate([&](const FSpot& S){ return FVector2D::Distance(S.Edge,M)<6000; })) continue;
					const FVector2D Out(D.Y,-D.X),Edge=M+Out*(Way.Width()*.5);
					bool bKerb=true; // for the whole ride, with nothing standing on it
					for (int32 k=-1;k<=4;++k)
					{
						const FVector2D At=Edge+D*(k*400.); const double Low=Height(At-Out*60.),High=Height(At+Out*60.);
						FHitResult H;
						bKerb&=High-Low>7 && High-Low<18 && !GetWorld()->SweepSingleByChannel(H,FVector(At-Out*760.,High+80),FVector(At+Out*360.,High+80),FQuat::Identity,ECC_Pawn,FCollisionShape::MakeSphere(35),FCollisionQueryParams(NAME_None,false,V));
					}
					if (bKerb) { Spots.Add({Edge,D,Out}); break; }
				}
			}
			UE_LOG(LogTemp,Display,TEXT("Kerbs: %d places"),Spots.Num());
			Case=0; Since=0;
		}
		if (Case<Spots.Num()*PerSpot)
		{
			static bool bRolling=false;
const FSpot& S=Spots[Case/PerSpot]; const int32 K=Case%PerSpot; const bool bPark=K>=12,bOff=K%2==0;
			const float Speed=bPark?0:Speeds[(K/2)%3],Angle=bPark?90:Angles[K/6];
			if (Since<=0)
			{
				const FVector2D To=bOff?-S.Out:S.Out;
				const FVector2D Dir=(S.Along*FMath::Cos(FMath::DegreesToRadians(Angle))+To*FMath::Sin(FMath::DegreesToRadians(Angle))).GetSafeNormal();
				const FVector2D From=bPark?S.Edge:S.Edge-To*(bOff?110.:220.);
				V->TeleportRider(From,FMath::RadiansToDegrees(FMath::Atan2(Dir.Y,Dir.X)));
				V->TestRoll(0); V->SetRiderInput(MRSim::FRiderInput());
				Since=Now; Hung=Longest=0; bRolling=bPark; return;
			}
			// It arrives half a metre up. Let it come to rest first, or its bounce is taken for the kerb's.
			if (!bRolling)
			{
				if (Now-Since<.8) return;
				V->TestRoll(Speed); bRolling=true; Since=Now; return;
			}
			const FVector2D Here(V->GetActorLocation()); const double Side=(Here-S.Edge)|S.Out,Time=Now-Since;
			float Rear=0,Front=0; V->TestWheelGaps(Rear,Front);
			static const bool bLog=FParse::Param(FCommandLine::Get(),TEXT("MRKerbLog"));
			if (bLog) { const auto& B=V->GetSimState(); UE_LOG(LogTemp,Display,TEXT("Kerb case %d %s t%.2f side %.0f z%.1f v%.1f vz%.2f ground %.3f pitch %.3f air%d F%d R%d gaps %.0f %.0f"),Case,bPark?TEXT("park"):bOff?TEXT("off"):TEXT("on"),Time,Side,V->GetActorLocation().Z,B.Speed,B.VerticalSpeed,B.GroundPitch,B.Pitch,B.bAirborne,B.bFrontGrounded,B.bRearGrounded,Rear,Front); }
			if (!bPark && !V->GetSimState().bCrashed) { Hung=FMath::Max(Rear,Front)>6?Hung+GetWorld()->GetDeltaSeconds():0; Longest=FMath::Max(Longest,Hung); }
			const bool bDone=bPark?Time>2:Time>1.8 || Side>210 || Side<-600 || V->GetSimState().bCrashed;
			if (!bDone) return;
			if (bPark)
			{
				++Parked; const float Gap=FMath::Max(Rear,Front); WorstPark=FMath::Max(WorstPark,double(Gap));
				if (Gap>4) { ++Badly; UE_LOG(LogTemp,Display,TEXT("Kerbs: parked at (%.0f, %.0f) facing %s, wheels %.0f and %.0f cm up"),S.Edge.X,S.Edge.Y,bOff?TEXT("the road"):TEXT("the pavement"),Rear,Front); }
			}
			else
			{
				++Rides; Crashes+=V->GetSimState().bCrashed; Worst=FMath::Max(Worst,Longest);
				if (Longest>.4 || V->GetSimState().bCrashed) { Floating+=Longest>.4; UE_LOG(LogTemp,Display,TEXT("Kerbs: %s at (%.0f, %.0f), %.0f m/s, %.0f degrees: a wheel hung %.2f s%s"),bOff?TEXT("off"):TEXT("on"),S.Edge.X,S.Edge.Y,Speed,Angle,Longest,V->GetSimState().bCrashed?TEXT(", crashed"):TEXT("")); }
			}
			++Case; Since=0;
			return;
		}
		CheckPhase=-1;
		UE_LOG(LogTemp,Display,TEXT("Kerbs: %d rides, %d hung over 0.4 s, worst %.2f s, %d crashes; parked %d times, %d with a wheel up, worst %.1f cm"),Rides,Floating,Worst,Crashes,Parked,Badly,WorstPark);
		auto Check=[](bool Passed,const TCHAR* Test)
		{
			if(Passed) { UE_LOG(LogTemp,Display,TEXT("CityCheck PASS %s"),Test); }
			else { UE_LOG(LogTemp,Error,TEXT("CityCheck FAIL %s"),Test); }
		};
		Check(Rides>=36,TEXT("enough kerbs to ride over"));
		Check(!Floating,TEXT("no wheel left hanging after a kerb"));
		Check(!Badly,TEXT("both wheels down when parked across a kerb"));
		Check(!Crashes,TEXT("a kerb does not throw the rider off"));
		FPlatformMisc::RequestExit(false);
		return;
	}
	if (FParse::Param(FCommandLine::Get(),TEXT("MRUnderpassCheck")))
	{
		// Rides the sat-nav route from -StartLatLon to -Waypoint, which leads under a street.
		static double Began=-1,Deepest=0,Furthest=0,HeldAt=0; static int32 Below=0,Crashes=0,Rescued=0,Resets=0; static bool bWasCrashed=false,bStayed=false;
		static FVector Last=FVector::ZeroVector,RescueAt=FVector::ZeroVector; static TArray<FVector2f> Way; static float WayLen=0;
		auto* V=GetVehicle();
		const double Now=GetWorld()->GetTimeSeconds();
		auto Finish=[&](const TCHAR* Why)
		{
			CheckPhase=-1;
			UE_LOG(LogTemp,Display,TEXT("Underpass: %s after %.0f s, %.0f of %.0f m ridden, %.1f m below the street at most, %d looks below, %d crashes, %d jumps, ended at (%.0f, %.0f)"),Why,Now-Began,Furthest/100,WayLen/100,-Deepest/100,Below,Crashes,Resets,V->GetActorLocation().X,V->GetActorLocation().Y);
			auto Check=[](bool Passed,const TCHAR* Test)
			{
				if(Passed) { UE_LOG(LogTemp,Display,TEXT("CityCheck PASS %s"),Test); }
				else { UE_LOG(LogTemp,Error,TEXT("CityCheck FAIL %s"),Test); }
			};
			Check(WayLen>0 && Furthest>WayLen-3000,TEXT("rode in one end of the underpass and out of the other"));
			Check(Deepest<-300 && Below>20,TEXT("well below the street"));
			Check(Crashes==0 && Resets==0,TEXT("without a crash or being put back on top"));
			Check(bStayed,TEXT("a reset in the underpass leaves the rider in the underpass"));
			float Ground=0;
			const FVector Here=V->GetActorLocation();
			Check(AMRGeoWorld::GetGroundHeight(Here.X,Here.Y,Ground) && FMath::Abs(Here.Z-Ground)<200,TEXT("back at street level"));
		};
		if (Began<0)
		{
			if (Now>40) { Began=Now; Finish(TEXT("no route")); return; }
			if (Now<6 || Route.Num()<3) return;
			Began=Now; Way=Route;
			for (int32 i=1;i<Way.Num();++i) WayLen+=FVector2f::Distance(Way[i-1],Way[i]);
			const FVector2f D=Way[1]-Way[0];
			V->TeleportRider(FVector2D(Way[0]),FMath::RadiansToDegrees(FMath::Atan2(D.Y,D.X)));
			Last=V->GetActorLocation();
			return;
		}
		const FVector Here=V->GetActorLocation();
		if (Now-Began<1.5) { Last=Here; return; }
		if (RescueAt.IsZero() && FVector::Dist2D(Here,Last)>600) { ++Resets; }
		Last=Here;
		if (V->GetSimState().bCrashed && !bWasCrashed)
		{
			++Crashes;
			float Under=0;
			AMRGeoWorld::GetGroundHeight(Here.X,Here.Y,Under);
			TArray<FHitResult> Hits;
			GetWorld()->SweepMultiByObjectType(Hits,Here,Here+V->GetActorForwardVector()*150,FQuat::Identity,FCollisionObjectQueryParams(FCollisionObjectQueryParams::AllObjects),FCollisionShape::MakeSphere(60),FCollisionQueryParams(NAME_None,false,V));
			FString What;
			for (const auto& H:Hits) What+=FString::Printf(TEXT(" %s/%s n(%.1f %.1f %.1f)"),*GetNameSafe(H.GetActor()),*GetNameSafe(H.GetComponent()),H.ImpactNormal.X,H.ImpactNormal.Y,H.ImpactNormal.Z);
			UE_LOG(LogTemp,Display,TEXT("Underpass: crash at (%.0f, %.0f), %.0f m along, %.1f m from the ground, heading %.0f:%s"),Here.X,Here.Y,Furthest/100,(Here.Z-Under)/100,V->GetActorRotation().Yaw,*What);
		}
		bWasCrashed=V->GetSimState().bCrashed;
		int32 Seg=0; float T=0;
		MRDistanceToPolyline(Way,FVector2D(Here),0,Way.Num()-2,Seg,T);
		double Along=0;
		for (int32 i=0;i<Seg;++i) Along+=FVector2f::Distance(Way[i],Way[i+1]);
		Along+=T*FVector2f::Distance(Way[Seg],Way[Seg+1]);
		Furthest=FMath::Max(Furthest,Along);
		float Ground=0;
		AMRGeoWorld::GetGroundHeight(Here.X,Here.Y,Ground);
		Deepest=FMath::Min(Deepest,Here.Z-Ground);
		Below+=Here.Z<Ground-250;
		MRSim::FRiderInput In;
		if (!Rescued && Here.Z<Ground-300)
		{
			// Stop at the bottom, ask to be put back, and see where that is.
			In.FrontBrake=In.RearBrake=1;
			if (!HeldAt) HeldAt=Now;
			if (RescueAt.IsZero() && Now-HeldAt>4) { RescueAt=Here; V->RequestRespawn(); }
			else if (!RescueAt.IsZero() && Now-HeldAt>8)
			{
				Rescued=1;
				bStayed=FVector::Dist2D(Here,RescueAt)<4000 && Here.Z<Ground-100;
				UE_LOG(LogTemp,Display,TEXT("Underpass: reset %.0f m away, %.1f m below the street"),FVector::Dist2D(Here,RescueAt)/100,(Ground-Here.Z)/100);
				RescueAt=FVector::ZeroVector;
			}
			V->SetRiderInput(In);
			return;
		}
		if (!RescueAt.IsZero() && Now-HeldAt>8) { Rescued=1; RescueAt=FVector::ZeroVector; } // put on the street instead: bStayed says so
		// Aim for a point nine metres on along the route.
		double Left=900; FVector2f Aim=Way.Last();
		for (int32 i=Seg;i+1<Way.Num();++i)
		{
			const FVector2f A=i==Seg?FMath::Lerp(Way[i],Way[i+1],T):Way[i];
			const double L=FVector2f::Distance(A,Way[i+1]);
			if (L>=Left) { Aim=A+(Way[i+1]-A)*float(Left/L); break; }
			Left-=L;
		}
		const double Want=FMath::RadiansToDegrees(FMath::Atan2(Aim.Y-Here.Y,Aim.X-Here.X));
		const float Turn=float(FMath::FindDeltaAngleDegrees(double(V->GetActorRotation().Yaw),Want)),Speed=V->GetSimState().Speed;
		const float Pace=FMath::GetMappedRangeValueClamped(FVector2f(8,40),FVector2f(6.5f,2.5f),FMath::Abs(Turn)); // slow down for bends
		In.Steer=FMath::Clamp(Turn/30.f,-1.f,1.f)*FMath::Min(1.f,4.f/FMath::Max(1.f,Speed));
		In.Throttle=Speed<Pace?.7f:0.f;
		if (Speed>Pace+1) In.RearBrake=.4f;
		V->SetRiderInput(In);
		if (Furthest>WayLen-2500) Finish(TEXT("arrived"));
		else if (Now-Began>150) Finish(TEXT("out of time"));
		return;
	}
	if (FParse::Param(FCommandLine::Get(),TEXT("MRMotorwayCheck")))
	{
		// Start beside a motorway with -StartLatLon and watch it for a minute and a half.
		static int32 Most=0,Samples=0,WrongWay=0,Touching=0,Lanes=0; static double Speeds=0,Fastest=0,Next=0;
		const double Now=GetWorld()->GetTimeSeconds();
		if (Now>25 && Now>=Next)
		{
			Next=Now+.5;
			const auto Cars=Geo->GetCityCars();
			int32 Here=0;
			for (int32 i=0;i<Cars.Num();++i)
			{
				const auto& A=Cars[i];
				WrongWay+=A.bWrongWay;
				if (!A.bMotorway) continue;
				++Here; ++Samples; Speeds+=A.Speed; Fastest=FMath::Max(Fastest,double(A.Speed)); Lanes|=1<<A.Lane;
				for (int32 j=0;j<Cars.Num();++j)
				{
					const FVector D=Cars[j].Pos-A.Pos;
					if (j!=i && FMath::Abs(D.Z)<200 && FMath::Abs(D|A.Forward)<(A.bBus || Cars[j].bBus?600:350) && FMath::Abs(D.X*A.Forward.Y-D.Y*A.Forward.X)<150) ++Touching;
				}
			}
			Most=FMath::Max(Most,Here);
		}
		if (Now<115) return;
		CheckPhase=-1;
		const double Mph=Samples?Speeds/Samples/44.704:0;
		UE_LOG(LogTemp,Display,TEXT("Motorway: %d cars at once, %.0f mph on average, %.0f at most, %d of %d looks touching"),Most,Mph,Fastest/44.704,Touching,Samples);
		auto Check=[](bool Passed,const TCHAR* Test)
		{
			if(Passed) { UE_LOG(LogTemp,Display,TEXT("CityCheck PASS %s"),Test); }
			else { UE_LOG(LogTemp,Error,TEXT("CityCheck FAIL %s"),Test); }
		};
		Check(Most>=6,TEXT("traffic on the motorway"));
		Check(Mph>45 && Mph<72,TEXT("at motorway speed"));
		Check(Lanes==7,TEXT("in all three lanes"));
		Check(WrongWay==0,TEXT("nobody drives the wrong way"));
		Check(Touching<=Samples/100,TEXT("cars keep apart"));
		return;
	}
#endif
	if (FParse::Param(FCommandLine::Get(),TEXT("MRCityShot")))
	{
		// Pictures only, for checking by eye. Combine with -ViewCam and -ShotWeather=0..6.
		int32 ShotWeather=0;
		if (FParse::Value(FCommandLine::Get(),TEXT("ShotWeather="),ShotWeather))
			if (auto* Env=AMRWorldEnvironment::Get(this); Env && int32(Env->GetWeather())!=ShotWeather) Env->SetWeather(EMRWeather(ShotWeather),true);
		if (FParse::Param(FCommandLine::Get(),TEXT("MRShotHurt"))) if (auto* Rider=GetProfile()) Rider->RegionHours={48,48,0,48,0};
		if (FParse::Param(FCommandLine::Get(),TEXT("MRShotWear"))) if (auto* Owner_=GetProfile(); Owner_ && GetVehicle())
		{
			auto& D=Owner_->BikeDamage.FindOrAdd(GetVehicle()->GetVehicleId());
			D.Front=1; D.Rear=.79f; D.Left=.5f; D.Right=1;
		}
		float ShotHour=0;
		if (FParse::Value(FCommandLine::Get(),TEXT("ShotHour="),ShotHour)) if (auto* Env=AMRWorldEnvironment::Get(this)) Env->SetTimeOfDay(ShotHour);
		if (auto* Ride=GetVehicle())
		{
			if (FParse::Param(FCommandLine::Get(),TEXT("MRShotFirst")) && Ride->GetCameraMode()!=EMRCameraMode::FirstPerson) Ride->SetCameraMode(EMRCameraMode::FirstPerson);
			if (FParse::Param(FCommandLine::Get(),TEXT("MRShotFoot")) && !Ride->IsOnFoot() && GetWorld()->GetTimeSeconds()>6) Ride->ToggleOnFoot();
		}
		const int32 Shot=int32(GetWorld()->GetTimeSeconds())/12;
		// Optional short editor-only recovery capture. The marker restricts output to a disposable profile.
		if (FParse::Param(FCommandLine::Get(),TEXT("MRRecoveryCapture")) && CanPlaySolo() &&
			FPaths::FileExists(FPaths::Combine(FPaths::ProjectSavedDir(),TEXT("recovery-test.marker"))))
		{
			const float Time = GetWorld()->GetTimeSeconds();
			if (FParse::Param(FCommandLine::Get(),TEXT("MRRecoveryStatic")))
			{
				P->bMenuMotion = false;
				P->MenuTextSize = 140;
				bMenuPad = true;
			}
			const bool bSoloTest = FParse::Param(FCommandLine::Get(),TEXT("MRRecoverySolo"));
			if (bSoloTest)
			{
				if (!bSoloDrive) SetSoloDrive(true);
				if (Time > 6.1f && Time < 7.f && Arena && !Arena->Sim.Over) Arena->Sim.Hurt(100.f);
			}
			if (FParse::Param(FCommandLine::Get(),TEXT("MRRecoveryPress")) && CheckPhase >= 0)
			{
				if (CheckPhase == 60 || CheckPhase == 62)
				{
					const FName Action = bSoloTest ? TEXT("DriveFire") : TEXT("Respawn");
					const auto* Keys = UMRInputConfig::Get();
					const FKey Key = bMenuPad ? Keys->GetGamepadKey(Action) : Keys->GetKeyboardKey(Action);
					InputKey(FInputKeyParams(Key, CheckPhase == 60 ? IE_Pressed : IE_Released, CheckPhase == 60 ? 1.0 : 0.0, Key.IsGamepadKey()));
				}
			}
			if (Time >= 5 && Time < 12 && CheckPhase < 240)
			{
				const FString File = FString::Printf(TEXT("Recovery%03d.png"),CheckPhase++);
				FScreenshotRequest::RequestScreenshot(FPaths::Combine(FPaths::ProjectSavedDir(),File),false,false);
			}
			return;
		}
		if (FParse::Param(FCommandLine::Get(),TEXT("MRDriveShot"))) { if (!bSoloDrive) SetSoloDrive(true); bDriveDemo=true; }
		if (Shot>CheckPhase)
		{
			CheckPhase=Shot;
			FScreenshotRequest::RequestScreenshot(FPaths::Combine(FPaths::ProjectSavedDir(),FString::Printf(TEXT("City%d.png"),Shot*12)),false,false);
		}
		return;
	}
	if (GetWorld()->GetTimeSeconds()<128) return;
	CheckPhase=-1;
	auto Check=[](bool Passed,const TCHAR* Test)
	{
		if(Passed) { UE_LOG(LogTemp,Display,TEXT("CityCheck PASS %s"),Test); }
		else { UE_LOG(LogTemp,Error,TEXT("CityCheck FAIL %s"),Test); }
	};
	const auto S=Geo->GetCityStats();
	const auto Counts=Geo->ActiveCityCounts();
	Check(Geo->LitSignals()>0,TEXT("signal heads lit"));
	UE_LOG(LogTemp,Display,TEXT("City signs: %d loaded, %d readable from here"),Geo->LoadedSigns(),Geo->ReadableSigns());
	Check(Geo->LoadedSigns()>20,TEXT("street signs built"));
	Check(S.StopsAtRed>0,TEXT("cars stop at red"));
	Check(S.RedLightsRun==0,TEXT("no red lights run"));
	Check(S.Crossed>0,TEXT("pedestrians use crossings"));
	Check(S.UnsafeCrossings==0,TEXT("nobody crossing against a green light"));
	Check(Counts.X>=8 && Counts.Y>=15,TEXT("streets still populated"));
	Check(S.PassedOnGreen>=10,TEXT("traffic flows on green"));
}

// Run only against an isolated -UserDir. No browser, account or networking actions.
void AMRPlayerController::CheckOfflineSystems()
{
	auto* P=GetProfile();
	auto* V=GetVehicle();
	if(!P || !V || CheckPhase>=850) return;
	auto Check=[](bool Passed,const TCHAR* Test)
	{
		if(Passed) { UE_LOG(LogTemp,Display,TEXT("OfflineCheck PASS %s"),Test); }
		else { UE_LOG(LogTemp,Error,TEXT("OfflineCheck FAIL %s"),Test); }
	};
	if (CheckPhase>=687)
	{
		const int Phase=CheckPhase++;
		auto* Env=AMRWorldEnvironment::Get(this);
		if (!Env) return;
#if WITH_DEV_AUTOMATION_TESTS
		if(Phase==815) Check(V->CheckPanelRepair(),TEXT("motorcycle deformation, mist and complete repair"));
		if(Phase==818) Check(V->CheckWalking(),TEXT("get off, walk, turn and remount"));
		if(Phase==824)
		{
			P->Injuries=2;
			V->SelfDestruct();
			Check(V->IsBlown() && V->GetWreckPieces()>=4,TEXT("self-destruct throws the bike apart"));
		}
		if(Phase==836)
		{
			const FMRBodyRig& Rig=V->GetRig();
			Check(Rig.Bodies.Num()==15 && Rig.Lost.Num()>=2 && Rig.Wounds.Num()>=2*Rig.Lost.Num(),TEXT("the rider comes apart at the joints, with a wound on both ends"));
			UE_LOG(LogTemp,Display,TEXT("Self-destruct check: %d pieces lost, %d broken bones, %d wounds"),Rig.Lost.Num(),Rig.Broken.Num(),Rig.Wounds.Num());
			V->RequestRespawn();
			P->Injuries=0;
		}
		if(Phase==839) Check(!V->IsBlown() && !V->GetRig().IsActive() && V->GetRig().Wounds.IsEmpty() && !V->GetSimState().bCrashed,TEXT("whole again after the respawn"));
		if(Phase==841) V->SelfDestruct();
		if(Phase==846)
		{
			Check(V->GetRig().IsActive() && V->GetRig().Lost.IsEmpty() && V->GetRig().Wounds.IsEmpty(),TEXT("injuries can be switched off"));
			P->Injuries=2;
			V->RequestRespawn();
		}
#endif
		if (Phase==687) Env->SetWeather(EMRWeather::Storm,true);
		if (Phase==796)
		{
			const auto* Geo=AMRGeoWorld::Find(this);
			Check(Env->RainLevel()>.8f && Env->GetRoadWetness()>.1f,TEXT("storm builds surface moisture"));
			Check(Env->StrikeCount()>0,TEXT("storm produces lightning"));
			Check(Geo && Geo->AppliedRoadWetness()>.08f,TEXT("wet road shader updated"));
			Env->SetWeather(EMRWeather::Clear,true);
		}
		if (Phase==821) Check(Env->RainLevel()<.6f,TEXT("rain clears gradually"));
		return;
	}
	if (CheckPhase>=663)
	{
		switch (CheckPhase++)
		{
		case 663:
			TuneGravity=.5f;
			StartFreeCamera(true);
			break;
		case 670:
			Check(IsFreeCamera() && bPhotoCapture && TuneTime==.1f && V->LocalRide.GravityScale==.5f,TEXT("photo mode and gravity"));
			ExitFreeCamera();
			Check(!IsFreeCamera() && TuneTime==1 && GetViewTarget()==V,TEXT("restore rider view"));
			StartFreeCamera(false);
			break;
		case 680:
			Check(IsFreeCamera() && !bPhotoCapture,TEXT("free camera"));
			ResetTrainer();
			Check(!IsFreeCamera() && TuneGravity==1 && !bTrainerDirty,TEXT("reset removes camera and gravity"));
			break;
		}
		return;
	}
	if (CheckPhase>=591)
	{
		using namespace MRHandset;
		switch (CheckPhase++)
		{
		case 591:
		{
			// Open it the way a controller player does, from the More page.
			OpenMenu(EMRMenuScreen::Main);
			OpenMenu(EMRMenuScreen::More);
			const auto* Row_=Items.FindByPredicate([](const FMRMenuItem& Item){return Item.Label.ToString()==TEXT("Smartphone");});
			const auto Confirm=Row_?Row_->OnConfirm:TFunction<void()>();
			if(Confirm) Confirm();
			Check(Screen==EMRMenuScreen::Phone,TEXT("phone opens from the menu"));
			Check(PhoneHome() && Items.Num()==MRHandset::AppCount && Items[4].Label.ToString()==TEXT("Map") && Items[7].Label.ToString()==TEXT("Settings"),TEXT("phone home grid"));
		}
			break;
		case 615:
			Check(V->HasHandsetMesh() && V->GetCameraMode()==EMRCameraMode::FirstPerson,TEXT("phone case and first-person view"));
			if (FParse::Param(FCommandLine::Get(),TEXT("MRPhoneShot")))
				FScreenshotRequest::RequestScreenshot(FPaths::Combine(FPaths::ProjectSavedDir(),TEXT("PhoneQA.png")),false,false);
			break;
		case 620:
			Check(Hit(80,540,true,8)==0 && Hit(400,750,true,8)==7 && Hit(80,300,true,8)==0 && Hit(300,300,true,8)==6 && Hit(239,300,true,8)==INDEX_NONE &&
				Hit(132,540,true,8)==INDEX_NONE && Hit(400,750,true,7)==INDEX_NONE && Hit(80,180,false,3)==0 && Hit(80,241,false,3)==INDEX_NONE && Hit(80,250,false,3)==1,TEXT("phone hit targets"));
			OnMenuRight(FInputActionValue()); OnMenuRight(FInputActionValue()); OnMenuDown(FInputActionValue()); OnMenuConfirm(FInputActionValue());
			Check(PhonePage==EPage::Radio && Selected==0,TEXT("controller radio navigation"));
			OnMenuConfirm(FInputActionValue());
			Check(Station==1,TEXT("radio selected"));
			break;
		case 626:
			OnMenuBack(FInputActionValue());
			Check(PhoneHome() && Selected==6,TEXT("phone returns to selected app"));
			OnMenuLeft(FInputActionValue()); OnMenuConfirm(FInputActionValue());
			Check(PhonePage==EPage::Web && Items.Num()>=2,TEXT("web menu and external fallback"));
			break;
		case 632:
			OnMenuBack(FInputActionValue()); OnMenuUp(FInputActionValue()); OnMenuLeft(FInputActionValue()); OnMenuConfirm(FInputActionValue());
			Check(PhonePage==EPage::Vehicle && Items.Num()>=4,TEXT("phone shows current vehicle"));
			break;
		case 644:
			OnMenuBack(FInputActionValue()); OnMenuLeft(FInputActionValue()); OnMenuDown(FInputActionValue()); OnMenuConfirm(FInputActionValue());
			OnMenuConfirm(FInputActionValue());
			Check(PhonePage==EPage::Settings && P->bPhoneLight,TEXT("phone light theme"));
			break;
		case 650:
			OnMenuConfirm(FInputActionValue()); LocalKey(EKeys::P);
			Check(!IsMenuOpen() && Station==1 && V->GetCameraMode()==EMRCameraMode::ThirdPerson,TEXT("close phone preserves station"));
			RadioTrack=0; Media(true);
			Check(Station==1 && RadioTrack==1 && NoticeText==TrackName() && NoticeText.Contains(TEXT("/")),TEXT("next track with title and artist"));
			Media(false);
			Check(bRadioPause && Station==1 && RadioTrack==1,TEXT("pause keeps the track"));
			Media(false);
			Check(!bRadioPause && !RadioBulletin().IsEmpty() && RadioBulletin().StartsWith(RadioName()),TEXT("station bulletin"));
			RadioTrack=0;
			Station=0;break;
		}
		return;
	}
	if (CheckPhase==590)
	{
		++CheckPhase;
		const int Original=P->TrafficPercent;
		for (auto Key:{EKeys::N,EKeys::O,EKeys::T,EKeys::R,EKeys::A,EKeys::F,EKeys::F,EKeys::I,EKeys::C}) LocalKey(Key);
		Check(TrafficHidden() && P->TrafficPercent==Original && ShortcutDue==0,TEXT("traffic override preserves settings"));
		ResetTrainer();
		Check(!TrafficHidden(),TEXT("traffic override reset"));
		P->bTraffic=false;
		Check(TrafficHidden() && P->TrafficPercent==Original,TEXT("traffic switch hides cars and keeps the amount"));
		P->bTraffic=true;
		{
			const float WasStamina=Stamina.Level;
			Stamina.Level=.1f; bInfiniteStamina=true; bTrainerDirty=true;
			TickLocalSystems(.01f);
			Check(Stamina.Level==1 && V->LocalRide.Legs==1,TEXT("infinite stamina"));
			ResetTrainer();
			Stamina.Level=0; Stamina.Winded=true;
			TickLocalSystems(.01f);
			Check(!bInfiniteStamina && !Stamina.CanSprint() && V->LocalRide.Legs<.6f,TEXT("tired rider has less leg power"));
			Stamina={}; Stamina.Level=WasStamina;
		}
		const int32 OriginalStation=Station;
		Station=1;
		P->SoloCodes.Add(TEXT("HEALME"),TEXT("NLMED"));
		P->RecoveryHours=3;
		for (auto Key:{EKeys::N,EKeys::L,EKeys::M,EKeys::E,EKeys::D}) LocalKey(Key);
		Check(P->RecoveryHours==0 && Station==1 && !bMapOpen && !bRadioPause && ShortcutDue==0,TEXT("rebound code avoids map and media"));
		Station=OriginalStation; P->SoloCodes.Remove(TEXT("HEALME"));
		ResetTrainer(); LocalKey(EKeys::F5);
		Selected=Items.IndexOfByPredicate([this](const FMRMenuItem& Item){return Item.EditText==&CodeDraft;});
		if (Selected!=INDEX_NONE)
		{
			CodeDraft=TEXT("slowtime"); OnMenuConfirm(FInputActionValue());
		}
		Check(!IsMenuOpen() && TuneTime==.4f,TEXT("trainer code field activates"));
		ResetTrainer();
		return;
	}
	if (CheckPhase>=433)
	{
		const int32 Phase=CheckPhase++;
		const auto* Geo=AMRGeoWorld::Find(this);
		if (Phase==494)
		{
			const auto Graph=FMRRouteGraph::Get();
			Check(Graph && Graph->DeckZ.Num()>0,TEXT("bridge metadata"));
			int32 Reachable=0;
			for(const auto& Place:MRLandmarks::Places)
			{
				FMRRouteGraph::FSnap Snap;
				if(Graph && Graph->Snap(MRLandmarks::Location(Place),12000,Snap)) ++Reachable;
				else { UE_LOG(LogTemp,Warning,TEXT("No road within 120 m of %s"),Place.Name); }
			}
			Check(Reachable==UE_ARRAY_COUNT(MRLandmarks::Places),TEXT("every landmark has a road to arrive on"));
			Check(Geo && Geo->LoadedVents()>0,TEXT("street vents near Piccadilly"));
			Check(Geo && Geo->LoadedBoxJunctions()>0,TEXT("box junctions at signalled crossroads"));
			if(const auto Lights=FMRSignals::Get()) for(const auto& Box:Lights->BoxesIn)
				if(Box.Value.C.Size()<90000) { UE_LOG(LogTemp,Display,TEXT("Box junction at %.0f,%.0f"),Box.Value.C.X,Box.Value.C.Y); }
			for(const auto& Stop:MRService::Stops)
			{
				FMRRouteGraph::FSnap Snap;
				Check(Graph && Graph->Snap(Stop.Location,MRService::Radius,Snap) &&
					MRService::CanService(FVector2D(Snap.P),0) && !MRService::CanService(Stop.Location,-1),
					TEXT("garage road access and parking"));
			}
			const auto Counts=Geo?Geo->ActiveCityCounts():FIntPoint(0,0);
			Check(Counts.X>0 && Counts.Y>0,TEXT("traffic and pedestrians active"));
			Check(Geo && Geo->VisibleTramSections()>0,TEXT("city tram visible near Piccadilly"));
			P->TrafficPercent=P->PedestrianPercent=P->TramFrequency=0;
		}
		if (Phase==501)
		{
			Check(Geo && Geo->ActiveCityCounts()==FIntPoint(0,0),TEXT("zero density clears both pools"));
			Check(Geo && !Geo->VisibleTramSections(),TEXT("tram switch off"));
			P->TramFrequency=2;
			P->TrafficPercent=P->PedestrianPercent=100;
		}
		if (Phase==589)
		{
			const auto Counts=Geo?Geo->ActiveCityCounts():FIntPoint(0,0);
			Check(Counts.X>0 && Counts.X<=24 && Counts.Y>0 && Counts.Y<=40,TEXT("full density repopulates within budget"));
			P->TrafficPercent=45; P->PedestrianPercent=40;
		}
		return;
	}
	if (CheckPhase==431)
	{
		++CheckPhase;
		SetWaypoint(FVector2D(52248,-18144));
		TeleportToWaypoint();
		Check(!bHasWaypoint && FVector2D::Distance(FVector2D(V->GetActorLocation()),FVector2D(52248,-18144))<30000,TEXT("map travel"));
		return;
	}
	if (CheckPhase==432)
	{
		++CheckPhase;
		SetSoloDrive(true); ChangeClock(.5f); TuneGrip=1.4f; bNoFall=true;
		OpenMenu(EMRMenuScreen::Browser);
		Check(!bSoloDrive && !bNoFall && TuneTime==1 && TuneGrip==1 && !bTrainerDirty,TEXT("network browser reset"));
		CloseMenu();
		return;
	}
	if (CheckPhase>=11)
	{
		// Give the streaming system time to settle between genuine trainer selections.
		const int32 Frame=CheckPhase++ - 11;
		if (Frame%70!=40 && Frame%70!=67) return;
		struct FTarget { const TCHAR* Name; FVector2D Centre; };
		static const FTarget Targets[]={
			{TEXT("Beetham Tower"),{-38000,41000}}, {TEXT("Northern Quarter"),{58000,-46000}},
			{TEXT("Piccadilly Gardens"),{52248,-18144}}, {TEXT("Deansgate"),{-29600,13000}},
			{TEXT("Castlefield"),{-70500,52000}}, {TEXT("Manchester Town Hall"),{0,0}}
		};
		const auto& Target=Targets[Frame/70];
		if (Frame%70==40)
		{
			if (IsMenuOpen()) CloseMenu();
			LocalKey(EKeys::F5);
			Selected=Items.IndexOfByPredicate([&](const FMRMenuItem& I){return I.Label.ToString()==Target.Name;});
			if (Selected!=INDEX_NONE) OnMenuConfirm(FInputActionValue());
			else { Selected=0; Check(false,Target.Name); }
		}
		else
		{
			const FVector Location=V->GetActorLocation();
			auto* Geo=AMRGeoWorld::Find(this);
			float Z=0;
			const bool Ground=Geo && Geo->IsGroundReadyAt(Location) && Geo->GetGroundHeight(Location.X,Location.Y,Z);
			Check(!IsMenuOpen() && Ground && FMath::Abs(Location.Z-Z)<250 &&
				FVector2D::Distance(FVector2D(Location),Target.Centre)<22000,Target.Name);
			if (IsMenuOpen()) CloseMenu();
		}
		return;
	}
	switch(CheckPhase++)
	{
	case 0: Check(CanPlaySolo(),TEXT("standalone")); LocalKey(EKeys::F5);break;
	case 1: Check(Screen==EMRMenuScreen::Trainer && Items.Num()>10,TEXT("trainer menu"));CloseMenu();LocalKey(EKeys::P);break;
	case 2: Check(Screen==EMRMenuScreen::Phone && V->GetCameraMode()==EMRCameraMode::FirstPerson,TEXT("phone camera"));
		Check(!LocalKey(EKeys::N),TEXT("menu media suppression"));CloseMenu();break;
	case 3: Check(V->GetCameraMode()==EMRCameraMode::ThirdPerson,TEXT("camera return"));SetSoloDrive(true);break;
	case 4: Check(HasDriveGuns(),TEXT("ring challenge"));
	{
		auto* Input=GetLocalPlayer()->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>();
		const auto* Keys=UMRInputConfig::Get();
		Check(Arena && DriveSave && GetPlayMode()==MRSim::EPlayMode::DriveBy && Input->HasMappingContext(Keys->CombatContext),TEXT("drive by starts its own systems"));
		Check(!GetRules().Travel && !GetRules().Phone && !GetRules().FreeCamera && !GetRules().Records,TEXT("drive by rules"));
		OpenMenu(EMRMenuScreen::Trainer);
		auto Combat=[this](){return Items.ContainsByPredicate([](const FMRMenuItem& I){return I.Label.ToString().StartsWith(TEXT("Drive By"));});};
		const bool Listed=Combat();
		CloseMenu();
		DriveAssist.FullCharge=true; SetDriveSlow(true);
		if(Arena) { Arena->Sim.Score=750; Arena->Sim.Wave=2; }
		const int32 RidingBest=P->BestTrickScore;
		TWeakObjectPtr<AMRDriveByArena> Gone=Arena;
		SetSoloDrive(false);
		Check(!Arena && !DriveSave && (!Gone.IsValid() || Gone->IsActorBeingDestroyed()) && !Input->HasMappingContext(Keys->CombatContext) &&
			!DriveAssist.FullCharge && UGameplayStatics::GetGlobalTimeDilation(this)==1.f,TEXT("leaving drive by removes everything"));
		const auto* SavedDrive=Cast<UMRDriveBySave>(UGameplayStatics::LoadGameFromSlot(UMRDriveBySave::SlotName,0));
		Check(SavedDrive && SavedDrive->BestScore==750 && SavedDrive->Career==750 && P->BestTrickScore==RidingBest,TEXT("drive by progress is separate"));
		OpenMenu(EMRMenuScreen::Trainer);
		Check(Listed && !Combat(),TEXT("combat trainer rows only in drive by"));
		CloseMenu();
	} P->RepairBike(V->GetVehicleId()); P->BikeWear.Add(V->GetVehicleId(),.7f); P->RecoveryHours=8; SaveProfile(); break;
	case 5:
	{
		auto* Loaded=Cast<UMRSaveGame>(UGameplayStatics::LoadGameFromSlot(UMRSaveGame::SlotName,0));
		Check(Loaded && Loaded->RecoveryHours==8 && Loaded->BikeWear.FindRef(V->GetVehicleId())==.7f,TEXT("save round trip"));
		const auto BikeId=V->GetVehicleId();
		Check(Loaded && Loaded->ReadDamage(BikeId).Rear==.7f,TEXT("legacy damage import"));
		P->RecordDamage(BikeId,{10,0,.4f,true,true});
		P->RecordCondition({10,0,.4f,true,true});
		P->RecordCondition({6,0,-.4f,false,true});
		const float Before=P->RegionHours[1];
		P->AdvanceRecovery(15);
		P->UseTyres(BikeId,.25f);
		Check(P->RegionHours[0]>P->RegionHours[1] && P->RegionHours[1]<Before && P->RegionHours[2]==0,TEXT("independent region recovery"));
		SaveProfile();
		Loaded=Cast<UMRSaveGame>(UGameplayStatics::LoadGameFromSlot(UMRSaveGame::SlotName,0));
		Check(Loaded && Loaded->ReadDamage(BikeId).Front>Loaded->ReadDamage(BikeId).Rear &&
			Loaded->BikeAlignment.FindRef(BikeId)>.3f,TEXT("component damage persistence"));
		Check(Loaded && Loaded->RegionHours==P->RegionHours && Loaded->ClothingDirt>0,TEXT("condition and dirt persistence"));
		Check(Loaded && Loaded->ReadDamage(BikeId).Right>Loaded->ReadDamage(BikeId).Left,TEXT("sided panel wear persistence"));
		Check(Loaded && FMath::IsNearlyEqual(Loaded->ReadDamage(BikeId).Tyre,.25f,.02f) && Loaded->ReadDamage(BikeId).Front>0,TEXT("tyre wear persistence"));
		for(auto K:{EKeys::F,EKeys::I,EKeys::X,EKeys::B,EKeys::I,EKeys::K,EKeys::E}) LocalKey(K);
		Check(!P->BikeWear.Contains(BikeId) && !P->BikeDamage.Contains(BikeId) &&
			!P->BikeAlignment.Contains(BikeId) && P->ReadDamage(BikeId).Average()==0 && P->ReadDamage(BikeId).Tyre==0,TEXT("repair code"));break;
	}
	case 6:
		for(auto K:{EKeys::H,EKeys::E,EKeys::A,EKeys::L,EKeys::M,EKeys::E})
		{
			LocalKey(K);
		}
		Check(P->RecoveryHours==0 && P->RegionHours.IsEmpty() && P->ClothingDirt>0,TEXT("recovery code"));ChangeClock(.5f);bActivityActive=true;ActivityDestination=FVector2D(9000000,9000000);break;
	case 7:
	{
		Check(!CanPlaySolo() && !bTrainerDirty && TuneTime==1,TEXT("timed mode reset"));
		SetWaypoint(FVector2D(-70500,52000));
		const auto Before=V->GetActorLocation();
		TeleportToWaypoint();
		Check(bHasWaypoint && V->GetActorLocation().Equals(Before),TEXT("timed route blocks map travel"));
		SetSoloDrive(true); ChangeClock(.2f);
		Check(!LocalKey(EKeys::F5) && !IsMenuOpen() && !bSoloDrive && TuneTime==1,TEXT("timed route blocks trainer and ring"));
		ClearWaypoint(); bActivityActive=false; break;
	}
	case 8: Check(CanPlaySolo() && !HasDriveGuns(),TEXT("return to free roam"));OpenMenu(EMRMenuScreen::Codes);break;
	case 9:
		Check(Items.Num()==8 && Items[1].EditText,TEXT("code bindings"));
		CloseMenu();LocalKey(EKeys::F5);break;
	case 10:
		Check(Items.ContainsByPredicate([](const FMRMenuItem& I){return I.Label.ToString()==TEXT("Castlefield");}),TEXT("landmark list"));
		CloseMenu();break;
	}
}
#endif
