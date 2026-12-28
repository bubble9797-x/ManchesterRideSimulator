// The pages for player servers: the list, the password box and your own server. The server decides everything.
#include "Core/MRPlayerController.h"

#include "Core/MRSaveGame.h"
#include "Net/MRServerClient.h"
#include "World/MRWorldEnvironment.h"
#include "InputActionValue.h"

FString AMRPlayerController::MyRoomName() const
{
	const UMRSaveGame* P = GetProfile();
	const UMRServerClient* SC = GetServer();
	if (P && !P->RoomName.TrimStartAndEnd().IsEmpty()) return P->RoomName.TrimStartAndEnd();
	const FString Me = SC ? (SC->IsOnline() ? SC->GetMyName() : SC->GetSavedUser()) : FString();
	return Me.IsEmpty() ? FString(TEXT("My server")) : Me + TEXT("'s server");
}

void AMRPlayerController::BuildRooms()
{
	UMRSaveGame* P = GetProfile();
	UMRServerClient* SC = GetServer();
	if (!P || !SC) return;
	StatusIcon = TEXT("cloud");
	auto Add = [this](const FString& Icon, const FString& Label, const FString& Value, TFunction<void()> Confirm, TFunction<void(int32)> Adjust = nullptr) -> FMRMenuItem&
	{
		FMRMenuItem& I = Items.AddDefaulted_GetRef();
		I.Icon = Icon; I.Label = FText::FromString(Label); I.Value = FText::FromString(Value);
		I.OnConfirm = MoveTemp(Confirm); I.OnAdjust = MoveTemp(Adjust);
		return I;
	};
	auto Open = [&](const FString& Icon, const FString& Label, EMRMenuScreen To, const FString& Help = FString()) -> FMRMenuItem&
	{
		FMRMenuItem& I = Add(Icon, Label, FString(), [this, To]() { OpenMenu(To); });
		I.bOpens = true; I.Help = Help;
		return I;
	};
	auto Info = [&](const FString& Label, const FString& Value = FString()) -> FMRMenuItem&
	{
		FMRMenuItem& I = Add(FString(), Label, Value, nullptr);
		I.bEnabled = false;
		return I;
	};
	auto Problem = [&]()
	{
		if (SC->GetState() == EMRServerState::Failed && !SC->GetErrorText().IsEmpty()) Info(SC->GetErrorText().ToString()).Extra = TEXT("!");
	};
	auto SignIn = [&](const FString& Why) // both pages need your account
	{
		Problem();
		if (SC->IsBusy())
		{
			Info(SC->GetStatusText().ToString());
			Add(TEXT("close"), TEXT("Cancel"), FString(), [SC]() { SC->Disconnect(); });
			return;
		}
		Info(Why);
		if (SC->HasSavedLogin() && !SC->IsKeyMismatch())
			Add(TEXT("play"), FString::Printf(TEXT("Sign in as %s"), *SC->GetSavedUser()), FString(), [SC]() { SC->Connect(EMRLoginMode::Saved, FString(), FString()); });
		else Open(TEXT("globe"), TEXT("Log in or create an account"), EMRMenuScreen::Server, TEXT("It takes a name and a password."));
	};
	const FMRRoom& Here = SC->GetRoom();
	const bool bOld = SC->IsOnline() && !SC->HasRooms();
	const TCHAR* Modes[] = { TEXT("Free roam"), TEXT("Heroes & Villains"), TEXT("Drive By") };
	const TCHAR* About[] = { TEXT("Ride together, with your own weather and time."), TEXT("Everyone picks a hero or villain. First side to twelve wins."), TEXT("Stay on the bike and break the other riders' shields. First to ten wins.") };

	if (Screen == EMRMenuScreen::RoomPassword)
	{
		Title = FText::FromString(RoomTarget.Name);
		FMRMenuItem& Word = Add(FString(), TEXT("Password"), TEXT("Ask the host"), nullptr);
		Word.EditText = &RoomPassDraft; Word.MaxLen = 32; Word.bPassword = true;
		const auto Go = [this, SC]() { SC->JoinRoom(RoomTarget.Id, RoomPassDraft); };
		Word.OnConfirm = Go;
		Add(TEXT("play"), TEXT("Join"), FString(), Go);
		Info(TEXT("Hosted by"), RoomTarget.Host).bRule = true;
		return;
	}

	if (Screen == EMRMenuScreen::HostRoom)
	{
		const bool bMine = SC->HasRooms() && Here.bMine;
		Title = FText::FromString(bMine ? TEXT("Your server") : TEXT("Host a server"));
		if (bOld) { Info(SC->LacksRooms() ? TEXT("The Manchester server needs an update before it can run player servers.") : TEXT("One moment.")); }
		else
		{
			FMRMenuItem& Name = Add(FString(), TEXT("Name"), MyRoomName(), [this]() { MoveSelection(+1); });
			Name.EditText = &P->RoomName; Name.MaxLen = 32;
			FMRMenuItem& Word = Add(FString(), TEXT("Password"), TEXT("None"), [this]() { MoveSelection(+1); });
			Word.EditText = &RoomPassDraft; Word.MaxLen = 32; Word.bPassword = true;
			Word.Help = TEXT("Leave it empty to let anyone in.");
			Add(FString(), TEXT("Most riders"), FString::FromInt(P->RoomMax), nullptr, [P](int32 D) { P->RoomMax = FMath::Clamp(P->RoomMax + D, 2, 64); });
			Add(FString(), TEXT("Game"), Modes[FMath::Min<int32>(P->RoomMode, 2)], nullptr, [P](int32 D) { P->RoomMode = uint8((FMath::Min<int32>(P->RoomMode, 2) + D + 3) % 3); }).Help = About[FMath::Min<int32>(P->RoomMode, 2)];
			const auto Start = [this, SC, P]() { SaveProfile(); SC->HostRoom(MyRoomName(), RoomPassDraft, P->RoomMax, P->RoomMode); };
			if (bMine)
			{
				Add(TEXT("check"), TEXT("Save changes"), FString(), Start);
				const AMRWorldEnvironment* Env = AMRWorldEnvironment::Get(this);
				if (Env)
				{
					const int32 Sky = int32(Env->GetWeather()), Minutes = int32(Env->GetTimeOfDayHours() * 60.f) % 1440;
					FMRMenuItem& W = Add(TEXT("cloud"), TEXT("Weather"), AMRWorldEnvironment::WeatherName(Env->GetWeather()).ToString(), nullptr, [SC, Sky](int32 D) { SC->SetRoomSky((Sky + D + 6) % 6, -1.f); });
					W.bRule = true; W.Help = TEXT("For everyone on your server.");
					Add(TEXT("timer"), TEXT("Time of day"), FString::Printf(TEXT("%02d:%02d"), Minutes / 60, Minutes % 60), nullptr,
						[SC, Hour = Minutes / 60](int32 D) { SC->SetRoomSky(-1, float((Hour + D + 24) % 24)); }).Help = TEXT("For everyone on your server.");
				}
				TArray<FString> Names;
				for (const auto& R : SC->GetRiders()) Names.Add(R.Value.Name);
				Names.Sort();
				for (const FString& N : Names)
				{
					const bool bReady = Armed == N && FPlatformTime::Seconds() < ResetArmed;
					Add(TEXT("close"), bReady ? FString(TEXT("Press again to remove")) : FString::Printf(TEXT("Remove %s"), *N), FString(), [this, SC, N]()
					{
						if (Armed != N || FPlatformTime::Seconds() >= ResetArmed) { Armed = N; ResetArmed = FPlatformTime::Seconds() + 4.; return; }
						Armed.Reset(); ResetArmed = 0;
						SC->KickFromRoom(N);
					}).Help = TEXT("They go back to the main server and can't come back to this one.");
				}
				Info(TEXT("Riders here"), SC->RiderCount()).bRule = true;
				Add(TEXT("exit"), TEXT("Close your server"), FString(), [SC]() { SC->CloseRoom(); }).Help = TEXT("Everyone goes back to the main server.");
				return;
			}
			if (SC->IsOnline() || (SC->HasSavedLogin() && !SC->IsKeyMismatch() && !SC->IsBusy()))
				Add(TEXT("play"), TEXT("Open my server"), FString(), Start).Help = TEXT("It appears in everyone's server list. Nothing else to install or set up.");
			if (!SC->IsOnline() && (SC->IsBusy() || !SC->HasSavedLogin() || SC->IsKeyMismatch())) SignIn(TEXT("Hosting uses your Manchester server account."));
			else Problem();
			Info(TEXT("It stays open while anyone is on it, and closes five minutes after the last rider leaves.")).bRule = true;
		}
		if (!SC->IsOnline() && !SC->IsBusy())
			Open(TEXT("server"), TEXT("Host on this PC instead"), EMRMenuScreen::Host, TEXT("For your own public address or tunnel. It is not listed."));
		return;
	}

	// ---- The first tab of the server browser ----
	if (!SC->IsOnline()) { SignIn(TEXT("Sign in to see the servers other riders are hosting.")); return; }
	if (bOld) { Info(SC->LacksRooms() ? TEXT("The Manchester server needs an update before it can list player servers.") : TEXT("Loading servers.")); return; }
	SC->AskForRooms();
	ConfirmHint = TEXT("Join");
	Add(TEXT("globe"), SC->GetServerName(), Here.Id ? FString() : FString(TEXT("You are here")), [this, SC]()
	{
		if (SC->GetRoom().Id) SC->LeaveRoom();
		else CloseMenu();
	}).Help = TEXT("The main server. Everyone starts here.");
	bool bAny = false, bHosted = false;
	for (const FMRRoom& R : SC->GetRooms())
	{
		const bool bHere = R.Id == Here.Id;
		FMRMenuItem& I = Add(R.bLocked ? TEXT("lock") : R.Mode == 2 ? TEXT("road") : R.Mode ? TEXT("star") : TEXT("server"), R.Name, bHere ? FString(TEXT("You are here")) : FString::Printf(TEXT("%d / %d"), R.Riders, R.Max), [this, SC, R, bHere]()
		{
			if (bHere) { CloseMenu(); return; }
			if (!R.bLocked || R.bMine) { SC->JoinRoom(R.Id, FString()); return; }
			RoomTarget = { R.Id, R.Name, R.Host };
			RoomPassDraft.Reset();
			OpenMenu(EMRMenuScreen::RoomPassword);
		});
		I.bRule = !bAny;
		bAny = true;
		if (R.bOwn) { I.Help = FString(TEXT("Always open. ")) + About[FMath::Min<int32>(R.Mode, 2)]; continue; }
		bHosted = true;
		I.Help = FString::Printf(TEXT("%s, hosted by %s.%s"), Modes[FMath::Min<int32>(R.Mode, 2)], R.bMine ? TEXT("you") : *R.Host, R.bLocked ? TEXT(" Needs a password.") : TEXT(""));
	}
	if (!bHosted) Info(TEXT("Nobody is hosting right now. Open the first one.")).bRule = true;
	Open(TEXT("add"), Here.bMine ? TEXT("Your server") : TEXT("Host a server"), EMRMenuScreen::HostRoom).bRule = true;
}
