// Coming back after a dropped connection, with three real game clients on a throwaway loopback server. Ben's and then Anna's
// link is cut for half a minute while they ride on her locked server; then the server itself is killed and started again.
// Cat cancels one return and is kicked, which must not bring her back. Run by Tools/server/test_friends.ps1 -Check Return.
#include "Core/MRPlayerController.h"

#include "Core/MRSaveGame.h"
#include "Net/MRServerClient.h"
#include "Vehicles/MRRideVehicle.h"
#include "Misc/CommandLine.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

#if WITH_EDITOR && SINGLE_PLAYER_OFFLINE
void AMRPlayerController::CheckReturn()
{
	UMRServerClient* SC = GetServer();
	if (CheckPhase < 0 || !SC) return;
	FString Who;
	FParse::Value(FCommandLine::Get(), TEXT("MRReturnCheck="), Who);
	auto Report = [&](bool bPassed, const FString& Test)
	{
		if (bPassed) { UE_LOG(LogTemp, Display, TEXT("ReturnCheck PASS %s: %s"), *Who, *Test); }
		else { UE_LOG(LogTemp, Error, TEXT("ReturnCheck FAIL %s: %s"), *Who, *Test); }
	};
	auto Finish = [&]() { UE_LOG(LogTemp, Display, TEXT("ReturnCheck finished %s"), *Who); SC->Disconnect(); CheckPhase = -1; ConsoleCommand(TEXT("quit")); };
	const double Now = FPlatformTime::Seconds();
	auto Next = [&]() { ++CheckPhase; CheckSince = Now; };
	auto Waited = [&](double Seconds) { return Now - CheckSince > Seconds; };
	auto Here = [&](const TCHAR* Name) { for (const auto& R : SC->GetRiders()) if (R.Value.Name == Name) return true; return false; };
	auto Ready = [&]() { UE_LOG(LogTemp, Display, TEXT("ReturnCheck READY %s"), *Who); }; // the script does its part now
	const TCHAR* const Place = TEXT("Canal Street Crew");
	const FMRRoom* Listed = SC->GetRooms().FindByPredicate([&](const FMRRoom& R) { return R.Name == Place; });
	const bool bOnPlace = SC->GetRoom().Id && SC->GetRoom().Name == Place;
	const bool bGone = SC->IsReturning() && !SC->IsOnline();

	if (CheckPhase == 0)
	{
		if (!SC->GetAddress().StartsWith(TEXT("127.0.0.1:")) || SC->HasSavedLogin()) { Report(false, TEXT("needs a fresh profile and a loopback server")); CheckPhase = -1; ConsoleCommand(TEXT("quit")); return; }
		SC->Connect(EMRLoginMode::Register, Who, FGuid::NewGuid().ToString(EGuidFormats::Digits), Who != TEXT("Ben")); // Ben's login is not kept on the PC
		Next();
		return;
	}
	if (Waited(150.)) { Report(false, FString::Printf(TEXT("timed out at step %d"), CheckPhase)); Finish(); return; }

	if (Who == TEXT("Anna")) switch (CheckPhase)
	{
	case 1: if (!SC->HasRooms() || !Here(TEXT("Ben")) || !Here(TEXT("Cat")) || !Waited(3.)) return; SC->HostRoom(Place, TEXT("hush"), 8, 0); Next(); break;
	case 2: if (SC->GetRoom().bMine && Here(TEXT("Ben"))) Next(); break;
	case 3: if (!Here(TEXT("Ben"))) Next(); break;
	case 4: if (!Here(TEXT("Ben"))) return; Report(SC->IsOnline(), TEXT("a rider who dropped comes back to the same server")); Next(); break;
	case 5: if (!Waited(4.)) return; SC->CutLink(true); Next(); break;
	case 6: if (!Waited(24.)) return; Report(bGone, TEXT("the host is trying to come back")); SC->CutLink(false); Next(); break;
	case 7:
		if (!bOnPlace || !Here(TEXT("Ben"))) return;
		Report(SC->GetRoom().bMine && !SC->IsReturning(), TEXT("the host is back on their own server, with the rider still there"));
		Ready(); Next(); break;
	case 8: if (bGone) Next(); break;
	case 9: if (!bOnPlace || !Here(TEXT("Ben"))) return; Report(SC->GetRoom().bMine, TEXT("after the relay restarted the host's server is open again")); SC->AskForRooms(); Next(); break;
	case 10: if (!Listed || !Waited(3.)) return; Report(Listed->bLocked && Listed->Max == 8, TEXT("with its password and its limit")); Next(); break;
	default: if (Waited(3.)) Finish(); break;
	}
	else if (Who == TEXT("Ben")) switch (CheckPhase)
	{
	case 1: if (!SC->HasRooms()) return; SC->AskForRooms(); if (!Listed) return; SC->JoinRoom(Listed->Id, TEXT("hush")); Next(); break;
	case 2: if (!bOnPlace || !Here(TEXT("Anna")) || !Waited(4.)) return; SC->CutLink(true); Next(); break;
	case 3:
		if (!Waited(17.)) return;
		Report(bGone && SC->IsBusy() && SC->GetStatusText().ToString().Contains(Place) && !CanPlaySolo(), TEXT("a dropped connection says where it is going back to"));
		if (FApp::CanEverRender()) FScreenshotRequest::RequestScreenshot(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Return-1-Lost.png")), false, false);
		Next(); break;
	case 4: if (!Waited(8.)) return; SC->CutLink(false); Next(); break; // the server gave up on us at twenty seconds
	case 5: if (!bOnPlace || !Here(TEXT("Anna"))) return; Report(!Here(TEXT("Cat")) && !IsMenuOpen() && !SC->IsReturning() && !SC->HasSavedLogin(), TEXT("back on the same locked server without touching anything")); Next(); break;
	case 6: if (!Here(TEXT("Anna"))) Next(); break;
	case 7: if (!Here(TEXT("Anna"))) return; Report(bOnPlace, TEXT("the host left and came back while the rider stayed")); Ready(); Next(); break;
	case 8: if (bGone) Next(); break;
	case 9: if (!bOnPlace || !Here(TEXT("Anna"))) return; Report(!SC->IsReturning(), TEXT("after the relay restarted the rider found the server again")); Next(); break;
	default: if (Waited(9.)) Finish(); break;
	}
	else switch (CheckPhase) // Cat
	{
	case 1: if (SC->HasRooms() && Here(TEXT("Anna")) && Here(TEXT("Ben"))) Next(); break;
	case 2: if (!Waited(8.)) return; SC->CutLink(true); Next(); break;
	case 3: if (!Waited(17.)) return; Report(bGone, TEXT("a rider on the main server is brought back too")); SC->Disconnect(); SC->CutLink(false); Next(); break;
	case 4: if (!Waited(6.)) return; Report(SC->GetState() == EMRServerState::Offline && !SC->IsReturning(), TEXT("cancelling stops it")); SC->Connect(EMRLoginMode::Saved, FString(), FString()); Next(); break;
	case 5: if (!SC->HasRooms() || !Waited(2.)) return; Ready(); Next(); break;
	case 6: if (!SC->IsOnline()) Next(); break;
	case 7: if (!Waited(6.)) return; Report(SC->GetState() == EMRServerState::Failed && !SC->IsReturning(), TEXT("a kicked rider is not brought back")); Next(); break;
	default: Finish(); break;
	}
}
#endif
