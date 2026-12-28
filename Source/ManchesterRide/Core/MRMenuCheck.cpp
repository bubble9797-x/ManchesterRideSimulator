// Automated pictures and navigation checks for the menu pages. Editor builds only, against a throwaway -UserDir.
// -MRMenuShot saves a picture of every page and checks that everything clickable is on the screen.
// -MRMenuCheck drives the pages with real key, button and mouse events.
#include "Core/MRPlayerController.h"

#include "ManchesterRide.h"
#include "Core/MRGameInstance.h"
#include "Core/MRHUD.h"
#include "Core/MRSaveGame.h"
#include "Input/MRInputConfig.h"
#include "Vehicles/MRRideVehicle.h"
#include "World/MRGeoWorld.h"
#include "GameFramework/PlayerInput.h"
#include "InputActionValue.h"
#include "Misc/CommandLine.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

#if WITH_EDITOR && SINGLE_PLAYER_OFFLINE
namespace
{
	struct FShotPage { EMRMenuScreen Screen; int32 Tab, Row; const TCHAR* Name; };
	const FShotPage ShotPages[] = {
		{ EMRMenuScreen::Main, 0, 0, TEXT("01-Home") }, { EMRMenuScreen::Garage, 0, 3, TEXT("02-Garage") }, { EMRMenuScreen::Rider, 1, 0, TEXT("03-Rider") },
		{ EMRMenuScreen::Map, 0, 1, TEXT("04-Map") }, { EMRMenuScreen::Settings, 2, 0, TEXT("05-Settings") }, { EMRMenuScreen::Controls, 0, 0, TEXT("06-Controls") },
		{ EMRMenuScreen::Multiplayer, 0, 0, TEXT("07-Multiplayer") }, { EMRMenuScreen::More, 0, 0, TEXT("08-More") },
		{ EMRMenuScreen::Rider, 0, 2, TEXT("Rider-Body") }, { EMRMenuScreen::Rider, 2, 0, TEXT("Rider-Colours") }, { EMRMenuScreen::Customise, 0, 0, TEXT("Customise") },
		{ EMRMenuScreen::Designs, 0, 0, TEXT("Designs") }, { EMRMenuScreen::Workshop, 0, 0, TEXT("Workshop") }, { EMRMenuScreen::Heroes, 0, 1, TEXT("Heroes") }, { EMRMenuScreen::DriveBy, 0, 0, TEXT("DriveBy") }, { EMRMenuScreen::MyGarage, 0, 2, TEXT("MyGarage") }, { EMRMenuScreen::Settings, 0, 1, TEXT("Settings-Controls") }, { EMRMenuScreen::Settings, 1, 0, TEXT("Settings-Riding") },
		{ EMRMenuScreen::Settings, 3, 0, TEXT("Settings-Audio") }, { EMRMenuScreen::Settings, 4, 0, TEXT("Settings-World") }, { EMRMenuScreen::Settings, 5, 0, TEXT("Settings-Access") },
		{ EMRMenuScreen::Settings, 6, 0, TEXT("Settings-Profile") }, { EMRMenuScreen::Controls, 1, 9, TEXT("Controls-Tricks") }, { EMRMenuScreen::Controls, 5, 0, TEXT("Controls-Wheel") },
		{ EMRMenuScreen::Server, 0, 0, TEXT("Server") }, { EMRMenuScreen::ServerLogin, 0, 0, TEXT("Login") }, { EMRMenuScreen::ServerRegister, 0, 1, TEXT("Register") },
		{ EMRMenuScreen::Host, 0, 0, TEXT("Host") }, { EMRMenuScreen::Join, 0, 0, TEXT("Join") }, { EMRMenuScreen::Browser, 0, 0, TEXT("Browser") },
		{ EMRMenuScreen::Voice, 0, 0, TEXT("Voice") }, { EMRMenuScreen::RideOuts, 0, 0, TEXT("RideOuts") }, { EMRMenuScreen::Friends, 0, 0, TEXT("Friends") }, { EMRMenuScreen::Trainer, 0, 2, TEXT("Trainer") },
		{ EMRMenuScreen::Codes, 0, 0, TEXT("Codes") }, { EMRMenuScreen::Condition, 0, 0, TEXT("Condition") }, { EMRMenuScreen::Mods, 0, 0, TEXT("Mods") },
		{ EMRMenuScreen::Credits, 0, 0, TEXT("Credits") },
	};
	void Report(bool bPassed, const FString& Test)
	{
		if (bPassed) { UE_LOG(LogTemp, Display, TEXT("MenuCheck PASS %s"), *Test); }
		else { UE_LOG(LogTemp, Error, TEXT("MenuCheck FAIL %s"), *Test); }
	}
}

void AMRPlayerController::CheckMenus()
{
	UMRSaveGame* P = GetProfile();
	AMRHUD* View = GetHUD<AMRHUD>();
	AMRRideVehicle* V = GetVehicle();
	if (!P || !View || !V || CheckPhase < 0) return;
	if (!bCheckSettled)
	{
		if (AMRGeoWorld* Geo = AMRGeoWorld::Find(this)) Geo->SettleStreaming(120);
		bCheckSettled = true;
		FParse::Value(FCommandLine::Get(), TEXT("MRMenuText="), P->MenuTextSize);
	}
	const int32 Phase = CheckPhase++;
	int32 VW = 0, VH = 0;
	GetViewportSize(VW, VH);

	if (FParse::Param(FCommandLine::Get(), TEXT("MRMenuShot")))
	{
		constexpr int32 Frames = 24, Settle = 60;
		if (Phase < Settle) return;
		FString Only;
		FParse::Value(FCommandLine::Get(), TEXT("MRMenuOnly="), Only);
		TArray<const FShotPage*> Pages;
		for (const FShotPage& Page : ShotPages) if (Only.IsEmpty() || FString(Page.Name).Contains(Only) || (Only == TEXT("Main") && FChar::IsDigit(Page.Name[0]))) Pages.Add(&Page);
		const int32 Index = (Phase - Settle) / Frames, Step = (Phase - Settle) % Frames;
		if (!Pages.IsValidIndex(Index))
		{
			CheckPhase = -1;
			CloseMenu();
			ConsoleCommand(TEXT("quit"));
			return;
		}
		const FShotPage& Page = *Pages[Index];
		if (Step == 0)
		{
			CloseMenu();
			OpenMenu(Page.Screen);
			if (TabNames.Num()) SelectTab(Page.Tab);
			Selected = Page.Row;
			RebuildMenu();
			if (Page.Screen == EMRMenuScreen::Rider || Page.Screen == EMRMenuScreen::Garage) V->SetCameraMode(EMRCameraMode::GaragePreview);
		}
		if (Step == Frames - 6)
		{
			const FBox2D Whole(FVector2D(-1, -1), FVector2D(VW + 1, VH + 1));
			int32 Outside = 0;
			for (const FMRMenuHit& H : View->GetHits()) if (!Whole.IsInside(H.Area)) ++Outside;
			Report(View->GetHits().Num() >= 2 && Outside == 0, FString::Printf(TEXT("%s fits the screen, %d targets, %d outside"), Page.Name, View->GetHits().Num(), Outside));
			FScreenshotRequest::RequestScreenshot(FPaths::Combine(FPaths::ProjectSavedDir(), FString::Printf(TEXT("%s.png"), Page.Name)), false, false);
		}
		return;
	}

	// One step every four frames, so each page has been drawn before the next event arrives.
	if (Phase % 4) return;
	auto Key = [this](const FKey& K)
	{
		InputKey(FInputKeyParams(K, IE_Pressed, 1.0, K.IsGamepadKey()));
		InputKey(FInputKeyParams(K, IE_Released, 0.0, K.IsGamepadKey()));
	};
	auto Click = [&](EMRMenuPart Part, int32 Index)
	{
		const TArray<FMRMenuHit> Hits = View->GetHits();
		const FMRMenuHit* H = Hits.FindByPredicate([&](const FMRMenuHit& E) { return E.Part == Part && E.Index == Index; });
		if (!H) return false;
		// The left end of a row, clear of its arrows.
		const FVector2D At = Part == EMRMenuPart::Row ? FVector2D(H->Area.Min.X + 12, H->Area.GetCenter().Y) : H->Area.GetCenter();
		SetMouseLocation(FMath::RoundToInt(At.X), FMath::RoundToInt(At.Y));
		FVector2D Now;
		if (!GetMousePosition(Now.X, Now.Y) || FVector2D::Distance(Now, At) > 3) return false;
		Key(EKeys::LeftMouseButton);
		return true;
	};
	auto RowOf = [this](const TCHAR* Label) { return Items.IndexOfByPredicate([&](const FMRMenuItem& I) { return I.Label.ToString() == Label; }); };
	auto Type = [this](const FString& Str) { for (TCHAR C : Str) HandleTextChar(C); };
	UMRInputConfig* C = UMRInputConfig::Get();
	switch (Phase / 4)
	{
	case 10:
	{
		CloseMenu();
		OpenMenu(EMRMenuScreen::Main);
		TArray<FString> Labels;
		for (const FMRMenuItem& I : Items) Labels.Add(I.Label.ToString());
		Report(FString::Join(Labels, TEXT("|")) == TEXT("Free roam|Drive By|Heroes & Villains|Multiplayer|Map & activities|Garage|Rider|Settings|More"), TEXT("home has the seven designed rows, Drive By and Heroes & Villains"));
		break;
	}
	case 11: OnMenuUp(FInputActionValue()); Report(Selected == 8, TEXT("up from the first row wraps to the last")); OnMenuDown(FInputActionValue()); Report(Selected == 0, TEXT("down wraps to the first")); break;
	case 12: Report(Click(EMRMenuPart::Row, 5) && Screen == EMRMenuScreen::Garage && Selected == 3, TEXT("mouse click opens the garage on Ride this vehicle")); break;
	case 13: Key(EKeys::Gamepad_FaceButton_Bottom); break;
	case 14:
		if (!IsMenuOpen()) OpenMenu(EMRMenuScreen::Garage);
		Selected = 0; Type(TEXT("sur ron"));
		Report(GarageQuery == TEXT("sur ron") && Items.Num() > 1, TEXT("garage search takes typing and finds vehicles"));
		break;
	case 15: Selected = 1; OnMenuConfirm(FInputActionValue()); Report(GarageQuery.IsEmpty() && Selected == 3, TEXT("choosing a result returns to Ride this vehicle")); break;
	case 16:
	{
		const FLinearColor Before = P->FrameColor;
		const int32 Pick = Items[3].Swatch == 4 ? 5 : 4;
		Report(Click(EMRMenuPart::Swatch, Pick) && !P->FrameColor.Equals(Before), TEXT("colour swatch changes the frame"));
		break;
	}
	case 17: Selected = 1; RebuildMenu(); { const FName Before = GarageVehicle; Report(Click(EMRMenuPart::More, 1) && GarageVehicle != Before, TEXT("value arrows work with the mouse")); } break;
	case 18: OnMenuBack(FInputActionValue()); CloseMenu(); OpenMenu(EMRMenuScreen::Main); Selected = 6; OnMenuConfirm(FInputActionValue()); Report(Screen == EMRMenuScreen::Rider && bRiderOpen, TEXT("rider editor opens")); break;
	case 19: Report(Click(EMRMenuPart::Tab, 1) && GetMenuTab() == 1, TEXT("mouse picks a section")); break;
	case 20: Key(EKeys::Gamepad_RightShoulder); Report(GetMenuTab() == 2, TEXT("right bumper moves to the next section")); Key(EKeys::Gamepad_LeftShoulder); Key(EKeys::Gamepad_LeftShoulder); Report(GetMenuTab() == 0, TEXT("left bumper moves back")); break;
	case 21:
	{
		const FString Before = P->RiderLook.Encode();
		Key(EKeys::R);
		const FString Changed = P->RiderLook.Encode();
		OnMenuBack(FInputActionValue());
		Report(Changed != Before && P->RiderLook.Encode() == Before && Screen == EMRMenuScreen::Main && Selected == 6, TEXT("leaving the rider editor without saving restores the look and the row"));
		break;
	}
	case 22:
	{
		OpenMenu(EMRMenuScreen::Rider);
		Key(EKeys::Gamepad_FaceButton_Top);
		const FString Changed = P->RiderLook.Encode();
		Selected = RowOf(TEXT("Save rider"));
		OnMenuConfirm(FInputActionValue());
		Report(P->RiderLook.Encode() == Changed && Screen == EMRMenuScreen::Main, TEXT("save rider keeps the look"));
		break;
	}
	case 23: OpenMenu(EMRMenuScreen::Map); break;
	case 24:
	{
		ClearWaypoint();
		const FVector2D At = View->MapArea.GetCenter() + FVector2D(20, 30);
		const FVector2D Want = HubCentre + FVector2D(20, 30) * HubCmPerPixel;
		SetMouseLocation(int32(At.X), int32(At.Y));
		Key(EKeys::LeftMouseButton);
		Report(bHasWaypoint && FVector2D::Distance(Waypoint, Want) < 3 * HubCmPerPixel, TEXT("clicking the map sets a waypoint there"));
		break;
	}
	case 25: { const float Before = HubCmPerPixel; Key(EKeys::MouseScrollUp); Report(HubCmPerPixel < Before, TEXT("wheel zooms the map")); break; }
	case 26: Selected = 0; OnMenuConfirm(FInputActionValue()); Report(FVector2D::Distance(Waypoint, FVector2D(-3059200, -268800)) < 1, TEXT("race circuit row sets its waypoint")); break;
	case 27: { const int32 R = RowOf(TEXT("Clear waypoint")); Report(R != INDEX_NONE, TEXT("clear waypoint offered")); Selected = R; OnMenuConfirm(FInputActionValue()); Report(!bHasWaypoint, TEXT("clear waypoint works")); OnMenuBack(FInputActionValue()); break; }
	case 28: OpenMenu(EMRMenuScreen::Settings); SelectTab(0); Report(Items[0].bOpens, TEXT("settings open on controls")); OnMenuConfirm(FInputActionValue()); SelectTab(0); Report(Screen == EMRMenuScreen::Controls, TEXT("key bindings open")); break;
	case 29:
	{
		// Two actions never end up on one key.
		const auto& All = C->GetBindables();
		const FName A = All[0].Name, B = All[1].Name;
		const FKey KeyA = C->GetKeyboardKey(A), KeyB = C->GetKeyboardKey(B);
		BeginRebind(A); Key(KeyB);
		Report(!bAwaitingKey && C->GetKeyboardKey(A) == KeyB && C->GetKeyboardKey(B) == KeyA, TEXT("rebinding to a used key swaps the two actions"));
		BeginRebind(A); Key(EKeys::T);
		Report(C->GetKeyboardKey(A) == KeyB && !RebindError.IsEmpty(), TEXT("reserved key refused with a reason"));
		BeginRebind(A); Key(EKeys::Escape);
		Report(!bAwaitingKey && C->GetKeyboardKey(A) == KeyB && Screen == EMRMenuScreen::Controls, TEXT("escape cancels rebinding and stays on the page"));
		Key(EKeys::Delete);
		Report(C->GetKeyboardKey(A) == KeyB, TEXT("one press does not reset the controls"));
		Key(EKeys::Delete);
		Report(C->GetKeyboardKey(A) == KeyA && C->GetKeyboardKey(B) == KeyB, TEXT("second press resets the controls"));
		break;
	}
	case 30: OnMenuBack(FInputActionValue()); Report(Screen == EMRMenuScreen::Settings && Selected == 0, TEXT("back returns to settings")); SelectTab(5); break;
	case 31: { const int32 R = RowOf(TEXT("Menu text size")); Selected = R; OnMenuRight(FInputActionValue()); Report(P->MenuTextSize == 110, TEXT("menu text size changes")); OnMenuLeft(FInputActionValue()); SelectTab(6); break; }
	case 32: Selected = 0; P->PlayerName.Reset(); Type(TEXT("Test Rider")); Report(P->PlayerName == TEXT("Test Rider") && Screen == EMRMenuScreen::Settings, TEXT("player name takes typing with spaces")); break;
	case 33: CloseMenu(); OpenMenu(EMRMenuScreen::Main); Selected = 3; OnMenuConfirm(FInputActionValue()); break;
	case 34:
		for (const TCHAR* Label : { TEXT("Manchester server"), TEXT("Friends"), TEXT("Host a server"), TEXT("Join by address"), TEXT("Server browser"), TEXT("Voice chat") })
		{
			Selected = RowOf(Label);
			const bool bThere = Selected != INDEX_NONE;
			if (bThere) OnMenuConfirm(FInputActionValue());
			Report(bThere && Screen != EMRMenuScreen::Multiplayer, FString::Printf(TEXT("%s opens"), Label));
			if (Screen != EMRMenuScreen::Multiplayer) OnMenuBack(FInputActionValue());
		}
		OnMenuBack(FInputActionValue());
		break;
	case 35:
		OpenMenu(EMRMenuScreen::More);
		for (const TCHAR* Label : { TEXT("World"), TEXT("Smartphone"), TEXT("Rider condition & repairs"), TEXT("Offline trainer"), TEXT("Mods & custom maps"), TEXT("Credits"), TEXT("Exit game") })
			Report(RowOf(Label) != INDEX_NONE, FString::Printf(TEXT("More has %s"), Label));
		break;
	case 36: Report(Click(EMRMenuPart::Back, 0) && Screen == EMRMenuScreen::Main, TEXT("footer Back is clickable")); break;
	case 37: Report(Click(EMRMenuPart::Back, 0) && !IsMenuOpen() && V->GetCameraMode() != EMRCameraMode::GaragePreview, TEXT("back from home resumes riding with the riding camera")); break;
	case 38: UE_LOG(LogTemp, Display, TEXT("MenuCheck finished")); CheckPhase = -1; ConsoleCommand(TEXT("quit")); break;
	default: break;
	}
}
#endif
