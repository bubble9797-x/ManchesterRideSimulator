// Your garage: taking bikes out, the menu page, and its check. The building is World/MRGarage.
#include "Core/MRPlayerController.h"

#include "Core/MRSaveGame.h"
#include "Input/MRInputConfig.h"
#include "Vehicles/MRRideVehicle.h"
#include "Vehicles/MRVehicleLibrary.h"
#include "World/MRGarage.h"
#include "World/MRGeoWorld.h"

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Misc/App.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

namespace MRMyGarage
{
	/** A bay bike counts when it is closer than your own. */
	int32 Reach(const AMRRideVehicle* V, const AMRGarage* G)
	{
		if (!V || !G || !V->IsOnFoot()) return INDEX_NONE;
		const int32 Bay = G->BayNear(V->GetActorLocation(), 230.f);
		if (Bay == INDEX_NONE) return Bay;
		const double Own = V->HasParkedBike() ? FVector::Dist(V->GetActorLocation(), V->GetParkedLocation()) : 1e9;
		return FVector::Dist2D(V->GetActorLocation(), G->BayPose(Bay).GetLocation()) < Own ? Bay : INDEX_NONE;
	}
}

FString AMRPlayerController::GarageOffer() const
{
	const AMRRideVehicle* V = GetVehicle();
	const AMRGarage* G = AMRGarage::Find(this);
	if (!V || !G || !GetRules().Dismount || !V->IsOnFoot() || !G->Inside(V->GetActorLocation())) return FString();
	if (const int32 Bay = MRMyGarage::Reach(V, G); Bay != INDEX_NONE)
	{
		FMRVehicleInfo Info;
		UMRVehicleLibrary::GetVehicleInfo(G->ShownId(Bay), Info);
		return TEXT("Ride the ") + Info.DisplayName.ToString();
	}
	return G->AtBench(V->GetActorLocation()) ? FString(TEXT("Work on your bike")) : FString();
}

bool AMRPlayerController::UseGarage()
{
	AMRRideVehicle* V = GetVehicle();
	const AMRGarage* G = AMRGarage::Find(this);
	if (GarageOffer().IsEmpty()) return false;
	if (const int32 Bay = MRMyGarage::Reach(V, G); Bay != INDEX_NONE) TakeFromBay(Bay);
	else OpenMenu(EMRMenuScreen::Workshop);
	return true;
}

void AMRPlayerController::TakeFromBay(int32 Bay)
{
	const AMRGarage* G = AMRGarage::Find(this);
	UMRSaveGame* P = GetProfile();
	if (!G || !P || !G->Shown(Bay)) return;
	const FName Id = G->ShownId(Bay);
	const bool bKept = AMRGarage::Keep(P, P->VehicleId); // the one you came on goes to its own bay, or a free one
	P->PaintPerVehicle.Add(P->VehicleId, P->PaintColor);
	const FLinearColor Colour = AMRGarage::PaintFor(P, Id);
	P->VehicleId = Id;
	P->PaintColor = P->FrameColor = Colour;
	ApplyCustomisation(true);
	if (AMRRideVehicle* V = GetVehicle()) V->PlaceAt(G->BayPose(Bay));
	if (!bKept) LocalNotice(TEXT("Every bay is taken, so the last one was not kept"));
}

void AMRPlayerController::BuildMyGarage()
{
	UMRSaveGame* P = GetProfile();
	if (!P) return;
	AMRGarage::Stock(P);
	auto Add = [this](const FString& Icon, const FString& Label, const FString& Value, TFunction<void()> Confirm) -> FMRMenuItem&
	{
		FMRMenuItem& I = Items.AddDefaulted_GetRef();
		I.Icon = Icon; I.Label = FText::FromString(Label); I.Value = FText::FromString(Value); I.OnConfirm = MoveTemp(Confirm);
		return I;
	};
	Title = FText::FromString(TEXT("My garage"));
	int32 Taken = 0;
	for (const FName Id : P->GarageBays) Taken += !Id.IsNone();
	StatusText = FString::Printf(TEXT("%d of %d bays  /  Faraday Street"), Taken, AMRGarage::Bays);
	Add(TEXT("pin"), TEXT("Take me there"), FString(), [this]() { SetWaypoint(AMRGarage::Entrance()); CloseMenu(); LocalNotice(TEXT("Follow the route to your garage. The door opens as you ride up")); })
		.Help = TEXT("Sets a route to the door. It opens by itself.");
	const FName Current = P->VehicleId;
	FMRVehicleInfo Info;
	UMRVehicleLibrary::GetVehicleInfo(Current, Info);
	if (!P->GarageBays.Contains(Current))
		Add(TEXT("check"), TEXT("Keep the one I'm on"), Info.DisplayName.ToString(), [this, P, Current]()
		{
			if (AMRGarage::Keep(P, Current)) SaveProfile(); else LocalNotice(TEXT("Every bay is taken. Clear one first"));
			RebuildMenu();
		}).Help = TEXT("Gives it a bay of its own.");
	bool bFirst = true;
	for (int32 Bay = 0; Bay < P->GarageBays.Num(); ++Bay)
	{
		const FName Id = P->GarageBays[Bay];
		if (Id.IsNone()) continue;
		UMRVehicleLibrary::GetVehicleInfo(Id, Info);
		FMRMenuItem& Row = Add(FString(), Info.DisplayName.ToString(), AMRGarage::BayName(Bay), [this, P, Bay]() { P->GarageBays[Bay] = FName(); SaveProfile(); RebuildMenu(); });
		Row.Help = Id == Current ? TEXT("You are riding this one. Select to clear its bay.") : TEXT("Select to clear this bay. The vehicle stays free in the Garage list.");
		Row.bRule = bFirst;
		bFirst = false;
	}
}

#if WITH_EDITOR && SINGLE_PLAYER_OFFLINE
// -MRGarageCheck: fills the bays, takes a bike from the top floor and rides it down both ramps and out of the door.
void AMRPlayerController::CheckGarage()
{
	AMRRideVehicle* V = GetVehicle();
	AMRGarage* G = AMRGarage::Find(this);
	UMRSaveGame* P = GetProfile();
	const int32 Phase = CheckPhase++;
	auto Check = [](bool bPassed, const TCHAR* Test)
	{
		if (bPassed) { UE_LOG(LogTemp, Display, TEXT("GarageCheck PASS %s"), Test); }
		else { UE_LOG(LogTemp, Error, TEXT("GarageCheck FAIL %s"), Test); }
	};
	static const bool bPictures = FParse::Param(FCommandLine::Get(), TEXT("MRGarageShots"));
	static ACameraActor* Eye = nullptr;
	// Pictures from fixed places: local X, Y, height, then where to look.
	struct FView { const TCHAR* Name; FVector From, To; };
	static const FView Views[] = {
		{ TEXT("garage-street"), { 3100, -1500, 260 }, { 900, 0, 560 } }, { TEXT("garage-door"), { 2300, -300, 175 }, { 1300, -250, 260 } },
		{ TEXT("garage-ground"), { 1180, -420, 190 }, { -700, -150, 120 } }, { TEXT("garage-bench"), { 620, 160, 180 }, { 1050, 800, 130 } },
		{ TEXT("garage-ramp"), { -1180, 250, 190 }, { 500, 640, 230 } }, { TEXT("garage-floor1"), { 1150, 250, 580 }, { -800, -500, 470 } },
		{ TEXT("garage-floor2"), { -1180, 380, 960 }, { 700, -450, 860 } }, { TEXT("garage-bays"), { -100, -250, 930 }, { -250, -800, 830 } } };
	if (Phase == 0) { V->TeleportRider(AMRGarage::Entrance(), -60.f); return; }
	if (Phase == 2) { if (AMRGeoWorld* Geo = AMRGeoWorld::Find(this)) Geo->SettleStreaming(120); return; }
	if (Phase == 40) { Check(G && G->IsBuilt(), TEXT("the garage stands on its plot")); if (!G || !P) { ConsoleCommand(TEXT("quit")); return; } }
	if (Phase < 170 || !G) return;
	const FTransform Frame = G->GetActorTransform();
	if (Phase == 170)
	{
		Check(P->bGarageStocked && P->GarageBays.Num() == AMRGarage::Bays, TEXT("a new profile gets its first bikes"));
		UE_LOG(LogTemp, Display, TEXT("Garage check: %d bikes standing, door %.2f"), G->ShownCount(), G->DoorOpen());
		Check(G->ShownCount() >= 12, TEXT("the bikes are really there"));
		Check(G->DoorOpen() > .95f, TEXT("the door opens for you"));
		int32 Clear = 0;
		for (int32 F = 0; F < AMRGarage::Floors; ++F) // each floor is solid where people walk, open over the ramp
		{
			FHitResult Hit;
			FCollisionQueryParams Query(SCENE_QUERY_STAT(MRGarageCheck), false, V);
			const FVector Above = Frame.TransformPosition(FVector(0, -100, F * AMRGarage::Storey + 200.f));
			Clear += GetWorld()->LineTraceSingleByChannel(Hit, Above, Above - FVector(0, 0, 400), ECC_Visibility, Query) && FMath::Abs(Hit.Distance - 200.f) < 3.f;
		}
		Check(Clear == AMRGarage::Floors, TEXT("three solid floors"));
	}
	if (bPictures)
	{
		const int32 I = (Phase - 175) / 24, Step = (Phase - 175) % 24;
		if (Phase < 175) return;
		if (I >= int32(UE_ARRAY_COUNT(Views))) { UE_LOG(LogTemp, Display, TEXT("GarageCheck finished")); ConsoleCommand(TEXT("quit")); return; }
		if (!Eye) { Eye = GetWorld()->SpawnActor<ACameraActor>(); Eye->GetCameraComponent()->SetFieldOfView(82.f); Eye->GetCameraComponent()->bConstrainAspectRatio = false; }
		if (Step == 0)
		{
			const FVector From = Frame.TransformPosition(Views[I].From);
			Eye->SetActorLocationAndRotation(From, (Frame.TransformPosition(Views[I].To) - From).Rotation());
			SetViewTarget(Eye);
		}
		if (Step == 20) FScreenshotRequest::RequestScreenshot(FPaths::Combine(FPaths::ProjectSavedDir(), FString(Views[I].Name) + TEXT(".png")), false, false);
		return;
	}
	static FName Before, Taken;
	static int32 Leg = 0, Lost = 0;
	static float Lowest = 0.f, Clock = 0.f;
	constexpr float H = AMRGarage::Storey;
	if (Phase == 172)
	{
		// Up the stairs on foot first: from the bottom step to the first floor.
		V->PlaceAt(FTransform(FRotator(0, 0, 0), FVector(-300, 0, 0)) * Frame);
		V->ToggleOnFoot();
		Check(V->IsOnFoot(), TEXT("get off inside"));
		V->SetActorLocationAndRotation(Frame.TransformPosition(FVector(40, 525, 90)), Frame.Rotator(), false, nullptr, ETeleportType::TeleportPhysics);
		bAutopilot = true;
		return;
	}
	if (Phase > 172 && Phase < 330)
	{
		MRSim::FRiderInput In;
		In.Throttle = Frame.InverseTransformPosition(V->GetActorLocation()).X < 800.f ? 1.f : 0.f;
		V->SetRiderInput(In);
		return;
	}
	if (Phase == 330)
	{
		const FVector At = Frame.InverseTransformPosition(V->GetActorLocation());
		UE_LOG(LogTemp, Display, TEXT("Garage check: on foot at %.0f %.0f %.0f"), At.X, At.Y, At.Z);
		Check(At.Z > H - 20.f && At.X > 650.f, TEXT("walk up the stairs"));
		// Beside a bike on the top floor.
		int32 Bay = 2 * AMRGarage::PerFloor;
		while (Bay < AMRGarage::Bays && !G->Shown(Bay)) ++Bay;
		if (!G->Shown(Bay)) { Check(false, TEXT("a bike on the top floor")); ConsoleCommand(TEXT("quit")); return; }
		Before = P->VehicleId; Taken = G->ShownId(Bay);
		V->SetActorLocation(G->BayPose(Bay).TransformPosition(FVector(60, 90, 95)), false, nullptr, ETeleportType::TeleportPhysics);
		V->SetRiderInput(MRSim::FRiderInput());
		Check(!GarageOffer().IsEmpty(), TEXT("standing by a bike offers it"));
		OnDismount(FInputActionValue());
		return;
	}
	if (Phase == 350)
	{
		const FVector At = Frame.InverseTransformPosition(V->GetActorLocation());
		Check(P->VehicleId == Taken && V->GetVehicleId() == Taken && !V->IsOnFoot() && At.Z > 2 * H, TEXT("you are on that bike, on the top floor"));
		Check(P->GarageBays.Contains(Before), TEXT("your old bike has a bay"));
		return;
	}
	if (Phase == 400) Check(!G->GetWorld()->bIsTearingDown && [&]() { for (int32 I = 0; I < AMRGarage::Bays; ++I) if (G->ShownId(I) == Before) return true; return false; }(), TEXT("and is standing in it"));
	if (Phase < 400) return;
	// Down two ramps and out into the road.
	static TArray<FVector> Way;
	if (Way.IsEmpty())
	{
		for (int32 F = 2; F > 0; --F)
		{
			const float Z = F * H;
			for (const FVector2D& Q : { FVector2D(400, -330), FVector2D(840, -230), FVector2D(1060, 130), FVector2D(1040, 540), FVector2D(840, 730), FVector2D(600, 740) }) Way.Add(FVector(Q, Z));
			for (const FVector2D& Q : { FVector2D(0, 740), FVector2D(-780, 740), FVector2D(-1000, 640), FVector2D(-1120, 330), FVector2D(-1040, -100), FVector2D(-760, -330), FVector2D(-300, -340) }) Way.Add(FVector(Q, Z - H));
		}
		for (const FVector2D& Q : { FVector2D(600, -300), FVector2D(1350, -300), FVector2D(1850, -300) }) Way.Add(FVector(Q, 0));
		V->PlaceAt(FTransform(FRotator(0, 0, 0), FVector(-250, -340, 2 * H)) * Frame);
		Clock = 0.f;
	}
	Clock += GetWorld()->GetDeltaSeconds();
	const FVector At = Frame.InverseTransformPosition(V->GetActorLocation());
	Lowest = FMath::Min(Lowest, float(At.Z));
	while (Leg < Way.Num() && FVector2D::Distance(FVector2D(At), FVector2D(Way[Leg])) < 130.) ++Leg;
	if (V->GetSimState().bCrashed) ++Lost;
	if (Leg >= Way.Num() || Clock > 110.f || Lost)
	{
		UE_LOG(LogTemp, Display, TEXT("Garage check: reached %d of %d points in %.0f s, at %.0f %.0f %.0f, crashed %d"), Leg, Way.Num(), Clock, At.X, At.Y, At.Z, Lost);
		Check(Leg >= Way.Num() && !Lost, TEXT("ride down both ramps and out of the door"));
		Check(Lowest > -150.f, TEXT("never through a floor"));
		bAutopilot = false;
		UE_LOG(LogTemp, Display, TEXT("GarageCheck finished"));
		ConsoleCommand(TEXT("quit"));
		return;
	}
	const FVector To = Frame.TransformPosition(Way[Leg]) - V->GetActorLocation();
	const float Off = FMath::FindDeltaAngleDegrees(V->GetActorRotation().Yaw, float(To.Rotation().Yaw)), Pace = V->GetSpeedMps();
	MRSim::FRiderInput In;
	In.Steer = FMath::Clamp(Off / 22.f, -1.f, 1.f);
	const float Goal = FMath::Abs(Off) > 25.f ? 1.8f : 2.8f;
	In.Throttle = Pace < Goal ? .45f : 0.f;
	In.FrontBrake = Pace > Goal + .5f ? .25f : 0.f;
	V->SetRiderInput(In);
}
#endif
