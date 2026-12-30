// Friends, requests, blocked riders and ride-outs on the Manchester server. The server (Server/social.go) decides
// everything: these pages show its answers and send requests. See docs/MENUS.md and docs/DEDICATED_SERVER.md.
#include "Core/MRPlayerController.h"

#include "Core/MRSaveGame.h"
#include "Net/MRServerClient.h"
#include "Vehicles/MRRideVehicle.h"
#include "Vehicles/MRVehicleLibrary.h"
#include "InputActionValue.h"

using namespace MRNet;

void AMRPlayerController::OpenPerson(const FString& Name)
{
	PersonName = Name;
	OpenMenu(EMRMenuScreen::Person);
}

void AMRPlayerController::BuildFriendsMenu()
{
	UMRServerClient* SC = GetServer();
	if (!SC) return;
	StatusIcon = TEXT("cloud");
	auto Add = [this](const FString& Icon, const FString& Label, const FString& Value, TFunction<void()> Confirm) -> FMRMenuItem&
	{
		FMRMenuItem& I = Items.AddDefaulted_GetRef();
		I.Icon = Icon; I.Label = FText::FromString(Label); I.Value = FText::FromString(Value);
		I.OnConfirm = MoveTemp(Confirm);
		return I;
	};
	auto Open = [&](const FString& Icon, const FString& Label, EMRMenuScreen Next) -> FMRMenuItem&
	{
		FMRMenuItem& I = Add(Icon, Label, FString(), [this, Next]() { OpenMenu(Next); });
		I.bOpens = true;
		return I;
	};
	auto Info = [&](const FString& Label, const FString& Value = FString()) -> FMRMenuItem&
	{
		FMRMenuItem& I = Add(FString(), Label, Value, nullptr);
		I.bEnabled = false;
		return I;
	};
	/** Needs a second press within four seconds. */
	auto Twice = [&](const FString& Icon, const FString& Label, const FString& Again, const FString& Help, TFunction<void()> Run)
	{
		const bool bReady = Armed == Label && FPlatformTime::Seconds() < ResetArmed;
		Add(Icon, bReady ? Again : Label, FString(), [this, Label, Run]()
		{
			if (Armed != Label || FPlatformTime::Seconds() >= ResetArmed) { Armed = Label; ResetArmed = FPlatformTime::Seconds() + 4.; return; }
			Armed.Reset(); ResetArmed = 0;
			Run();
		}).Help = Help;
	};
	auto Person = [&](const FString& Icon, const FString& Name, const FString& Value)
	{
		Add(Icon, Name, Value, [this, Name]() { OpenPerson(Name); }).bOpens = true;
	};
	auto Away = [&](const FVector2D& To) // how far you are from a place; nobody else sees this
	{
		const AMRRideVehicle* V = GetVehicle();
		const double Cm = V ? FVector2D::Distance(FVector2D(V->GetActorLocation()), To) : 0.;
		return Cm >= 100000. ? FString::Printf(TEXT("%.1f km away"), Cm / 100000.) : FString::Printf(TEXT("%.0f m away"), Cm / 100.);
	};

	switch (Screen)
	{
	case EMRMenuScreen::AddFriend: Title = FText::FromString(TEXT("Add a friend")); break;
	case EMRMenuScreen::Riders: Title = FText::FromString(TEXT("Riders here now")); break;
	case EMRMenuScreen::Person: Title = FText::FromString(PersonName); break;
	case EMRMenuScreen::RideOuts: Title = FText::FromString(TEXT("Ride-outs")); break;
	default: Title = FText::FromString(TEXT("Friends")); break;
	}

	// Not signed in, still loading, or an older server
	if (!SC->IsOnline())
	{
		if (SC->IsBusy()) Info(TEXT("Connecting to the Manchester server."));
		else
		{
			if (SC->GetState() == EMRServerState::Failed && !SC->GetErrorText().IsEmpty()) Info(SC->GetErrorText().ToString()).Extra = TEXT("!");
			Info(Screen == EMRMenuScreen::RideOuts ? TEXT("Ride-outs are for riders on the Manchester server. Join it to share a meeting point.")
				: TEXT("Friends belong to your Manchester server account. Join the server to see them."));
			Open(TEXT("globe"), TEXT("Manchester server"), EMRMenuScreen::Server);
		}
		return;
	}
	// Works on every server, with or without friends.
	auto ShareInChat = [&]()
	{
		Add(TEXT("chat"), TEXT("Share waypoint in chat"), FString(), [this]()
		{
			GetServer()->SendChat(FString::Printf(TEXT("Ride-out waypoint: X %.0f Y %.0f"), Waypoint.X, Waypoint.Y));
			LocalNotice(TEXT("Waypoint shared with everyone on the server"));
		}).Help = TEXT("Everyone on the server sees it, not just friends.");
	};
	if (!SC->HasFriends())
	{
		Info(SC->LacksFriends() ? TEXT("This server does not have friends yet. Its owner needs to update it.") : TEXT("Loading your friends."));
		if (Screen == EMRMenuScreen::RideOuts && bHasWaypoint) ShareInChat();
		return;
	}

	switch (Screen)
	{
	case EMRMenuScreen::Friends:
	{
		const int32 Waiting = SC->WaitingRequests(), Tab = Tabs.FindRef(Screen);
		TabNames = { TEXT("Friends"), Waiting ? FString::Printf(TEXT("Requests (%d)"), Waiting) : FString(TEXT("Requests")), TEXT("Blocked") };
		Hints.Add({ EKeys::Tab, EKeys::Gamepad_RightShoulder, TEXT("Next section"), [this]() { SelectTab(Tabs.FindRef(Screen) + 1); } });
		if (Tab == 0)
		{
			Open(TEXT("add"), TEXT("Add a friend"), EMRMenuScreen::AddFriend);
			Open(TEXT("users"), TEXT("Riders here now"), EMRMenuScreen::Riders);
			int32 Count = 0;
			for (const bool bOnline : { true, false })
				for (const FMRFriend& F : SC->GetFriends())
					if (F.Relation == EMRRelation::Friend && F.bOnline == bOnline) { Person(TEXT("star"), F.Name, bOnline ? TEXT("Online") : TEXT("Offline")); ++Count; }
			if (Items.IsValidIndex(2)) Items[2].bRule = true;
			if (!Count) Info(TEXT("No friends yet. Add someone by their account name, or pick a rider who is here now.")).bRule = true;
		}
		else if (Tab == 1)
		{
			for (const FMRFriend& F : SC->GetFriends()) if (F.Relation == EMRRelation::Incoming) Person(TEXT("bell"), F.Name, TEXT("Wants to be friends"));
			for (const FMRFriend& F : SC->GetFriends()) if (F.Relation == EMRRelation::Outgoing) Person(TEXT("timer"), F.Name, TEXT("Waiting for them"));
			if (Items.IsEmpty()) Info(TEXT("No requests waiting. A request to someone who is offline waits here until they answer."));
		}
		else
		{
			for (const FMRFriend& F : SC->GetFriends()) if (F.Relation == EMRRelation::Blocked) Person(TEXT("block"), F.Name, FString());
			if (Items.IsEmpty()) Info(TEXT("Nobody is blocked."));
			Info(TEXT("Blocked riders can't send you requests, invitations, messages or voice. You still see each other on the road.")).bRule = true;
		}
		break;
	}

	case EMRMenuScreen::AddFriend:
	{
		FMRMenuItem& Name = Add(FString(), TEXT("Account name"), TEXT("Their exact name"), nullptr);
		Name.EditText = &FriendDraft; Name.MaxLen = 16;
		const auto Send = [this, SC]()
		{
			if (FriendDraft.TrimStartAndEnd().IsEmpty()) { LocalNotice(TEXT("Type a name first")); return; }
			SC->Social(ActAdd, FriendDraft);
			FriendDraft.Reset();
		};
		Name.OnConfirm = Send;
		Add(TEXT("add"), TEXT("Send friend request"), FString(), Send);
		Open(TEXT("users"), TEXT("Pick from riders here now"), EMRMenuScreen::Riders);
		Info(TEXT("Use the name they log in with on the Manchester server. Capital letters don't matter. If they are offline, they see your request when they next join.")).bRule = true;
		break;
	}

	case EMRMenuScreen::Riders:
	{
		TArray<const FMRServerRider*> Here;
		for (const auto& Pair : SC->GetRiders()) Here.Add(&Pair.Value);
		Here.Sort([](const FMRServerRider& A, const FMRServerRider& B) { return A.Name.Compare(B.Name, ESearchCase::IgnoreCase) < 0; });
		for (const FMRServerRider* R : Here)
		{
			const EMRRelation Relation = SC->RelationWith(R->Name);
			FMRVehicleInfo Ride;
			UMRVehicleLibrary::GetVehicleInfo(R->VehicleId, Ride);
			Person(Relation == EMRRelation::Friend ? TEXT("star") : Relation == EMRRelation::Blocked ? TEXT("block") : TEXT("users"), R->Name,
				Relation == EMRRelation::Friend ? FString(TEXT("Friend")) : Relation == EMRRelation::Incoming ? FString(TEXT("Wants to be friends"))
				: Relation == EMRRelation::Outgoing ? FString(TEXT("Request sent")) : Relation == EMRRelation::Blocked ? FString(TEXT("Blocked")) : Ride.DisplayName.ToString());
		}
		if (Here.IsEmpty()) Info(TEXT("You are the only rider here right now."));
		break;
	}

	case EMRMenuScreen::Person:
	{
		const FString Name = PersonName;
		const EMRRelation Relation = SC->RelationWith(Name);
		const FMRFriend* F = SC->GetFriends().FindByPredicate([&](const FMRFriend& E) { return E.Name == Name; });
		const auto Ask = [SC, Name](uint8 Action) { return [SC, Name, Action]() { SC->Social(Action, Name); }; };
		switch (Relation)
		{
		case EMRRelation::Friend:
		{
			const bool bOnline = F && F->bOnline;
			Info(TEXT("Friend"), bOnline ? TEXT("Online") : TEXT("Offline"));
			if (bOnline)
			{
				const FMRRideOut& Ride = SC->GetRideOut();
				const auto* Coming = Ride.Riders.FindByPredicate([&](const TPair<FString, uint8>& E) { return E.Key == Name; });
				if (Coming) Info(TEXT("Your ride-out"), Coming->Value ? TEXT("Coming") : TEXT("Invited"));
				else if (Ride.Id && Ride.Host == SC->GetMyName()) Add(TEXT("flag"), TEXT("Invite to your ride-out"), FString(), Ask(ActInvite)).Help = FString::Printf(TEXT("Meet at %s."), *Ride.Label);
				else if (!Ride.Id) Open(TEXT("flag"), TEXT("Start a ride-out"), EMRMenuScreen::RideOuts).Help = TEXT("Choose a meeting point, then invite them to it.");
				Add(TEXT("chat"), TEXT("Send a message"), FString(), [this, Name]() { CloseMenu(); OpenChat(FString::Printf(TEXT("/msg %s "), *Name)); }).Help = TEXT("Only they see it.");
			}
			Twice(TEXT("close"), TEXT("Remove friend"), TEXT("Press again to remove"), TEXT("You both leave each other's lists."), Ask(ActRemove));
			break;
		}
		case EMRRelation::Incoming:
			Info(TEXT("They would like to be friends."));
			Add(TEXT("check"), TEXT("Accept"), FString(), Ask(ActAccept)).Help = TEXT("You will see when each other is online.");
			Add(TEXT("close"), TEXT("Decline"), FString(), Ask(ActDecline)).Help = TEXT("They are not told.");
			break;
		case EMRRelation::Outgoing:
			Info(TEXT("Waiting for them to answer your request."));
			Add(TEXT("close"), TEXT("Cancel request"), FString(), Ask(ActCancel));
			break;
		case EMRRelation::Blocked:
			Info(TEXT("You have blocked this rider."));
			Add(TEXT("check"), TEXT("Unblock"), FString(), Ask(ActUnblock)).Help = TEXT("You will not be friends again until one of you asks.");
			break;
		default:
			Info(TEXT("Not a friend."));
			Add(TEXT("add"), TEXT("Send friend request"), FString(), Ask(ActAdd)).Help = TEXT("They choose whether to accept.");
			break;
		}
		if (Relation != EMRRelation::Blocked)
			Twice(TEXT("block"), TEXT("Block"), TEXT("Press again to block"), TEXT("Stops their requests, invitations, messages and voice. They are not told."), Ask(ActBlock));
		break;
	}

	case EMRMenuScreen::RideOuts:
	{
		for (const FMRRideOut& I : SC->GetInvites())
		{
			Info(FString::Printf(TEXT("%s invites you to meet at %s, %s."), *I.Host, *I.Label, *Away(I.Point)));
			Add(TEXT("check"), FString::Printf(TEXT("Join %s"), *I.Host), FString(), [SC, Id = I.Id]() { SC->AnswerInvite(Id, true); }).Help = TEXT("The meeting point becomes your waypoint. You ride there yourself.");
			Add(TEXT("close"), TEXT("Decline"), FString(), [SC, Id = I.Id]() { SC->AnswerInvite(Id, false); }).Help = FString::Printf(TEXT("Tells %s you can't make it."), *I.Host);
		}
		const FMRRideOut& Ride = SC->GetRideOut();
		if (Ride.Id)
		{
			const bool bMine = Ride.Host == SC->GetMyName();
			Info(TEXT("Meeting point"), Ride.Label).bRule = Items.Num() > 1;
			Info(TEXT("Host"), bMine ? FString(TEXT("You")) : Ride.Host);
			for (const auto& R : Ride.Riders) if (R.Key != Ride.Host || R.Value == 2) Info(R.Key, R.Value == 0 ? TEXT("Invited") : R.Value == 1 ? TEXT("Coming") : TEXT("Lost connection"));
			if (!bHasWaypoint || !Waypoint.Equals(Ride.Point, 1.))
				Add(TEXT("pin"), TEXT("Set as my waypoint"), FString(), [this, At = Ride.Point]() { SetWaypoint(At); LocalNotice(TEXT("Waypoint set to the meeting point")); }).Help = Away(Ride.Point) + TEXT(".");
			if (bMine)
			{
				if (bHasWaypoint && !Waypoint.Equals(Ride.Point, 1.))
					Add(TEXT("flag"), TEXT("Move it to my waypoint"), FString(), [this, SC, Label = Ride.Label]() { SC->ShareMeetingPoint(Waypoint, Label); }).Help = TEXT("Everyone on the ride-out sees the new point.");
				int32 CanAsk = 0;
				for (const FMRFriend& F : SC->GetFriends())
					if (F.Relation == EMRRelation::Friend && F.bOnline && !Ride.Riders.ContainsByPredicate([&](const TPair<FString, uint8>& E) { return E.Key == F.Name; })) ++CanAsk;
				if (CanAsk) Add(TEXT("users"), TEXT("Invite friends online"), FString::FromInt(CanAsk), [SC]() { SC->Social(ActInvite, TEXT("*")); }).Help = TEXT("Or open one friend to ask only them.");
				else Info(TEXT("No more friends are online to invite."));
				for (const auto& R : Ride.Riders)
					if (R.Key != Ride.Host) Add(TEXT("close"), FString::Printf(TEXT("Remove %s"), *R.Key), FString(), [SC, Name = R.Key]() { SC->Social(ActUninvite, Name); });
			}
			Twice(TEXT("exit"), bMine ? TEXT("End ride-out") : TEXT("Leave ride-out"), TEXT("Press again to confirm"), bMine ? TEXT("Ends it for everyone.") : TEXT("The others carry on."), [SC]() { SC->LeaveRideOut(); });
		}
		else if (bHasWaypoint)
		{
			Info(TEXT("Start a ride-out at the waypoint on your map, then invite friends to it.")).bRule = Items.Num() > 1;
			FMRMenuItem& Label = Add(FString(), TEXT("Name the place"), TEXT("Meeting point"), nullptr);
			Label.EditText = &MeetDraft; Label.MaxLen = 40;
			const auto Start = [this, SC]() { SC->ShareMeetingPoint(Waypoint, MeetDraft); MeetDraft.Reset(); };
			Label.OnConfirm = Start;
			Add(TEXT("flag"), TEXT("Start ride-out"), FString(), Start).Help = FString::Printf(TEXT("%s. Friends see this place, never where you are."), *Away(Waypoint));
		}
		else
		{
			Info(TEXT("Set a waypoint on the map first. It becomes the meeting point.")).bRule = Items.Num() > 1;
			Open(TEXT("map"), TEXT("Map & activities"), EMRMenuScreen::Map);
		}
		if (bHasWaypoint) ShareInChat();
		break;
	}
	default: break;
	}
}
