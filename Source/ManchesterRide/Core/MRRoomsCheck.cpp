// Three real game clients on a throwaway loopback server: Anna hosts, Ben finds her server and joins it, Cat stays on the
// main one. Everything goes through the menu pages. Run by Tools/server/test_friends.ps1 -Check Rooms.
#include "Core/MRPlayerController.h"

#include "Core/MRSaveGame.h"
#include "Net/MRServerClient.h"
#include "Vehicles/MRRideVehicle.h"
#include "World/MRWorldEnvironment.h"
#include "InputActionValue.h"
#include "Misc/CommandLine.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

#if WITH_EDITOR && SINGLE_PLAYER_OFFLINE
void AMRPlayerController::CheckRooms()
{
	UMRServerClient* SC = GetServer();
	UMRSaveGame* P = GetProfile();
	AMRWorldEnvironment* Env = AMRWorldEnvironment::Get(this);
	if (CheckPhase < 0 || !SC || !P || !Env) return;
	FString Who;
	FParse::Value(FCommandLine::Get(), TEXT("MRRoomsCheck="), Who);
	auto Report = [&](bool bPassed, const FString& Test)
	{
		if (bPassed) { UE_LOG(LogTemp, Display, TEXT("RoomsCheck PASS %s: %s"), *Who, *Test); }
		else { UE_LOG(LogTemp, Error, TEXT("RoomsCheck FAIL %s: %s"), *Who, *Test); }
	};
	auto Finish = [&]() { UE_LOG(LogTemp, Display, TEXT("RoomsCheck finished %s"), *Who); SC->Disconnect(); CheckPhase = -1; ConsoleCommand(TEXT("quit")); };
	const double Now = FPlatformTime::Seconds();
	auto Next = [&]() { ++CheckPhase; CheckSince = Now; };
	auto Waited = [&](double Seconds) { return Now - CheckSince > Seconds; };
	auto Here = [&](const TCHAR* Name) { for (const auto& R : SC->GetRiders()) if (R.Value.Name == Name) return true; return false; };
	auto Said = [&](const TCHAR* Text) { for (const FMRChatLine& L : SC->GetChat()) if (L.Text.Contains(Text)) return true; return false; };
	auto Shot = [&](const TCHAR* Name) { if (FApp::CanEverRender()) FScreenshotRequest::RequestScreenshot(FPaths::Combine(FPaths::ProjectSavedDir(), FString::Printf(TEXT("%s.png"), Name)), false, false); };
	auto Show = [&](EMRMenuScreen Page, int32 Tab = 0) { CloseMenu(); OpenMenu(Page); if (TabNames.Num()) SelectTab(Tab); };
	/** Presses the row with this label on the open page. */
	auto Press = [&](const FString& Label)
	{
		RebuildMenu();
		const int32 Row = Items.IndexOfByPredicate([&](const FMRMenuItem& I) { return I.bEnabled && I.Label.ToString() == Label; });
		if (Row == INDEX_NONE) { Report(false, FString::Printf(TEXT("no row called %s"), *Label)); return false; }
		Selected = Row;
		OnMenuConfirm(FInputActionValue());
		return true;
	};
	auto Type = [&](const TCHAR* Text) { Selected = 0; for (const TCHAR C : FString(Text)) HandleTextChar(C); };
	const TCHAR* const Place = TEXT("Canal Street Crew");

	if (CheckPhase == 0)
	{
		if (!SC->GetAddress().StartsWith(TEXT("127.0.0.1:")) || SC->HasSavedLogin()) { Report(false, TEXT("needs a fresh profile and a loopback server")); CheckPhase = -1; ConsoleCommand(TEXT("quit")); return; }
		Env->SetWeather(EMRWeather::Clear, true);
		SC->Connect(EMRLoginMode::Register, Who, FGuid::NewGuid().ToString(EGuidFormats::Digits), true);
		Next();
		return;
	}
	if (Waited(120.)) { Report(false, FString::Printf(TEXT("timed out at step %d"), CheckPhase)); Finish(); return; }

	if (Who == TEXT("Anna")) switch (CheckPhase)
	{
	case 1:
		if (!SC->HasRooms() || !Here(TEXT("Ben")) || !Here(TEXT("Cat")) || !Waited(3.)) return;
		Show(EMRMenuScreen::Multiplayer);
		Press(TEXT("Host a server"));
		Report(Screen == EMRMenuScreen::HostRoom && MyRoomName() == TEXT("Anna's server"), TEXT("the page opens with a name filled in"));
		Type(Place);
		RoomPassDraft = TEXT("hush");
		Press(TEXT("Open my server"));
		Next(); break;
	case 2:
		if (!SC->GetRoom().bMine || !Waited(1.)) return;
		Report(SC->GetRoom().Name == Place && SC->GetRiders().IsEmpty(), TEXT("the new server has its name and starts empty"));
		Next(); break;
	case 3:
	{
		if (!Here(TEXT("Ben")) || !Waited(2.)) return;
		Report(!Here(TEXT("Cat")), TEXT("only the rider who joined is there"));
		Show(EMRMenuScreen::HostRoom);
		const int32 Row = Items.IndexOfByPredicate([](const FMRMenuItem& I) { return I.Label.ToString() == TEXT("Weather"); });
		if (Row == INDEX_NONE) { Report(false, TEXT("the host has a weather row")); Finish(); return; }
		Selected = Row;
		OnMenuRight(FInputActionValue()); // clear to cloudy
		Next(); break;
	}
	case 4: if (!Said(TEXT("hello from Ben")) || !Waited(6.)) return; Report(true, TEXT("chat arrives inside the server")); Show(EMRMenuScreen::HostRoom); Press(TEXT("Remove Ben")); Next(); break;
	case 5: if (!Waited(.5)) return; Report(Here(TEXT("Ben")), TEXT("one press removes nobody")); Press(TEXT("Press again to remove")); Next(); break;
	case 6: if (Here(TEXT("Ben")) || !Waited(8.)) return; Report(SC->GetRoom().bMine, TEXT("the host removed a rider and stayed")); Show(EMRMenuScreen::HostRoom); Press(TEXT("Close your server")); Next(); break;
	case 7: if (SC->GetRoom().Id || !Here(TEXT("Ben")) || !Here(TEXT("Cat"))) return; Report(true, TEXT("closing brings everyone back together")); Next(); break;
	default: if (Waited(4.)) Finish(); break;
	}
	else if (Who == TEXT("Ben")) switch (CheckPhase)
	{
	case 1: if (!SC->HasRooms() || !Here(TEXT("Anna"))) return; Show(EMRMenuScreen::Browser); Next(); break;
	case 2:
	{
		const FMRRoom* R = SC->GetRooms().FindByPredicate([&](const FMRRoom& E) { return E.Name == Place; });
		if (!R || !Waited(2.)) return;
		Report(R->bLocked && !R->bMine && R->Host == TEXT("Anna"), TEXT("the server is in the browser with its host and lock"));
		Shot(TEXT("Rooms-1-Browser"));
		Next(); break;
	}
	case 3: if (!Waited(1.)) return; Press(Place); Report(Screen == EMRMenuScreen::RoomPassword, TEXT("a locked server asks for its password")); Type(TEXT("wrong")); Press(TEXT("Join")); Next(); break;
	case 4: if (!Waited(2.)) return; Report(!SC->GetRoom().Id && SC->WasRefused(), TEXT("a wrong password keeps you out")); Shot(TEXT("Rooms-2-Password")); Next(); break;
	case 5: if (!Waited(1.)) return; RoomPassDraft.Reset(); Type(TEXT("hush")); Press(TEXT("Join")); Next(); break;
	case 6:
		if (!SC->GetRoom().Id || !Here(TEXT("Anna")) || !Waited(1.)) return;
		Report(!Here(TEXT("Cat")) && !IsMenuOpen(), TEXT("the right password joins it and the menu closes"));
		SC->SendChat(TEXT("hello from Ben"));
		Next(); break;
	case 7: if (Env->GetWeather() != EMRWeather::Cloudy) return; Report(true, TEXT("the host's weather arrives")); Shot(TEXT("Rooms-3-Riding")); Next(); break;
	case 8: if (SC->GetRoom().Id || !Here(TEXT("Cat"))) return; Report(Env->GetWeather() == EMRWeather::Clear, TEXT("after being removed your own weather is back")); Next(); break;
	case 9:
		if (!Waited(1.)) return;
		for (const FMRRoom& R : SC->GetRooms()) if (R.Name == Place) SC->JoinRoom(R.Id, TEXT("hush"));
		Next(); break;
	case 10: if (!Waited(2.)) return; Report(!SC->GetRoom().Id && SC->WasRefused(), TEXT("a removed rider can't come back")); Show(EMRMenuScreen::HostRoom); Next(); break;
	case 11: if (!Waited(2.)) return; Shot(TEXT("Rooms-4-Host")); Next(); break;
	case 12: if (!Waited(1.)) return; Show(EMRMenuScreen::Multiplayer); Next(); break;
	case 13: if (!Waited(2.)) return; Shot(TEXT("Rooms-5-Multiplayer")); Next(); break;
	default: if (Waited(5.)) Finish(); break;
	}
	else switch (CheckPhase) // Cat stays where she is
	{
	case 1: if (SC->HasRooms() && Here(TEXT("Anna")) && Here(TEXT("Ben"))) Next(); break;
	case 2: if (!Here(TEXT("Anna")) && !Here(TEXT("Ben"))) { Report(true, TEXT("riders on another server leave this one")); Next(); } break;
	default:
		if (!Here(TEXT("Anna")) || !Here(TEXT("Ben")) || !Waited(2.)) return;
		Report(!Said(TEXT("hello from Ben")) && Env->GetWeather() == EMRWeather::Clear, TEXT("nothing from that server reached the main one"));
		Finish(); break;
	}
}
#endif
