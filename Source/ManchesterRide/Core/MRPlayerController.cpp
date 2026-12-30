#include "Core/MRPlayerController.h"
#include "Vehicles/MRPhone.h"

#include "ManchesterRide.h"
#include "Core/MRGameInstance.h"
#include "Core/MRModManager.h"
#include "Core/MRGameMode.h"
#include "Core/MRGameState.h"
#include "Core/MRPlayerState.h"
#include "Core/MRSaveGame.h"
#include "Input/MRInputConfig.h"
#include "Net/MRNetworkSettings.h"
#include "Net/MRServerClient.h"
#include "Vehicles/MRRideVehicle.h"
#include "World/MRFighter.h"
#include "World/MRHeroMatch.h"
#include "Core/MRDriveBySave.h"
#include "World/MRDriveByArena.h"
#include "Vehicles/MRStunts.h"
#include "Vehicles/MRVehicleLibrary.h"
#include "World/MRGeoWorld.h"
#include "World/MRPhotoLayer.h"
#include "World/MRMapData.h"
#include "World/MRRouter.h"
#include "Async/Async.h"
#include "Camera/CameraActor.h"
#include "UnrealClient.h"
#include "Camera/CameraComponent.h"
#include "GeoProjection.h"
#include "World/MRWorldEnvironment.h"

#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "EnhancedPlayerInput.h"
#include "Engine/LocalPlayer.h"
#include "HAL/PlatformApplicationMisc.h"
#include "Kismet/KismetSystemLibrary.h"

#define LOCTEXT_NAMESPACE "MRMenu"

bool AMRPlayerController::bShownStartMenu = false;

AMRPlayerController::AMRPlayerController()
{
	bShowMouseCursor = false;
}

UMRGameInstance* AMRPlayerController::GetMRGameInstance() const
{
	return GetGameInstance<UMRGameInstance>();
}

UMRSaveGame* AMRPlayerController::GetProfile() const
{
	const UMRGameInstance* GI = GetMRGameInstance();
	return GI ? GI->GetProfile() : nullptr;
}

AMRRideVehicle* AMRPlayerController::GetVehicle() const
{
	return Cast<AMRRideVehicle>(GetPawn());
}

void AMRPlayerController::SaveProfile()
{
	if (UMRGameInstance* GI = GetMRGameInstance()) GI->SaveProfile();
}

void AMRPlayerController::BeginPlay()
{
	Super::BeginPlay();
	if (!IsLocalController()) return;

	if (const UMRSaveGame* P = GetProfile())
	{
		UMRInputConfig::Get()->Rebuild(P->KeyBindings, P->bInvertLookY);
		GarageVehicle = P->VehicleId;
	}
	BindAllActions();
	ApplyInputContexts();
	FMRMapData::Get(); // start loading the county map (M) in the background
	// -ViewCam=lat,lon,heightM,yawDeg,pitchDeg: a fixed camera anywhere (landmark screenshots). Yaw 0 = north.
	FString ViewCam;
	if (FParse::Value(FCommandLine::Get(), TEXT("ViewCam="), ViewCam, false))
	{
		TArray<FString> P;
		ViewCam.ParseIntoArray(P, TEXT(","));
		if (P.Num() >= 5)
		{
			double X = 0, Y = 0;
			MRGeo::LocalToUnreal(MRGeo::ToLocal(MRGeo::FLatLon{ FCString::Atod(*P[0]), FCString::Atod(*P[1]) }), X, Y);
			float Gz = 0.f;
			AMRGeoWorld::GetGroundHeight(X, Y, Gz);
			const FVector Loc(X, Y, Gz + FCString::Atof(*P[2]) * 100.f);
			const FRotator Rot(FCString::Atof(*P[4]), FCString::Atof(*P[3]) - 90.f, 0.f); // compass yaw -> Unreal yaw (+X east, +Y south)
			FTimerHandle CamHandle;
			GetWorldTimerManager().SetTimer(CamHandle, FTimerDelegate::CreateWeakLambda(this, [this, Loc, Rot]()
			{
				FActorSpawnParameters SP;
				SP.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
				if (ACameraActor* Cam = GetWorld()->SpawnActor<ACameraActor>(Loc, Rot, SP))
				{
					Cam->GetCameraComponent()->SetFieldOfView(70.f);
					SetViewTarget(Cam);
					if (AMRRideVehicle* V = GetVehicle()) V->SetActorLocation(Loc - FVector(0, 0, 200.f), false, nullptr, ETeleportType::TeleportPhysics); // stream the area
				}
			}), 2.f, false);
		}
	}
	float TestMapZoom = 0.f; // -MapZoom=<cm per pixel>: open the full map on start (automated screenshots)
	if (FParse::Value(FCommandLine::Get(), TEXT("MapZoom="), TestMapZoom))
	{
		FTimerHandle MapHandle;
		GetWorldTimerManager().SetTimer(MapHandle, FTimerDelegate::CreateWeakLambda(this, [this, TestMapZoom]()
		{
			OnOpenMap(FInputActionValue());
			MapCmPerPixel = FMath::Clamp(TestMapZoom, 40.f, 20000.f);
		}), 3.f, false);
	}
	FString TestWaypoint; // -Waypoint=<lat>,<lon>: set a waypoint on start (automated screenshots)
	if (FParse::Value(FCommandLine::Get(), TEXT("Waypoint="), TestWaypoint, false)) // false: keep the comma
	{
		FString A, B;
		if (TestWaypoint.Split(TEXT(","), &A, &B))
		{
			const float Lat = FCString::Atof(*A), Lon = FCString::Atof(*B);
			FTimerHandle WpHandle;
			GetWorldTimerManager().SetTimer(WpHandle, FTimerDelegate::CreateWeakLambda(this, [this, Lat, Lon]() { MRWaypoint(Lat, Lon); }), 2.f, false);
			if (FParse::Param(FCommandLine::Get(), TEXT("TeleportWaypoint"))) // testing: jump there once the road network has loaded
			{
				FTimerHandle TpHandle;
				GetWorldTimerManager().SetTimer(TpHandle, FTimerDelegate::CreateWeakLambda(this, [this]() { TeleportToWaypoint(); }), 6.f, false);
			}
		}
	}

	// Photoreal map from the saved profile (the world actors exist by now; give streaming a moment).
	// Host / solo only: friends who join get the host's choice through the game state.
	// -PhotoMap (testing): switch it on with the saved token without changing the profile.
	if (const UMRSaveGame* P = GetProfile(); HasAuthority() && P && (P->bPhotoMap || FParse::Param(FCommandLine::Get(), TEXT("PhotoMap"))) && !P->PhotoMapToken.IsEmpty() && AMRPhotoLayer::IsAvailable())
	{
		const FString Tok = P->PhotoMapToken;
		FTimerHandle PhotoHandle;
		GetWorldTimerManager().SetTimer(PhotoHandle, FTimerDelegate::CreateWeakLambda(this, [this, Tok]()
		{
			if (AMRGameState* GS = GetWorld()->GetGameState<AMRGameState>()) GS->SetPhotoMap(true, Tok);
		}), 1.5f, false);
	}

	// -Vehicle=<id> (automated screenshot runs): ride that vehicle without touching the saved profile.
	FString TestVehicle;
	if (HasAuthority() && FParse::Value(FCommandLine::Get(), TEXT("Vehicle="), TestVehicle))
	{
		FTimerHandle Handle;
		GetWorldTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(this, [this, TestVehicle]()
		{
			if (AMRGameMode* GM = GetWorld()->GetAuthGameMode<AMRGameMode>())
			{
				GM->ChangeVehicle(this, FName(*TestVehicle), FLinearColor(0.75f, 0.08f, 0.08f), FLinearColor(0.04f, 0.1f, 0.35f), FLinearColor(0.92f, 0.92f, 0.92f));
			}
		}), 1.f, false);
	}

	if (GetNetMode() == NM_Client)
	{
		if (UMRGameInstance* GI = GetMRGameInstance()) GI->NotifyConnectedToServer();
	}
	if (UMRGameInstance* GI = GetMRGameInstance())
		if (const FString Line = GI->TakeSaveNotice(); !Line.IsEmpty()) { LocalNotice(Line); NoticeUntil += 12.; }
	if (!bShownStartMenu && GetNetMode() == NM_Standalone)
	{
		bShownStartMenu = true;
		UMRServerClient* SC = GetServer();
		FString TestLogin; // automated tests: -ServerLogin=name:password [-ServerRegister]
		if (SC && FParse::Value(FCommandLine::Get(), TEXT("ServerLogin="), TestLogin, false) && TestLogin.Contains(TEXT(":")))
		{
			FString N, Pw;
			TestLogin.Split(TEXT(":"), &N, &Pw);
			SC->Connect(FParse::Param(FCommandLine::Get(), TEXT("ServerRegister")) ? EMRLoginMode::Register : EMRLoginMode::Password, N, Pw, true);
		}
		// -JoinServer (the installer passes it after an update): straight back onto the server with the saved login.
		else if (SC && FParse::Param(FCommandLine::Get(), TEXT("JoinServer")) && SC->HasSavedLogin())
		{
			SC->Connect(EMRLoginMode::Saved, FString(), FString());
			OpenMenu(EMRMenuScreen::Server);
		}
		// -NoMenu starts straight in free roam (automated screenshot/soak runs).
		else if (!FParse::Param(FCommandLine::Get(), TEXT("NoMenu"))) OpenMenu(EMRMenuScreen::Main);
	}
	else if (const UMRGameInstance* GI = GetMRGameInstance(); GI && GI->GetLastError() != EMRConnectError::None)
	{
		OpenMenu(EMRMenuScreen::Multiplayer); // came back from a failed/lost connection: show why
	}
}

void AMRPlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();
	BindAllActions();
}

void AMRPlayerController::BindAllActions()
{
	UEnhancedInputComponent* EIC = Cast<UEnhancedInputComponent>(InputComponent);
	if (!EIC || bInputBound) return;
	bInputBound = true;
	UMRInputConfig* C = UMRInputConfig::Get();
	EIC->BindAction(C->GearUp, ETriggerEvent::Started, this, &AMRPlayerController::OnGearUp);
	EIC->BindAction(C->GearDown, ETriggerEvent::Started, this, &AMRPlayerController::OnGearDown);
	EIC->BindAction(C->AssistUp, ETriggerEvent::Started, this, &AMRPlayerController::OnAssistUp);
	EIC->BindAction(C->AssistDown, ETriggerEvent::Started, this, &AMRPlayerController::OnAssistDown);
	EIC->BindAction(C->CameraToggle, ETriggerEvent::Started, this, &AMRPlayerController::OnCamera);
	EIC->BindAction(C->Respawn, ETriggerEvent::Started, this, &AMRPlayerController::OnRespawn);
	EIC->BindAction(C->OpenMenu, ETriggerEvent::Started, this, &AMRPlayerController::OnOpenMenu);
	EIC->BindAction(C->Dismount, ETriggerEvent::Triggered, this, &AMRPlayerController::OnDismount);
	EIC->BindAction(C->SelfDestruct, ETriggerEvent::Triggered, this, &AMRPlayerController::OnSelfDestruct);
	EIC->BindAction(C->OpenMap, ETriggerEvent::Started, this, &AMRPlayerController::OnOpenMap);
	EIC->BindAction(C->Replay, ETriggerEvent::Started, this, &AMRPlayerController::OnReplay);
	EIC->BindAction(C->MenuUp, ETriggerEvent::Started, this, &AMRPlayerController::OnMenuUp);
	EIC->BindAction(C->MenuDown, ETriggerEvent::Started, this, &AMRPlayerController::OnMenuDown);
	EIC->BindAction(C->MenuLeft, ETriggerEvent::Started, this, &AMRPlayerController::OnMenuLeft);
	EIC->BindAction(C->MenuRight, ETriggerEvent::Started, this, &AMRPlayerController::OnMenuRight);
	EIC->BindAction(C->MenuConfirm, ETriggerEvent::Started, this, &AMRPlayerController::OnMenuConfirm);
	EIC->BindAction(C->MenuBack, ETriggerEvent::Started, this, &AMRPlayerController::OnMenuBack);
}

void AMRPlayerController::ApplyInputContexts()
{
	UEnhancedInputLocalPlayerSubsystem* Sub = GetLocalPlayer() ? ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(GetLocalPlayer()) : nullptr;
	if (!Sub) return;
	Sub->ClearAllMappings();
	if (bChatOpen || IsFreeCamera()) return; // typing: no riding or menu keys at all
	UMRInputConfig* C = UMRInputConfig::Get();
	// The full map takes the menu context too, so riding keys (W/S/Esc...) don't fire underneath it.
	Sub->AddMappingContext((IsMenuOpen() || bMapOpen) ? C->MenuContext.Get() : C->RidingContext.Get(), 0);
	// Only Drive By has combat keys. They sit above the riding keys and go when the mode ends.
	if ((HasDriveGuns() || HeroMatch) && !IsMenuOpen() && !bMapOpen) Sub->AddMappingContext(C->CombatContext.Get(), 1);
}

// ---------------------------------------------------------------------------
// Full-screen map (M)
// ---------------------------------------------------------------------------

void AMRPlayerController::OnOpenMap(const FInputActionValue&)
{
	if (IsMenuOpen() || bMapOpen) return;
	bMapOpen = true;
	MapOpenedFrame = GFrameCounter; // the same key press must not also close it this frame
	MapCentre = GetVehicle() ? FVector2D(GetVehicle()->GetActorLocation()) : FVector2D::ZeroVector;
	if (MapCmPerPixel <= 0.f) MapCmPerPixel = 400.f; // 4 m per pixel: a few streets around you
	FMRMapData::Get();                                // start loading the county overview if needed
	FMRRouteGraph::Get();                             // and the road network for waypoints
	bShowMouseCursor = true;                          // click the map to set a waypoint
	ApplyInputContexts();
}

void AMRPlayerController::CloseMap()
{
	if (!bMapOpen) return;
	bMapOpen = false;
	bShowMouseCursor = false;
	ApplyInputContexts();
}

// ---------------------------------------------------------------------------
// Waypoint sat-nav
// ---------------------------------------------------------------------------

void AMRPlayerController::SetWaypoint(const FVector2D& P)
{
	bHasWaypoint = true;
	Waypoint = P;
	Route.Reset();
	RouteSeg = 0;
	bRouteFailed = false;
	bRouting = false;
	++RouteRequestId; // drop any route still being worked out for the old waypoint
	LastRouteRequest = -100.0;
	RequestRoute();
}

void AMRPlayerController::ClearWaypoint()
{
	bHasWaypoint = false;
	Route.Reset();
	bRouting = false;
	bRouteFailed = false;
	++RouteRequestId;
}

bool AMRPlayerController::TryRoadTravel(FVector2D Point, bool bMapMarker)
{
	auto* Ride=GetVehicle();
	if (!GetRules().Travel || bActivityActive || !Ride || Ride->IsReplayPlaying() || Ride->IsOnFoot())
	{
		LocalNotice(TEXT("Fast travel works in free roam, on your bike and outside timed routes"));
		return false;
	}
	if (IsOfflineSession()) return ArriveNear(Point,bMapMarker);
	auto* Relay=GetServer();
	if (Relay && Relay->GetState()!=EMRServerState::Offline)
	{
		// The relay decides (allow-player-teleport, matches), then moves the rider. See UMRServerClient::AskToTravel.
		FVector2D Site; float Yaw=0;
		if (!Relay->IsOnline()) LocalNotice(TEXT("Wait until you are connected"));
		else if (Relay->GetRoom().Id && Relay->GetRoom().Mode!=0) LocalNotice(TEXT("No fast travel during a match"));
		else if (FindArrival(Point,bMapMarker,Site,Yaw)) return Relay->AskToTravel(Site,Yaw);
		return false;
	}
	const auto* GS=GetWorld()->GetGameState<AMRGameState>();
	const auto* GI=GetMRGameInstance();
	if (!GS || GS->Competition!=EMRCompetition::None || !GI || GI->IsSessionPending())
	{
		LocalNotice(TEXT("No fast travel right now"));
		return false;
	}
	return ArriveNear(Point,bMapMarker); // a session hosted from the game
}

bool AMRPlayerController::ArriveNear(FVector2D Point, bool bMapMarker)
{
	FVector2D Site; float Yaw=0;
	if (!FindArrival(Point,bMapMarker,Site,Yaw)) return false;
	GetVehicle()->TeleportRider(Site,Yaw);
	return true;
}

bool AMRPlayerController::FindArrival(FVector2D Point, bool bMapMarker, FVector2D& Site, float& Yaw)
{
	auto* Ride=GetVehicle();
	if (!Ride) return false;
	auto* Geo=AMRGeoWorld::Find(this);
	const auto Graph=FMRRouteGraph::Get();
	if (!Geo || !Graph || Point.ContainsNaN())
	{
		LocalNotice(TEXT("Manchester roads are unavailable"));
		return false;
	}
	// The purpose-built parks have no OSM road through the arena. Check their approach pads separately.
	if (bMapMarker)
	{
		for (const FVector2D Hub : {FVector2D(-3059200,-268800),FVector2D(2163200,-755200)})
		{
			if (FVector2D::Distance(Point,Hub)>12000.) continue;
			for (const double X : {-9400.,9400.,0.})
			{
				Site=Hub+FVector2D(X,0.);
				if (!Geo->CanArriveAt(Site,Ride)) continue;
				Yaw=X<0?-90.f:90.f;
				return true;
			}
		}
	}
	for (int I=0; I<12; ++I)
	{
		const double A=I*2.4;
		const FVector2D Sample=Point+FVector2D(FMath::Cos(A),FMath::Sin(A))*(I*850.);
		FMRRouteGraph::FSnap Snap;
		if (!Graph->Snap(Sample,bMapMarker?30000.f:12000.f,Snap)) continue;
		const auto& E=Graph->Edges[Snap.Edge];
		Site=FVector2D(Snap.P);
		const auto Dir=Graph->Points[E.First+Snap.Seg+1]-Graph->Points[E.First+Snap.Seg];
		if (((E.Flags>>8)&255)>3 || Dir.IsNearlyZero() || FVector2D::Distance(Point,Site)>30000. ||
			!Geo->CanArriveAt(Site,Ride)) continue;
		Yaw=FMath::RadiansToDegrees(FMath::Atan2(Dir.Y,Dir.X));
		return true;
	}
	LocalNotice(TEXT("No clear road found. Try a nearby street."));
	return false;
}

void AMRPlayerController::TeleportToWaypoint()
{
	if (!bHasWaypoint || !TryRoadTravel(Waypoint,true)) return;
	// Online the marker stays until the server has agreed and the rider is there.
	if (const auto* Relay=GetServer(); !Relay || !Relay->IsOnline()) ClearWaypoint();
	if (bMapOpen) CloseMap();
	if (IsMenuOpen()) CloseMenu();
}

void AMRPlayerController::MRWaypoint(float LatOrX, float LonOrY)
{
	// MRWaypoint <lat> <lon> (e.g. 53.4831 -2.2004 for the Etihad), or Unreal X Y in cm.
	if (FMath::Abs(LatOrX) <= 90.f && FMath::Abs(LonOrY) <= 180.f)
	{
		double X, Y;
		MRGeo::LocalToUnreal(MRGeo::ToLocal(MRGeo::FLatLon{ LatOrX, LonOrY }), X, Y);
		SetWaypoint(FVector2D(X, Y));
	}
	else SetWaypoint(FVector2D(LatOrX, LonOrY));
}

void AMRPlayerController::RequestRoute()
{
	const AMRRideVehicle* V = GetVehicle();
	if (!V || !bHasWaypoint || bRouting) return;
	const TSharedPtr<const FMRRouteGraph> G = FMRRouteGraph::Get();
	if (!G.IsValid()) return; // still loading: UpdateRoute asks again
	bRouting = true;
	LastRouteRequest = GetWorld()->GetTimeSeconds();
	const int32 Id = ++RouteRequestId;
	const FVector2D From(V->GetActorLocation()), To = Waypoint;
	TWeakObjectPtr<AMRPlayerController> WeakThis(this);
	const MRSim::EVehicleCategory Ridden = V->GetParams().Category;
	const bool bMotorways = Ridden == MRSim::EVehicleCategory::Motorcycle; // no bicycles, scooters or dirt bikes on the motorway
	Async(EAsyncExecution::ThreadPool, [G, From, To, Id, bMotorways, WeakThis]()
	{
		TArray<FVector2f> Pts;
		float Len = 0.f;
		const double T0 = FPlatformTime::Seconds();
		const bool bOk = G->FindRoute(From, To, Pts, Len, 30000.f, bMotorways);
		UE_LOG(LogManchesterRide, Log, TEXT("Route: %s, %.2f km, %d points (%.0f ms)"), bOk ? TEXT("found") : TEXT("none"), Len / 100000.f, Pts.Num(), (FPlatformTime::Seconds() - T0) * 1000.0);
		AsyncTask(ENamedThreads::GameThread, [WeakThis, Id, bOk, Pts = MoveTemp(Pts)]() mutable
		{
			AMRPlayerController* PC = WeakThis.Get();
			if (!PC || Id != PC->RouteRequestId) return; // waypoint changed meanwhile
			PC->bRouting = false;
			PC->bRouteFailed = !bOk;
			PC->Route = MoveTemp(Pts);
			PC->RouteSeg = 0;
		});
	});
}

void AMRPlayerController::UpdateRoute()
{
	if (!bHasWaypoint) return;
	const AMRRideVehicle* V = GetVehicle();
	if (!V) return;
	const float Now = GetWorld()->GetTimeSeconds();
	const FVector2D Me(V->GetActorLocation());
	auto Arrive = [&]() { ArrivedTime = Now; ClearWaypoint(); };
	if (FVector2D::Distance(Me, Waypoint) < 2500.f) { Arrive(); return; } // within 25 m

	if (Route.Num() < 2)
	{
		RouteRemainingCm = FVector2D::Distance(Me, Waypoint);
		if (!bRouting && Now - LastRouteRequest > 2.0) RequestRoute();
		return;
	}
	// Where along the route you are: search near the last position first, then the whole route.
	int32 Seg; float T;
	float D = MRDistanceToPolyline(Route, Me, RouteSeg - 2, RouteSeg + 60, Seg, T);
	if (D > 3000.f) D = MRDistanceToPolyline(Route, Me, 0, Route.Num(), Seg, T);
	RouteSeg = Seg;
	RouteHere = FMath::Lerp(Route[Seg], Route[Seg + 1], T);
	float Rem = FVector2f::Distance(RouteHere, Route[Seg + 1]);
	for (int32 i = Seg + 1; i + 1 < Route.Num(); ++i) Rem += FVector2f::Distance(Route[i], Route[i + 1]);
	RouteRemainingCm = Rem;
	if (Rem < 2500.f) { Arrive(); return; }
	// Off the route by more than 40 m (wrong turn, short cut, respawn): work out a new one.
	if (D > 4000.f && !bRouting && Now - LastRouteRequest > 3.0) RequestRoute();
}

void AMRPlayerController::UpdateMapInput(float DeltaTime)
{
	// Polled directly: smooth panning and zooming while keys are held.
	auto Down = [&](const FKey& K) { return IsInputKeyDown(K); };
	auto Pressed = [&](const FKey& K) { return WasInputKeyJustPressed(K); };
	const FKey MapKey = UMRInputConfig::Get()->GetKeyboardKey(TEXT("Map"));
	if (GFrameCounter != MapOpenedFrame && (Pressed(MapKey) || Pressed(EKeys::Escape) || Pressed(EKeys::Gamepad_FaceButton_Right) || Pressed(EKeys::Gamepad_RightThumbstick)))
	{
		CloseMap();
		return;
	}
	FVector2D Pan(0, 0);
	if (Down(EKeys::W) || Down(EKeys::Up)) Pan.Y -= 1.f;
	if (Down(EKeys::S) || Down(EKeys::Down)) Pan.Y += 1.f;
	if (Down(EKeys::A) || Down(EKeys::Left)) Pan.X -= 1.f;
	if (Down(EKeys::D) || Down(EKeys::Right)) Pan.X += 1.f;
	Pan.X += GetInputAnalogKeyState(EKeys::Gamepad_LeftX);
	Pan.Y -= GetInputAnalogKeyState(EKeys::Gamepad_LeftY);
	const float Boost = (Down(EKeys::LeftShift) || Down(EKeys::Gamepad_LeftTrigger)) ? 3.f : 1.f;
	MapCentre += Pan * (MapCmPerPixel * 700.f * Boost * DeltaTime); // ~700 screen px per second

	float Zoom = 0.f;
	if (Pressed(EKeys::MouseScrollUp)) Zoom -= 0.25f;
	if (Pressed(EKeys::MouseScrollDown)) Zoom += 0.25f;
	if (Down(EKeys::E) || Down(EKeys::PageUp) || Down(EKeys::Add) || Down(EKeys::Gamepad_RightShoulder)) Zoom -= 1.5f * DeltaTime;
	if (Down(EKeys::Q) || Down(EKeys::PageDown) || Down(EKeys::Subtract) || Down(EKeys::Gamepad_LeftShoulder)) Zoom += 1.5f * DeltaTime;
	if (Zoom != 0.f) MapCmPerPixel = FMath::Clamp(MapCmPerPixel * FMath::Exp(Zoom), 40.f, 20000.f); // 0.4 m/px to 200 m/px
	if (Pressed(EKeys::SpaceBar) || Pressed(EKeys::Gamepad_FaceButton_Bottom))
	{
		if (const AMRRideVehicle* V = GetVehicle()) MapCentre = FVector2D(V->GetActorLocation());
	}
	// Waypoints: click where you want to go (or Enter / X for the crosshair in the middle).
	if (Pressed(EKeys::LeftMouseButton))
	{
		float Mx = 0.f, My = 0.f;
		int32 Vw = 0, Vh = 0;
		if (GetMousePosition(Mx, My))
		{
			GetViewportSize(Vw, Vh);
			SetWaypoint(MapCentre + (FVector2D(Mx, My) - FVector2D(Vw, Vh) * 0.5) * MapCmPerPixel);
		}
	}
	if (Pressed(EKeys::Enter) || Pressed(EKeys::Gamepad_FaceButton_Left)) SetWaypoint(MapCentre);
	if (Pressed(EKeys::T) || Pressed(EKeys::Gamepad_LeftThumbstick)) { TeleportToWaypoint(); return; }
	if (Pressed(EKeys::RightMouseButton) || Pressed(EKeys::BackSpace) || Pressed(EKeys::Delete) || Pressed(EKeys::Gamepad_FaceButton_Top)) ClearWaypoint();
}

// ---------------------------------------------------------------------------
// Riding input
// ---------------------------------------------------------------------------

void AMRPlayerController::PlayerTick(float DeltaTime)
{
	Super::PlayerTick(DeltaTime);
	if (!IsLocalController()) return;

	AMRRideVehicle* V = GetVehicle();
	if (V != LastVehicle.Get())
	{
		if (auto* Old=LastVehicle.Get()) { Old->SetRadio(0,0,0,false,false); Old->LocalRide={}; Old->TakeImpact(); Old->ClearPulse(); }
		LastVehicle = V;
		ApplyProfileToVehicle();
	}
	if (bMapOpen)
	{
		if (IsMenuOpen()) CloseMap();
		else UpdateMapInput(DeltaTime);
	}
	UpdateRoute();
	if (bActivityActive && V && FVector2D::Distance(FVector2D(V->GetActorLocation()), ActivityDestination) < 2500.f)
	{
		bActivityActive = false;
		const float Time = GetWorld()->GetTimeSeconds() - ActivityStarted;
		if (UMRSaveGame* P = GetProfile())
		{
			if (P->BestActivitySeconds <= 0.f || Time < P->BestActivitySeconds) P->BestActivitySeconds = Time;
			SaveProfile();
		}
		ClientMessage(FString::Printf(TEXT("Activity complete in %.2f seconds. Best %.2f"), Time, GetProfile() ? GetProfile()->BestActivitySeconds : Time));
	}
	TickPhone();
	TickLocalSystems(DeltaTime);
	TickFreeCamera(DeltaTime);
	UpdateRidingInput(DeltaTime);
	TickSoloDrive(DeltaTime);
	TickDuel(DeltaTime);
	TickHeroes(DeltaTime);
	TickMenu(DeltaTime);
#if WITH_EDITOR && SINGLE_PLAYER_OFFLINE
	if (FParse::Param(FCommandLine::Get(),TEXT("MROfflineCheck")) && FParse::Param(FCommandLine::Get(),TEXT("NoMenu")) &&
		FString(FCommandLine::Get()).Contains(TEXT("-UserDir=")) && V && GetWorld()->GetTimeSeconds()>3.f)
		CheckOfflineSystems();
	else if (FParse::Param(FCommandLine::Get(),TEXT("MRRelayCheck")) && FParse::Param(FCommandLine::Get(),TEXT("NoMenu"))
		&& V && GetWorld()->GetTimeSeconds()>3.f)
		CheckLocalRelay();
#if CSV_PROFILER
	else if (int32 Preset=0; FParse::Value(FCommandLine::Get(),TEXT("MRPerf="),Preset) && FParse::Param(FCommandLine::Get(),TEXT("NoMenu")) &&
		FCString::Strifind(FCommandLine::Get(),TEXT("-UserDir="))) RunPerfCapture();
#endif
	else if (FParse::Param(FCommandLine::Get(),TEXT("MRCityCheck")) && FParse::Param(FCommandLine::Get(),TEXT("NoMenu")) &&
		FString(FCommandLine::Get()).Contains(TEXT("-UserDir=")) && V && GetWorld()->GetTimeSeconds()>3.f)
		CheckCityTraffic();
	else if (FParse::Param(FCommandLine::Get(),TEXT("MRGarageCheck")) && FParse::Param(FCommandLine::Get(),TEXT("NoMenu")) &&
		FString(FCommandLine::Get()).Contains(TEXT("-UserDir=")) && V && GetWorld()->GetTimeSeconds()>3.f)
		CheckGarage();
	else if (FParse::Param(FCommandLine::Get(),TEXT("MRHeroCheck")) && FParse::Param(FCommandLine::Get(),TEXT("NoMenu")) &&
		FString(FCommandLine::Get()).Contains(TEXT("-UserDir=")) && V && GetWorld()->GetTimeSeconds()>3.f)
		CheckHeroes();
	else if ((FParse::Param(FCommandLine::Get(),TEXT("MRMenuShot")) || FParse::Param(FCommandLine::Get(),TEXT("MRMenuCheck"))) &&
		FParse::Param(FCommandLine::Get(),TEXT("NoMenu")) && FString(FCommandLine::Get()).Contains(TEXT("-UserDir=")) && V && GetWorld()->GetTimeSeconds()>3.f)
		CheckMenus();
	else if (FCString::Strifind(FCommandLine::Get(),TEXT("-MRFriendsCheck=")) && FParse::Param(FCommandLine::Get(),TEXT("NoMenu")) &&
		FString(FCommandLine::Get()).Contains(TEXT("-UserDir=")) && V && GetWorld()->GetTimeSeconds()>3.f)
		CheckFriends();
	else if (FCString::Strifind(FCommandLine::Get(),TEXT("-MRRoomsCheck=")) && FParse::Param(FCommandLine::Get(),TEXT("NoMenu")) &&
		FString(FCommandLine::Get()).Contains(TEXT("-UserDir=")) && V && GetWorld()->GetTimeSeconds()>3.f)
		CheckRooms();
	else if (FCString::Strifind(FCommandLine::Get(),TEXT("-MRFightsCheck=")) && FParse::Param(FCommandLine::Get(),TEXT("NoMenu")) &&
		FString(FCommandLine::Get()).Contains(TEXT("-UserDir=")) && V && GetWorld()->GetTimeSeconds()>3.f)
		CheckFights();
	else if (FCString::Strifind(FCommandLine::Get(),TEXT("-MRDuelsCheck=")) && FParse::Param(FCommandLine::Get(),TEXT("NoMenu")) &&
		FString(FCommandLine::Get()).Contains(TEXT("-UserDir=")) && V && GetWorld()->GetTimeSeconds()>3.f)
		CheckDuels();
	else if (FCString::Strifind(FCommandLine::Get(),TEXT("-MRReturnCheck=")) && FParse::Param(FCommandLine::Get(),TEXT("NoMenu")) &&
		FString(FCommandLine::Get()).Contains(TEXT("-UserDir=")) && V && GetWorld()->GetTimeSeconds()>3.f)
		CheckReturn();
#endif

	if (UMRServerClient* SC = GetServer())
	{
		if (SC->ConsumeJustJoined() && (Screen == EMRMenuScreen::Server || Screen == EMRMenuScreen::ServerLogin || Screen == EMRMenuScreen::ServerRegister))
		{
			LoginPassword.Reset(); RegPassword.Reset(); RegPassword2.Reset();
			CloseMenu(); // on the server: ride
		}
		if (SC->ConsumeJustMoved())
		{
			SetHeroes(-1);
			if (Screen == EMRMenuScreen::Browser || Screen == EMRMenuScreen::RoomPassword) { RoomPassDraft.Reset(); CloseMenu(); } // on another server: ride
			if (SC->MayFight()) { CloseMenu(); OpenMenu(EMRMenuScreen::Heroes); } // or choose who to be
			else if (SC->InDriveBy()) CloseMenu();
		}
		if (bChatOpen && !SC->IsOnline()) CloseChat();
		if (FVector2D Meet; SC->TakeMeetingPoint(Meet)) SetWaypoint(Meet);
		if (FString Line; FPlatformTime::Seconds() > NoticeUntil && SC->TakeNotice(Line)) { LocalNotice(Line); NoticeUntil += 1.; }
	}
}

UMRServerClient* AMRPlayerController::GetServer() const { return UMRServerClient::Get(this); }

bool AMRPlayerController::IsEditingText() const
{
	return IsMenuOpen() && !bAwaitingKey && Items.IsValidIndex(Selected) && Items[Selected].EditText != nullptr;
}

void AMRPlayerController::OpenChat(const FString& Prefill)
{
	bChatOpen = true;
	ChatDraft = Prefill;
	if (UMRServerClient* SC = GetServer()) SC->SetPushToTalk(false);
	ApplyInputContexts();
}

void AMRPlayerController::CloseChat()
{
	if (!bChatOpen) return;
	bChatOpen = false;
	ChatDraft.Reset();
	SkipChar = 0;
	ApplyInputContexts();
}

bool AMRPlayerController::HandleTextChar(TCHAR C)
{
	if (SkipChar != 0)
	{
		const TCHAR Skip = SkipChar;
		SkipChar = 0;
		if (FChar::ToLower(C) == Skip) return true;
	}
	const bool bTyping = bChatOpen || IsEditingText();
	if (!bTyping) return false;
	if (C < 32 || C == 127) return true; // Enter, Backspace, Ctrl+V etc. arrive as keys (InputKey)
	if (bChatOpen)
	{
		if (ChatDraft.Len() < 200) ChatDraft.AppendChar(C);
		return true;
	}
	FMRMenuItem& I = Items[Selected];
	if (I.EditText->Len() < I.MaxLen) I.EditText->AppendChar(C);
	EditedText();
	return true;
}

void AMRPlayerController::ApplyProfileToVehicle()
{
	AMRRideVehicle* V = GetVehicle();
	const UMRSaveGame* P = GetProfile();
	if (!V || !P) return;
	MRSim::FAssistSettings A;
	A.WheelieAssist = static_cast<MRSim::EWheelieAssist>(FMath::Clamp<int32>(P->WheelieAssist, 0, 2));
	A.bAutoClutch = P->bAutoClutch;
	A.bAutoShift = P->bAutoShift;
	A.bLandingAssist = P->bLandingAssist;
	A.bABS = P->bABS;
	A.SteerSensitivity = P->SteerSensitivity;
	V->SetAssistSettings(A);
	V->SetTune(P->VehicleTune.FindRef(V->GetVehicleId()));
	V->PreviewBikeColours(P->FrameColor, P->RimColor, P->PlasticColor);
	V->SetCameraSensitivity(P->CameraSensitivity);
	V->SetCameraMode((IsMenuOpen() && Screen != EMRMenuScreen::Phone) ? EMRCameraMode::GaragePreview : (P->bFirstPerson ? EMRCameraMode::FirstPerson : EMRCameraMode::ThirdPerson));
	if (HeroMatch) SetViewTarget(HeroMatch->GetCamera());
	else SetViewTarget(V);
}

void AMRPlayerController::UpdateRidingInput(float DeltaTime)
{
	AMRRideVehicle* V = GetVehicle();
	UEnhancedPlayerInput* EIn = Cast<UEnhancedPlayerInput>(PlayerInput);
	const UMRSaveGame* P = GetProfile();
	if (!V || !EIn || !P) return;
	if (bAutopilot) return;
	if (HeroMatch) { V->SetRiderInput(MRSim::FRiderInput()); bWheelVisible=false; return; } // somebody else is walking

	MRSim::FRiderInput In;
	if (!IsMenuOpen() && !bChatOpen && !bMapOpen && !IsFreeCamera())
	{
		const UMRInputConfig* C = UMRInputConfig::Get();
		auto Axis = [&](const UInputAction* A) { return EIn->GetActionValue(A).Get<float>(); };
		auto Button = [&](const UInputAction* A) { return EIn->GetActionValue(A).Get<bool>(); };

		In.Throttle = FMath::Clamp(Axis(C->Throttle), 0.f, 1.f);
		if (P->bSteeringWheelMode) In.Throttle = FMath::Clamp(Axis(C->Throttle), 0.f, 1.f);
		In.FrontBrake = FMath::Clamp(Axis(C->FrontBrake) * P->BrakeSensitivity, 0.f, 1.f);
		// S/brake brakes while rolling forwards; once stopped (and not pedalling) holding it reverses.
		// Latched so it keeps reversing through zero instead of flicking back to braking.
		const float Fwd = V->GetSpeedMps();
		if (In.FrontBrake > 0.3f && In.Throttle < 0.05f && (Fwd < 0.4f || bReversing))
		{
			bReversing = true;
			In.Reverse = FMath::Clamp(Axis(C->FrontBrake), 0.f, 1.f);
			In.FrontBrake = 0.f;
		}
		else
		{
			bReversing = false;
		}
		In.RearBrake = FMath::Clamp(Axis(C->RearBrake) * P->BrakeSensitivity, 0.f, 1.f);
		// Progressive steering curve gives fine control near centre on a stick; keyboard
		// input (exactly +-1) is ramped so tapping A/D doesn't snap the bars.
		auto Stick = [P](float Value)
		{
			const float Dead = FMath::Clamp(P->StickDeadZone, 0.f, 0.4f);
			return FMath::Sign(Value) * FMath::Clamp((FMath::Abs(Value)-Dead)/(1.f-Dead),0.f,1.f);
		};
		const float RawSteer = Stick(Axis(C->Steer));
		const float Curved = FMath::Sign(RawSteer) * FMath::Pow(FMath::Abs(RawSteer), P->bSteeringWheelMode ? 0.85f : 1.5f);
		SmoothedSteer = FMath::FInterpTo(SmoothedSteer, Curved, DeltaTime, P->bSteeringWheelMode ? 8.f : 5.f);
		In.Steer = SmoothedSteer;
		In.Balance = FMath::Clamp(Stick(Axis(C->Balance)) * P->WheelieSensitivity, -1.f, 1.f);
		In.Clutch = FMath::Clamp(Axis(C->Clutch), 0.f, 1.f);
		In.bWheelie = Button(C->Wheelie);
		if (WasInputKeyJustPressed(EKeys::F8)) MRPhone::OpenSettings();
		In.bStand = Button(C->Stand);

		In.bHop = Button(C->Hop);
		bPlayerListHeld = Button(C->PlayerList);

		const FVector2D Mouse = EIn->GetActionValue(C->Look).Get<FVector2D>();
		const FVector2D Pad = EIn->GetActionValue(C->LookPad).Get<FVector2D>();
		auto SelectStyle = [&](int Id)
		{
			if (!MRStunts::Available(Id,V->GetParams().Category,V->GetSimState().bAirborne))
			{
				StyleFeedback = FString(TEXT("Requires ")) + MRStunts::FitText(MRStunts::List[Id].Fit);
				FeedbackLeft = 2;
				return;
			}
			V->StuntId=Id;
		};
		int Held=0;
		for(int I=0;I<6;++I) if(Button(C->Quick[I])) Held=I+1;
		const FKey Digits[]={EKeys::One,EKeys::Two,EKeys::Three,EKeys::Four,EKeys::Five,EKeys::Six,EKeys::Seven,EKeys::Eight,EKeys::Nine,EKeys::Zero};
		const bool Alt=IsInputKeyDown(EKeys::LeftAlt);
		for(int I=0;I<10;++I) if(WasInputKeyJustPressed(Digits[I]) && (Alt || I>=6)){
			SelectStyle(1+I+(Alt?(IsInputKeyDown(EKeys::LeftControl)?20:10):0));
			bShortcut=true;
		}
		if(!Held) bShortcut=false;
		if(Held!=QuickHeld && !bShortcut)
		{
			QuickHeld=Held;
			// Number keys select a trick. The selection stays active after the key is
			// released so a short tap works just like a wheel click.
			if (Held > 0)
				SelectStyle(P->TrickSlots.IsValidIndex(Held-1) ? FMath::Clamp(P->TrickSlots[Held-1],1,30) : Held);
		}
		const bool WheelHeld=Button(C->StuntWheel);
		if(!WheelHeld) bWheelCommitted=false;
		if(WheelHeld && !bWheelClick && !bWheelCommitted)
		{
			if(!bWheelVisible) WheelCursor=FVector2D::ZeroVector;
			bWheelVisible=true;
			WheelCursor+=Mouse*.045;
			if(WheelCursor.Size()>1.) WheelCursor.Normalize();
			if(Pad.Size()>.35) WheelCursor=Pad;
			Sector=WheelCursor.Size()<.25 ? -1 : (FMath::RoundToInt(FMath::Atan2(WheelCursor.X,WheelCursor.Y)*6./PI)+12)%12;
		}
		else if(bWheelVisible)
		{
			bWheelCommitted=WheelHeld;
			bWheelClick=false;
			bWheelVisible=false;
			if(Sector==10) WheelPage=(WheelPage+1)%3;
			else if(Sector==11) { if(WheelPage==1) OnReplay(FInputActionValue()); else OnCamera(FInputActionValue()); }
			else SelectStyle(Sector<0 ? 0 : 1+WheelPage*10+Sector);
		}
		In.bOneHand=V->StuntId==1; In.bNoHand=V->StuntId==2; In.bKneeKnock=V->StuntId==3;
		FeedbackLeft-=DeltaTime;
		ComboLeft-=DeltaTime;
		if(ComboLeft<=0 || V->GetSimState().bCrashed) Combo=0;
		if(V->StuntId!=LastStyle) bStyleAwarded=false;
		if(V->StuntId!=LastStyle || FMath::Abs(V->GetSpeedMps())<2.f || bTrainerDirty || !GetRules().Records || !P->bFreestyle || V->GetSimState().bCrashed)
		{
			StyleTime=0;
			LastStyle=V->StuntId;
		}
		else if(LastStyle && !bStyleAwarded && StyleTime<.6f)
		{
			StyleTime+=DeltaTime;
			if(StyleTime>=.6f)
			{
				bStyleAwarded=true;
				const bool Variety=LastStyle!=PreviousStyle && Combo>0;
				Combo=Variety ? FMath::Min(5,Combo+1) : 1;
				ComboLeft=4.f;
				PreviousStyle=LastStyle;
				StyleScore=FMath::Min(1000000000,StyleScore+(MRStunts::List[LastStyle].Points+(Variety?20:0))*Combo);
				++StyleCount;
				GetProfile()->BestStyle=FMath::Max(StyleScore,P->BestStyle);
			}
		}
		if(!bWheelVisible && !bSelector) V->AddLookInput(FVector2D(Mouse.X * 0.25f, Mouse.Y * 0.25f) + FVector2D(Pad.X, Pad.Y) * 140.f * DeltaTime);
	}
	else
	{
		bWheelVisible=bWheelClick=bWheelCommitted=bShortcut=false;
		QuickHeld=LastStyle=0;
		StyleTime=0;
		V->StuntId=0;
		bPlayerListHeld = false;
		SmoothedSteer = 0.f;
	}
	In.AssistLevel = P->AssistLevel;
	if (bDuel && GetWorld()->GetTimeSeconds() < DuelSlowUntil) In.Throttle *= .35f; // hit by Frost
	V->SetRiderInput(In);
}

void AMRPlayerController::OnGearUp(const FInputActionValue&) { if (AMRRideVehicle* V = GetVehicle()) V->RequestGearChange(+1); }
void AMRPlayerController::OnGearDown(const FInputActionValue&) { if (AMRRideVehicle* V = GetVehicle()) V->RequestGearChange(-1); }
void AMRPlayerController::OnAssistUp(const FInputActionValue&) { if (UMRSaveGame* P = GetProfile()) P->AssistLevel = FMath::Min(3, P->AssistLevel + 1); }
void AMRPlayerController::OnAssistDown(const FInputActionValue&) { if (UMRSaveGame* P = GetProfile()) P->AssistLevel = FMath::Max(0, P->AssistLevel - 1); }
void AMRPlayerController::OnRespawn(const FInputActionValue&) { if (AMRRideVehicle* V = GetVehicle(); V && !HeroMatch && !bDuelFallen) V->RequestRespawn(); } // the server says when you are up again
void AMRPlayerController::OnReplay(const FInputActionValue&) { if (!IsMenuOpen() && !bMapOpen && !HasDriveGuns() && !HeroMatch) if (AMRRideVehicle* V = GetVehicle()) V->ToggleReplay(); }
void AMRPlayerController::OnOpenMenu(const FInputActionValue&) { if (!IsMenuOpen()) OpenMenu(EMRMenuScreen::Main); }
void AMRPlayerController::OnSelfDestruct(const FInputActionValue&) { if (!IsMenuOpen() && !bChatOpen) SelfDestruct(); }
void AMRPlayerController::SelfDestruct()
{
	AMRFighter* F = HeroMatch ? HeroMatch->GetPlayer() : nullptr;
	if (!F) { if (AMRRideVehicle* V = GetVehicle(); V && !HeroMatch) V->SelfDestruct(); return; }
	if (F->IsDown() || HeroMatch->Match.Over()) return;
	FMRStrike Bang;
	Bang.From = F->GetChest(); Bang.By = F; Bang.Side = F->GetSide(); Bang.bRound = true;
	Bang.Range = 900.f; Bang.Damage = 70.f; Bang.Force = 1500.f; Bang.Most = 20;
	AMRFighter::Strike(GetWorld(), Bang);
	if (AMREffects* Fx = AMREffects::Get(this)) Fx->Blast(Bang.From, 1.f);
	F->LastHitBy = nullptr;
	F->Fall(FVector(0, 0, 900), 3.f, Bang.From);
}
void AMRPlayerController::OnDismount(const FInputActionValue&)
{
	AMRRideVehicle* V = GetVehicle();
	if (!V || UseGarage()) return;
	const FString Problem = GetRules().Dismount ? V->FootProblem() : FString(TEXT("You stay on the bike in this mode"));
	if (!Problem.IsEmpty()) { LocalNotice(Problem); return; }
	V->ToggleOnFoot();
	const FKey Key = UMRInputConfig::Get()->GetKeyboardKey("Dismount");
	if (V->IsOnFoot()) LocalNotice(FString::Printf(TEXT("Shift to sprint, Space to jump, %s by your bike to ride"), *Key.GetDisplayName().ToString()));
}

void AMRPlayerController::MRMap(const FString& MapName)
{
	if (!FMRModManager::OpenCustomMap(MapName))
	{
		ClientMessage(TEXT("Custom maps are limited to mounted Mods/ maps in standalone or -AllowClientMods sessions."));
	}
}

void AMRPlayerController::OnCamera(const FInputActionValue&)
{
	if (AMRRideVehicle* V = GetVehicle())
	{
		V->CycleCameraMode();
		if (UMRSaveGame* P = GetProfile()) P->bFirstPerson = V->GetCameraMode() == EMRCameraMode::FirstPerson;
	}
}

// ---------------------------------------------------------------------------
// Key capture for rebinding
// ---------------------------------------------------------------------------

bool AMRPlayerController::InputKey(const FInputKeyParams& Params)
{
	if (bAwaitingKey && Params.Event == IE_Pressed && !Params.Key.IsMouseButton() && !Params.Key.IsAxis2D())
	{
		bAwaitingKey = false;
		if (Params.Key != EKeys::Escape && Params.Key != EKeys::Gamepad_Special_Right) FinishRebind(Params.Key);
		ApplyInputContexts();
		RebuildMenu();
		return true; // swallow the key so it doesn't also trigger an action
	}

	const FKey& K = Params.Key;
	if (Params.Event == IE_Pressed) bMenuPad = K.IsGamepadKey();
	if (IsFreeCamera())
	{
		if (Params.Event==IE_Pressed)
		{
			const auto* Keys=UMRInputConfig::Get();
			if (K==EKeys::Escape || K==EKeys::Gamepad_FaceButton_Right || K==Keys->GetKeyboardKey("Trainer") ||
				K==Keys->GetGamepadKey("Trainer")) { ExitFreeCamera(); return true; }
			if (K==EKeys::Enter || K==EKeys::Gamepad_FaceButton_Bottom)
			{
				FScreenshotRequest::RequestScreenshot(false);
				return true;
			}
		}
		return Super::InputKey(Params);
	}
	if (Params.Event==IE_Pressed && LocalKey(K)) return true;
	const bool bDown = Params.Event == IE_Pressed || Params.Event == IE_Repeat;
	const bool bCtrl = IsInputKeyDown(EKeys::LeftControl) || IsInputKeyDown(EKeys::RightControl);
	auto PasteLine = []() { FString S; FPlatformApplicationMisc::ClipboardPaste(S); int32 Nl; if (S.FindChar(TEXT('\n'), Nl)) S.LeftInline(Nl); S.ReplaceInline(TEXT("\r"), TEXT("")); return S; };
	UMRServerClient* SC = GetServer();
	if (HasDriveGuns() && !IsMenuOpen() && !bMapOpen && !bChatOpen && !bWheelVisible && !bPlayerListHeld && Params.Event == IE_Pressed &&
		(K == EKeys::MouseScrollUp || K == EKeys::MouseScrollDown))
	{
		StepDriveTool(K == EKeys::MouseScrollUp ? 1 : -1);
		return true;
	}
	// The captured mouse controls a virtual pointer. Commit the displayed sector once.
	if (bWheelVisible && !IsMenuOpen() && !bChatOpen && !bMapOpen && K==EKeys::LeftMouseButton && Params.Event==IE_Pressed)
	{
		bWheelClick=true;
		return true;
	}

	// Chat box open: every key goes to the text (riding keys are off while you type).
	if (bChatOpen)
	{
		if (bDown && !K.IsGamepadKey() && !K.IsMouseButton())
		{
			if (K == EKeys::Enter) { if (SC) SC->SendChat(ChatDraft); CloseChat(); }
			else if (K == EKeys::Escape) CloseChat();
			else if (K == EKeys::BackSpace) ChatDraft.LeftChopInline(1, EAllowShrinking::No);
			else if (K == EKeys::V && bCtrl) ChatDraft = (ChatDraft + PasteLine()).Left(200);
		}
		else if (bDown && (K == EKeys::Gamepad_FaceButton_Right || K == EKeys::Gamepad_Special_Right)) CloseChat();
		return true;
	}

	// A text box is selected in the menu: letters, space and Backspace type instead of moving the menu.
	if (IsEditingText())
	{
		const bool bNav = K == EKeys::Up || K == EKeys::Down || K == EKeys::Enter || K == EKeys::Escape || K.IsGamepadKey() || K.IsMouseButton();
		if (K == EKeys::Tab)
		{
			const int32 Way = IsInputKeyDown(EKeys::LeftShift) || IsInputKeyDown(EKeys::RightShift) ? -1 : +1;
			if (Params.Event == IE_Pressed) { if (TabNames.Num()) SelectTab(Tabs.FindRef(Screen) + Way); else MoveSelection(Way); }
			return true;
		}
		if (!bNav)
		{
			if (bDown)
			{
				FMRMenuItem& I = Items[Selected];
				if (K == EKeys::BackSpace) I.EditText->LeftChopInline(1, EAllowShrinking::No);
				else if (K == EKeys::V && bCtrl) *I.EditText = (*I.EditText + PasteLine().TrimStartAndEnd()).Left(I.MaxLen);
				else if (K == EKeys::Delete) I.EditText->Reset();
				EditedText();
			}
			return true;
		}
	}

	// Canvas menus are also clickable.  Keep the hit-test in the controller so
	// keyboard, pad and mouse all operate on the same menu model.
	if (IsMenuOpen() && !bAwaitingKey)
	{
		if (Screen != EMRMenuScreen::Phone)
		{
			if (K == EKeys::LeftMouseButton || K == EKeys::RightMouseButton || K == EKeys::MouseScrollUp || K == EKeys::MouseScrollDown)
			{
				if (MenuPointer(K, Params.Event)) return true;
			}
			else if (Params.Event == IE_Pressed && Items.IsValidIndex(Selected))
			{
				// Controller on a text box: A pastes the clipboard, because there is no keyboard to type with.
				if (K == EKeys::Gamepad_FaceButton_Bottom && Items[Selected].EditText)
				{
					*Items[Selected].EditText = PasteLine().TrimStartAndEnd().Left(Items[Selected].MaxLen);
					EditedText();
					return true;
				}
				if (K == EKeys::Gamepad_LeftShoulder && TabNames.Num()) { SelectTab(Tabs.FindRef(Screen) - 1); return true; }
				if (K == EKeys::Tab && TabNames.Num()) { SelectTab(Tabs.FindRef(Screen) + (IsInputKeyDown(EKeys::LeftShift) || IsInputKeyDown(EKeys::RightShift) ? -1 : 1)); return true; }
				if (!IsEditingText() || K.IsGamepadKey()) for (const FMRMenuHint& H : Hints)
				{
					if (!H.Run || (K != H.Key && K != H.Pad)) continue;
					const EMRMenuScreen Before = Screen;
					const TFunction<void()> Run = H.Run;
					Run();
					if (Screen == Before) RebuildMenu();
					return true;
				}
			}
		}
		else if (K == EKeys::MouseScrollUp || K == EKeys::MouseScrollDown)
		{
			if (Params.Event == IE_Pressed) MoveSelection(K == EKeys::MouseScrollUp ? -1 : 1);
			return true;
		}
		else if (K == EKeys::LeftMouseButton && Params.Event == IE_Pressed)
		{
			float MX = 0.f, MY = 0.f;
			if (GetMousePosition(MX, MY))
			{
				int32 VW = 1920, VH = 1080;
				GetViewportSize(VW, VH);
				const float Scale = FMath::Max(.01f, FMath::Min(VH / 1080.f,VW / 1100.f));
				const float X=(MX-VW*.5f)/Scale+MRHandset::Width*.5f;
				const float Y=(MY-VH*.5f)/Scale+MRHandset::Height*.5f-PhoneSlide();
				const int App=MRHandset::Hit(X,Y,PhoneHome(),Items.Num());
				if (Items.IsValidIndex(App) && Items[App].bEnabled)
				{
					Selected=App;
					OnMenuConfirm(FInputActionValue());
				}
				else if (X>120 && X<358 && Y>815 && Y<=MRHandset::Height+10) OnMenuBack(FInputActionValue());
			}
			return true;
		}
	}

	if (SC && SC->IsOnline() && !IsMenuOpen() && !bMapOpen && Params.Event == IE_Pressed)
	{
		if (K == EKeys::T || K == EKeys::Enter) { OpenChat(FString()); SkipChar = K == EKeys::T ? TEXT('t') : 0; return true; }
		if (K == EKeys::Slash) { OpenChat(TEXT("/")); SkipChar = TEXT('/'); return true; }
	}
	// Push-to-talk: hold V.
	if (SC && K == EKeys::V)
	{
		if (Params.Event == IE_Pressed) SC->SetPushToTalk(!IsMenuOpen());
		else if (Params.Event == IE_Released) SC->SetPushToTalk(false);
	}
	return Super::InputKey(Params);
}

// ---------------------------------------------------------------------------
// Menu system (rendered by AMRHUD on the canvas; works with pad or keyboard)
// ---------------------------------------------------------------------------

void AMRPlayerController::OpenMenu(EMRMenuScreen NewScreen)
{
	if ((NewScreen==EMRMenuScreen::Trainer || NewScreen==EMRMenuScreen::Codes ||
		NewScreen==EMRMenuScreen::Condition) && !CanPlaySolo()) return;
	if (IsNetworkScreen(NewScreen))
	{
		SetSoloDrive(false);
		if (HeroMatch && !HeroMatch->IsOnline()) SetHeroes(-1);
		ResetTrainer();
	}
	// These pages show your own rider and bike, so the match ends first.
	if (NewScreen==EMRMenuScreen::Garage || NewScreen==EMRMenuScreen::Rider || NewScreen==EMRMenuScreen::Customise ||
		NewScreen==EMRMenuScreen::Workshop || NewScreen==EMRMenuScreen::Designs) SetHeroes(-1);
	Typed.Reset(); ShortcutDue=0; PendingShortcut=NAME_None;
	if (NewScreen == EMRMenuScreen::None) { CloseMenu(); return; }
	if(Screen==EMRMenuScreen::Phone && NewScreen!=Screen && GetVehicle()) GetVehicle()->EndHandsetView();
	if (Screen != EMRMenuScreen::None && Screen != NewScreen) { Kept.Add(Screen, Selected); ScreenStack.Push(Screen); }
	const bool bReturning = bMenuReturning;
	bMenuReturning = false;
	if (NewScreen == EMRMenuScreen::Garage && GetProfile() && !bReturning) { GarageVehicle = GetProfile()->VehicleId; GarageQuery.Reset(); }
	if (NewScreen == EMRMenuScreen::Rider && !bRiderOpen) if (const UMRSaveGame* P = GetProfile())
	{
		bRiderOpen = true;
		RiderBefore = P->RiderLook; JacketBefore = P->JacketColor; HelmetBefore = P->HelmetColor;
	}
	if (NewScreen == EMRMenuScreen::Map && !bReturning)
	{
		// The whole county, as on the paper map. Zoom and pan from there.
		HubCentre = FVector2D(-420000, 60000);
		HubCmPerPixel = 0.f; // the page fits it when it is first drawn
		ServicePick = -1;
		FMRMapData::Get();
		FMRRouteGraph::Get();
	}
	if (NewScreen == EMRMenuScreen::More && !bReturning) WorldPick = -1;
	RebindError.Reset(); ResetArmed = 0; Armed.Reset();
	bPointerHeld = false;
	Screen = NewScreen;
	if (Screen==EMRMenuScreen::Phone)
	{
		PhoneOpened=FPlatformTime::Seconds();
		PhoneClosed=-1;
		if (ScreenStack.Num()==0) {PhonePage=MRHandset::EPage::Home; LastApp=0;}
	}
	if (Screen==EMRMenuScreen::Phone && GetVehicle()) GetVehicle()->BeginHandsetView();
	Selected = bReturning ? Kept.FindRef(Screen) : Screen == EMRMenuScreen::Garage ? 3 : 0;
	RebuildMenu();
	ApplyInputContexts();
	bShowMouseCursor = true;
	FInputModeGameAndUI MenuInput;
	MenuInput.SetHideCursorDuringCapture(false);
	MenuInput.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
	SetInputMode(MenuInput);
	if (AMRRideVehicle* V = GetVehicle())
	{
		if (Screen != EMRMenuScreen::Phone)
		{
			// Where the camera stands: the home view, garage side view, rider close-up, from behind, or the other side.
			int32 Style = 0;
			if (Screen == EMRMenuScreen::Garage || Screen == EMRMenuScreen::Customise || Screen == EMRMenuScreen::Workshop || Screen == EMRMenuScreen::Designs || Screen == EMRMenuScreen::Settings) Style = 1;
			else if (Screen == EMRMenuScreen::Rider || Screen == EMRMenuScreen::GunBench) Style = 2;
			else if (IsNetworkScreen(Screen)) Style = 3;
			else if (Screen != EMRMenuScreen::Main) Style = 4;
			V->SetPreview(Style);
			if (V->GetCameraMode() != EMRCameraMode::GaragePreview) V->SetCameraMode(EMRCameraMode::GaragePreview);
		}
		else if (V->GetCameraMode() == EMRCameraMode::GaragePreview) ApplyProfileToVehicle();
	}
}

void AMRPlayerController::CloseMenu()
{
	// A failed handshake closed the transport. Dismiss its error on returning to play.
	LeaveRider(false);
	if (auto* Relay=GetServer(); Relay && Relay->GetState()==EMRServerState::Failed) Relay->Disconnect();
	const bool LeavingPhone=Screen==EMRMenuScreen::Phone;
	if (LeavingPhone) { PhoneClosed=FPlatformTime::Seconds(); MRPhone::HideBrowser(); }
	CodeDraft.Reset();
	Screen = EMRMenuScreen::None;
	ScreenStack.Reset();
	Items.Reset();
	bAwaitingKey = false;
	SaveProfile();
	ApplyInputContexts();
	bShowMouseCursor = false;
	SetInputMode(FInputModeGameOnly());
	ApplyProfileToVehicle();
	if(LeavingPhone && GetVehicle()) GetVehicle()->EndHandsetView();
}

void AMRPlayerController::ShowPhoneHome()
{
	if (PhonePage==MRHandset::EPage::Web) MRPhone::HideBrowser();
	PhonePage=MRHandset::EPage::Home;
	Selected=LastApp;
	RebuildMenu();
}

void AMRPlayerController::OnMenuBack(const FInputActionValue&)
{
	if (!IsMenuOpen()) return;
	if (bAwaitingKey) return; // handled in InputKey
	if (Screen==EMRMenuScreen::Phone && !PhoneHome()) { ShowPhoneHome(); return; }
	if(Screen==EMRMenuScreen::Garage && !GarageQuery.IsEmpty())
	{
		GarageQuery.Reset();
		Selected=0;
		RebuildMenu();
		return;
	}
	if (Screen == EMRMenuScreen::Rider) LeaveRider(false); // Save has already closed the editor
	LocalFormError = FText::GetEmpty();
	if (ScreenStack.Num() > 0)
	{
		bMenuReturning = true;
		const EMRMenuScreen Prev = ScreenStack.Pop();
		Screen = EMRMenuScreen::None; // so OpenMenu doesn't push again
		OpenMenu(Prev);
	}
	else
	{
		CloseMenu();
	}
}

void AMRPlayerController::MoveSelection(int32 Dir)
{
	if (Items.Num() == 0) return;
	if (PhoneHome()) Dir*=MRHandset::Columns;
	for (int32 Tries = 0; Tries < Items.Num(); ++Tries)
	{
		Selected = (Selected + Dir + Items.Num()) % Items.Num();
		if (Items[Selected].bEnabled) return;
	}
	NoteScroll = FMath::Max(0.f, NoteScroll + Dir * 80.f); // a page of text only: scroll it (the HUD stops it at the end)
}

void AMRPlayerController::OnMenuUp(const FInputActionValue&) { if (IsMenuOpen() && !bAwaitingKey) MoveSelection(-1); }
void AMRPlayerController::OnMenuDown(const FInputActionValue&) { if (IsMenuOpen() && !bAwaitingKey) MoveSelection(+1); }

void AMRPlayerController::OnMenuLeft(const FInputActionValue&)
{
	if (!IsMenuOpen() || bAwaitingKey || !Items.IsValidIndex(Selected)) return;
	if (PhoneHome()) { Selected=(Selected&~3)|((Selected+3)&3); return; }
	if (Items[Selected].OnAdjust) { Items[Selected].OnAdjust(-1); RebuildMenu(); }
}

void AMRPlayerController::OnMenuRight(const FInputActionValue&)
{
	if (!IsMenuOpen() || bAwaitingKey || !Items.IsValidIndex(Selected)) return;
	if (PhoneHome()) { Selected=(Selected&~3)|((Selected+1)&3); return; }
	if (Items[Selected].OnAdjust) { Items[Selected].OnAdjust(+1); RebuildMenu(); }
}

void AMRPlayerController::OnMenuConfirm(const FInputActionValue&)
{
	if (!IsMenuOpen() || bAwaitingKey || !Items.IsValidIndex(Selected)) return;
	const EMRMenuScreen Before = Screen;
	auto Action=Items[Selected].OnConfirm; if (Action) Action();
	else if (Items[Selected].OnAdjust) Items[Selected].OnAdjust(+1);
	if (IsMenuOpen() && Screen == Before) RebuildMenu();
}

void AMRPlayerController::ApplyCustomisation(bool bRespawnVehicle)
{
	UMRSaveGame* P = GetProfile();
	if (!P) return;
	P->PaintPerVehicle.Add(P->VehicleId, P->PaintColor);
	if (AMRRideVehicle* V = GetVehicle()) V->PreviewBikeColours(P->FrameColor, P->RimColor, P->PlasticColor);
	SaveProfile();
	if (bRespawnVehicle)
	{
		ServerChangeVehicle(P->VehicleId, P->PaintColor, P->JacketColor, P->HelmetColor);
	}
}

void AMRPlayerController::ServerChangeVehicle_Implementation(FName VehicleId, FLinearColor Paint, FLinearColor Jacket, FLinearColor Helmet)
{
	if (AMRGameMode* GM = GetWorld()->GetAuthGameMode<AMRGameMode>())
	{
		GM->ChangeVehicle(this, VehicleId, Paint, Jacket, Helmet);
	}
}

void AMRPlayerController::ServerSetRiderLook_Implementation(FMRRiderLook Look, FLinearColor Jacket, FLinearColor Helmet)
{
	Look.Sanitise();
	if (AMRPlayerState* PS = GetPlayerState<AMRPlayerState>())
	{
		PS->RiderLook = Look;
		PS->JacketColor = Jacket;
		PS->HelmetColor = Helmet;
	}
	if (AMRRideVehicle* V = GetVehicle())
	{
		V->PreviewColours(V->GetPaintColor(), Jacket, Helmet);
		V->SetRiderLook(Look); // both replicate to everyone; no respawn needed
	}
}

void AMRPlayerController::ServerStartCompetition_Implementation(EMRCompetition Type, float Seconds)
{
	// Only the host (the local controller on a listen server) may start competitions.
	if (!IsLocalController()) return;
	if (AMRGameMode* GM = GetWorld()->GetAuthGameMode<AMRGameMode>())
	{
		GM->StartCompetition(Type, FMath::Clamp(Seconds, 30.f, 1800.f));
	}
}

void AMRPlayerController::ServerSetEnvironment_Implementation(int32 Weather, float Hours)
{
	if (!IsLocalController()) return; // host only
	if (AMRWorldEnvironment* Env = AMRWorldEnvironment::Get(this))
	{
		if (Weather >= 0) Env->SetWeather(static_cast<EMRWeather>(FMath::Clamp(Weather, 0, 6)), true);
		if (Hours >= 0.f) Env->SetTimeOfDay(Hours);
	}
}

// ---------------------------------------------------------------------------
// Console commands
// ---------------------------------------------------------------------------

void AMRPlayerController::MRHost() { if (UMRGameInstance* GI = GetMRGameInstance()) GI->HostSession(); }
void AMRPlayerController::MRJoin(const FString& Address, const FString& Password) { if (UMRGameInstance* GI = GetMRGameInstance()) GI->JoinByAddress(Address, Password); }
void AMRPlayerController::MRLeave() { if (UMRGameInstance* GI = GetMRGameInstance()) GI->LeaveSession(); }

void AMRPlayerController::MRVehicle(const FString& VehicleId)
{
	UMRSaveGame* P = GetProfile();
	if (!P || !UMRVehicleLibrary::IsValidVehicle(FName(*VehicleId)))
	{
		ClientMessage(TEXT("Unknown vehicle. Use MRListVehicles."));
		return;
	}
	P->VehicleId = FName(*VehicleId);
	ApplyCustomisation(true);
}

void AMRPlayerController::MRListVehicles()
{
	for (const FMRVehicleInfo& I : UMRVehicleLibrary::GetAllVehicles())
	{
		ClientMessage(FString::Printf(TEXT("%s  -  %s (%s)"), *I.Id.ToString(), *I.DisplayName.ToString(), *I.Category.ToString()));
	}
}

void AMRPlayerController::MRName(const FString& Name) { if (UMRSaveGame* P = GetProfile()) { P->PlayerName = Name.Left(24); SetName(P->PlayerName); SaveProfile(); } }
void AMRPlayerController::MRPassword(const FString& Password) { if (UMRSaveGame* P = GetProfile()) { P->HostPassword = Password; SaveProfile(); } }
void AMRPlayerController::MRFriend(const FString& Name) { if (UMRSaveGame* P = GetProfile()) { if (P->FriendsList.Remove(Name) == 0) P->FriendsList.Add(Name); SaveProfile(); } }
void AMRPlayerController::MRPlayit(const FString& PublicAddress) { if (UMRSaveGame* P = GetProfile()) { P->PlayitPublicAddress = PublicAddress; SaveProfile(); } }
void AMRPlayerController::MRPort(int32 Port) { if (UMRSaveGame* P = GetProfile()) { P->HostPort = FMath::Clamp(Port, 1024, 65535); SaveProfile(); } }
void AMRPlayerController::MRMaxPlayers(int32 Count) { if (UMRSaveGame* P = GetProfile()) { P->HostMaxPlayers = FMath::Clamp(Count, 2, GetDefault<UMRNetworkSettings>()->MaxPlayersCeiling); SaveProfile(); } }
void AMRPlayerController::MRGraphics(int32 Preset) { if (UMRGameInstance* GI = GetMRGameInstance()) { GI->ApplyGraphicsPreset(Preset); GI->SaveProfile(); } }

void AMRPlayerController::MRAssist(const FString& Mode)
{
	UMRSaveGame* P = GetProfile();
	if (!P) return;
	P->WheelieAssist = Mode.StartsWith(TEXT("r")) ? 2 : (Mode.StartsWith(TEXT("b")) ? 1 : 0);
	ApplyProfileToVehicle();
	SaveProfile();
}

void AMRPlayerController::MRWeather(int32 Weather) { ServerSetEnvironment(Weather, -1.f); }
void AMRPlayerController::MRTime(float Hours) { ServerSetEnvironment(-1, Hours); }

void AMRPlayerController::MRBind(const FString& Action, const FString& Key)
{
	UMRSaveGame* P = GetProfile();
	const FKey K(*Key);
	if (!P || !K.IsValid()) { ClientMessage(TEXT("Usage: MRBind <Action> <KeyName>, e.g. MRBind Wheelie Gamepad_LeftThumbstick")); return; }
	FMRKeyBinding* B = P->KeyBindings.FindByPredicate([&](const FMRKeyBinding& E) { return E.Action == FName(*Action); });
	if (!B) { B = &P->KeyBindings.AddDefaulted_GetRef(); B->Action = FName(*Action); }
	(K.IsGamepadKey() ? B->Gamepad : B->Keyboard) = K;
	UMRInputConfig::Get()->Rebuild(P->KeyBindings, P->bInvertLookY);
	ApplyInputContexts();
	SaveProfile();
}

void AMRPlayerController::MRCompetition(const FString& Type, float Seconds)
{
	ServerStartCompetition(Type.StartsWith(TEXT("t")) ? EMRCompetition::TrickScore : EMRCompetition::LongestWheelie, Seconds > 0.f ? Seconds : 120.f);
}

#undef LOCTEXT_NAMESPACE
