// Three real game clients on a throwaway loopback server: Anna and Ben become friends, ride out and fall out, and Cat
// must learn nothing about it. Everything goes through the menu pages. Run by Tools/server/test_friends.ps1.
#include "Core/MRPlayerController.h"

#include "Core/MRHUD.h"
#include "Net/MRServerClient.h"
#include "Vehicles/MRRideVehicle.h"
#include "InputActionValue.h"
#include "Misc/CommandLine.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

#if WITH_EDITOR && SINGLE_PLAYER_OFFLINE
void AMRPlayerController::CheckFriends()
{
	UMRServerClient* SC = GetServer();
	if (CheckPhase < 0 || !SC) return;
	FString Who;
	FParse::Value(FCommandLine::Get(), TEXT("MRFriendsCheck="), Who);
	auto Report = [&](bool bPassed, const FString& Test)
	{
		if (bPassed) { UE_LOG(LogTemp, Display, TEXT("FriendsCheck PASS %s: %s"), *Who, *Test); }
		else { UE_LOG(LogTemp, Error, TEXT("FriendsCheck FAIL %s: %s"), *Who, *Test); }
	};
	auto Finish = [&]() { UE_LOG(LogTemp, Display, TEXT("FriendsCheck finished %s"), *Who); SC->Disconnect(); CheckPhase = -1; ConsoleCommand(TEXT("quit")); };
	const double Now = FPlatformTime::Seconds();
	auto Next = [&]() { ++CheckPhase; CheckSince = Now; };
	auto Waited = [&](double Seconds) { return Now - CheckSince > Seconds; };
	auto Here = [&](const TCHAR* Name) { for (const auto& P : SC->GetRiders()) if (P.Value.Name == Name) return true; return false; };
	auto Shot = [&](const TCHAR* Name) { if (FApp::CanEverRender()) FScreenshotRequest::RequestScreenshot(FPaths::Combine(FPaths::ProjectSavedDir(), FString::Printf(TEXT("%s.png"), Name)), false, false); };
	/** Opens a page and presses the row with this label. */
	auto Press = [&](EMRMenuScreen Page, int32 Tab, const FString& Label)
	{
		if (Page != EMRMenuScreen::Person) { CloseMenu(); OpenMenu(Page); if (TabNames.Num()) SelectTab(Tab); }
		RebuildMenu();
		const int32 Row = Items.IndexOfByPredicate([&](const FMRMenuItem& I) { return I.bEnabled && I.Label.ToString() == Label; });
		if (Row == INDEX_NONE) { Report(false, FString::Printf(TEXT("no row called %s"), *Label)); return false; }
		Selected = Row;
		OnMenuConfirm(FInputActionValue());
		return true;
	};
	auto Friend = [&](const TCHAR* Name) { return SC->RelationWith(Name); };

	if (CheckPhase == 0)
	{
		if (!SC->GetAddress().StartsWith(TEXT("127.0.0.1:")) || SC->HasSavedLogin()) { Report(false, TEXT("needs a fresh profile and a loopback server")); CheckPhase = -1; ConsoleCommand(TEXT("quit")); return; }
		SC->Connect(EMRLoginMode::Register, Who, FGuid::NewGuid().ToString(EGuidFormats::Digits), true);
		Next();
		return;
	}
	if (Waited(150.)) { Report(false, FString::Printf(TEXT("timed out at step %d"), CheckPhase)); Finish(); return; }

	if (Who == TEXT("Anna")) switch (CheckPhase)
	{
	case 1:
		if (!SC->HasFriends() || !Here(TEXT("Ben")) || !Here(TEXT("Cat")) || !Waited(3.)) return;
		Report(SC->GetFriends().IsEmpty(), TEXT("a new account starts with an empty list"));
		if (Press(EMRMenuScreen::Riders, 0, TEXT("Ben"))) Press(EMRMenuScreen::Person, 0, TEXT("Send friend request"));
		Next(); break;
	case 2: if (Friend(TEXT("Ben")) != EMRRelation::Friend) return; Report(true, TEXT("request from the rider list was accepted")); SetWaypoint(FVector2D(-70500, 52000)); Next(); break;
	case 3: if (!Waited(6.)) return; MeetDraft = TEXT("Test Square"); Press(EMRMenuScreen::RideOuts, 0, TEXT("Start ride-out")); Next(); break;
	case 4: if (!SC->GetRideOut().Id) return; Report(SC->GetRideOut().Label == TEXT("Test Square"), TEXT("ride-out started at the waypoint")); Press(EMRMenuScreen::RideOuts, 0, TEXT("Invite friends online")); Next(); break;
	case 5:
		if (!SC->GetRideOut().Riders.ContainsByPredicate([](const TPair<FString, uint8>& R) { return R.Key == TEXT("Ben") && R.Value == 1; })) return;
		Report(SC->GetRideOut().Riders.Num() == 2, TEXT("only the invited friend is on the ride-out")); Next(); break;
	case 6:
		if (Friend(TEXT("Ben")) == EMRRelation::Friend) return;
		Report(Friend(TEXT("Ben")) == EMRRelation::None, TEXT("being blocked looks like no longer being friends"));
		Next(); break;
	case 7:
		if (!Waited(2.)) return;
		Report(SC->GetRideOut().Riders.Num() == 1, TEXT("the rider who blocked left the ride-out"));
		CloseMenu(); OpenMenu(EMRMenuScreen::AddFriend);
		Selected = 0;
		for (const TCHAR C : FString(TEXT("ben"))) HandleTextChar(C);
		Report(FriendDraft == TEXT("ben"), TEXT("the name box takes typing"));
		OnMenuConfirm(FInputActionValue());
		Next(); break;
	case 8: if (!Waited(3.)) return; Report(Friend(TEXT("Ben")) == EMRRelation::None && !NoticeText.Contains(TEXT("block")) && NoticeText.Contains(TEXT("can't take requests")), TEXT("a blocked rider cannot ask again and is not told why")); Next(); break;
	default: if (Waited(2.)) Finish(); break;
	}
	else if (Who == TEXT("Ben")) switch (CheckPhase)
	{
	case 1: if (Friend(TEXT("Anna")) != EMRRelation::Incoming) return; Report(SC->WaitingRequests() == 1, TEXT("request arrived")); OpenMenu(EMRMenuScreen::Multiplayer); Next(); break;
	case 2: if (!Waited(2.)) return; Shot(TEXT("Friends-1-Multiplayer")); Next(); break;
	case 3: if (!Waited(1.)) return; CloseMenu(); OpenMenu(EMRMenuScreen::Friends); SelectTab(1); Next(); break;
	case 4: if (!Waited(2.)) return; Shot(TEXT("Friends-2-Requests")); Next(); break;
	case 5: if (!Waited(1.)) return; Press(EMRMenuScreen::Friends, 1, TEXT("Anna")); Next(); break;
	case 6: if (!Waited(2.)) return; Shot(TEXT("Friends-3-Person")); Next(); break;
	case 7: if (!Waited(1.)) return; Press(EMRMenuScreen::Person, 0, TEXT("Accept")); Next(); break;
	case 8: if (Friend(TEXT("Anna")) != EMRRelation::Friend) return; Report(SC->GetFriends()[0].bOnline, TEXT("accepted friend shows as online")); CloseMenu(); OpenMenu(EMRMenuScreen::Friends); SelectTab(0); Next(); break;
	case 9: if (!Waited(2.)) return; Shot(TEXT("Friends-4-List")); Next(); break;
	case 10: if (SC->GetInvites().IsEmpty()) return; Report(!bHasWaypoint && !SC->GetRideOut().Id, TEXT("an invitation changes nothing until it is accepted")); CloseMenu(); OpenMenu(EMRMenuScreen::RideOuts); Next(); break;
	case 11: if (!Waited(2.)) return; Shot(TEXT("Friends-5-Invitation")); Next(); break;
	case 12:
		if (!Waited(1.)) return;
		PointerFrom = FVector2D(GetVehicle()->GetActorLocation());
		Press(EMRMenuScreen::RideOuts, 0, TEXT("Join Anna")); Next(); break;
	case 13:
		if (!SC->GetRideOut().Id || !Waited(1.)) return;
		Report(bHasWaypoint && Waypoint.Equals(FVector2D(-70500, 52000), 1.), TEXT("accepting sets the meeting point as the waypoint"));
		Report(FVector2D::Distance(FVector2D(GetVehicle()->GetActorLocation()), PointerFrom) < 500., TEXT("accepting does not move the rider"));
		Next(); break;
	case 14: if (!Waited(2.)) return; Shot(TEXT("Friends-6-RideOut")); Next(); break;
	case 15: if (!Waited(1.)) return; CloseMenu(); SC->Disconnect(); Next(); break;
	case 16: if (!Waited(1.5)) return; Report(SC->GetFriends().IsEmpty() && !SC->GetRideOut().Id, TEXT("leaving clears friends from memory")); SC->Connect(EMRLoginMode::Saved, FString(), FString()); Next(); break;
	case 17: if (!SC->HasFriends() || !Waited(3.)) return; Report(Friend(TEXT("Anna")) == EMRRelation::Friend && SC->GetRideOut().Id, TEXT("friendship and ride-out survive a reconnect")); Press(EMRMenuScreen::Friends, 0, TEXT("Anna")); Next(); break;
	case 18: Press(EMRMenuScreen::Person, 0, TEXT("Block")); Next(); break;
	case 19: if (!Waited(1.)) return; Report(Friend(TEXT("Anna")) == EMRRelation::Friend, TEXT("one press does not block")); Press(EMRMenuScreen::Person, 0, TEXT("Press again to block")); Next(); break;
	case 20: if (Friend(TEXT("Anna")) != EMRRelation::Blocked || !Waited(8.)) return; Report(!SC->GetRideOut().Id && SC->WaitingRequests() == 0, TEXT("blocking ends the ride-out and lets nothing through")); CloseMenu(); OpenMenu(EMRMenuScreen::Friends); SelectTab(2); Next(); break;
	case 21: if (!Waited(2.)) return; Shot(TEXT("Friends-7-Blocked")); Next(); break;
	case 22: if (!Waited(1.)) return; if (Press(EMRMenuScreen::Friends, 2, TEXT("Anna"))) Press(EMRMenuScreen::Person, 0, TEXT("Unblock")); Next(); break;
	case 23: if (!Waited(2.)) return; Report(Friend(TEXT("Anna")) == EMRRelation::None, TEXT("unblocking does not restore the friendship")); Next(); break;
	default: Finish(); break;
	}
	else switch (CheckPhase) // Cat only watches
	{
	case 1: if (SC->HasFriends() && Here(TEXT("Anna")) && Here(TEXT("Ben"))) Next(); break;
	default:
		if (!SC->GetFriends().IsEmpty() || !SC->GetInvites().IsEmpty() || SC->GetRideOut().Id) { Report(false, TEXT("a stranger learnt about someone else's friends or ride-out")); Finish(); return; }
		if (Here(TEXT("Anna")) || Here(TEXT("Ben")) || !Waited(20.)) return;
		Report(true, TEXT("a stranger saw no friendship, presence, invitation or meeting point"));
		Finish(); break;
	}
}
#endif
