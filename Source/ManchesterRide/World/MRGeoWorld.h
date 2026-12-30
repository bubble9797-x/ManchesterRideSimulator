#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "MRGeoWorld.generated.h"

class UProceduralMeshComponent;
class UPhysicalMaterial;
class UMaterialInterface;

/**
 * Real ground heights for the whole county (Content/GeoData/terrain.bin, written by
 * Tools/geo_pipeline/fetch_terrain.mjs): a 16 m grid of int16 decimetres. Immutable once
 * loaded, so worker threads share it freely.
 */
struct FMRTerrain
{
	int32 MinX = 0, MinY = 0, SpacingCm = 1600, NX = 0, NY = 0;
	float BaseHeightM = 0.f; // metres above sea level at Unreal Z = 0
	TArray<int16> Heights;
	/** Ground raised under bridge approaches (earthworks.bin, Tools/geo_pipeline/raise_bridges.mjs): cm to add at lattice points, in blocks of 32 x 32. */
	TMap<FIntPoint, TArray<int16>> Earthworks;

	bool Load(const FString& Path);
	bool LoadEarthworks(const FString& Path);
	/** Ground mesh corner I, J of the 8 m lattice (cm). */
	float LatticeZ(int32 I, int32 J) const;
	/** Bilinear sample of the raw grid (cm). Clamped at the grid edge. */
	float SampleRaw(double X, double Y) const;
	/** Height of the GROUND MESH (cm): the triangulated 8 m lattice that the game actually builds and collides with. */
	float GroundZ(double X, double Y) const;

	static constexpr double LatticeCm = 800.0;
};

/**
 * Surface of a way that carries its own height (a bridge, its approach or an underpass) at a point whose
 * ground is Ground, where the ground under the way's middle is Centre. Lying on the ground it follows the
 * ground; from 40 cm clear of it, it is level across. Roads, traffic and trams all use this.
 */
inline float MRDeckSurface(float Deck, float Centre, float Ground)
{
	return Deck + (Ground - Centre) * (1.f - FMath::Clamp(FMath::Abs(Deck - Centre) / 40.f, 0.f, 1.f));
}



/**
 * Streams real Greater Manchester geometry produced by Tools/geo_pipeline
 * (Content/GeoData/cell_X_Y.json) around the local viewer and builds it as
 * procedural meshes: road ribbons (by class and surface), extruded building
 * footprints at their tagged/estimated heights, parks, water and ground.
 *
 * Each machine streams around its OWN view: the server never needs geometry for
 * remote riders because movement is owner-simulated (see ARCHITECTURE.md), so a
 * listen host's CPU/RAM cost does not grow with how spread out players are.
 *
 * This is the Milestone 4 bridge between the data pipeline and World Partition:
 * the same cell files will be baked into World Partition cells + HLODs by an
 * editor importer (TODO.md). Until then this gives a playable, accurate layout.
 */
UCLASS()
class MANCHESTERRIDE_API AMRGeoWorld : public AActor
{
	GENERATED_BODY()

public:
	AMRGeoWorld();

	static bool HasGeoData();
	static FString GeoDataDir();

	/** County terrain, loaded on first use (game thread). Null if terrain.bin is missing (flat world). */
	static TSharedPtr<const FMRTerrain> GetTerrain();
	/** Height of the solid ground mesh at X/Y (cm). False when there is no terrain data. */
	static bool GetGroundHeight(double X, double Y, float& OutZ);
	/** True once the cell containing Location has its meshes and collision built. */
	float AppliedRoadWetness() const;
	FIntPoint ActiveCityCounts() const;
	int32 VisibleTramSections() const;
	/** Running totals since the city pool started (see FMRCityPool::FStats). */
	struct FCityStats { int32 StopsAtRed = 0, RedLightsRun = 0, PassedOnGreen = 0, Crossed = 0, UnsafeCrossings = 0, MaxQueue = 0, BoxWaits = 0, SteppedAside = 0, Waiting = 0, Watching = 0; double WalkCm = 0, WalkSeconds = 0; };
	FCityStats GetCityStats() const;
#if WITH_EDITOR
	struct FCityCar { FVector Pos, Forward; float Speed = 0; bool bMotorway = false, bBus = false, bWrongWay = false; int32 Lane = 0; };
	TArray<FCityCar> GetCityCars() const; // for the checks; slip roads do not count as motorway
#endif
	int32 LitSignals() const { return LitHeads; }
	/** Steaming covers in the loaded cells. */
	int32 LoadedBoxJunctions() const { int32 N=0; for(const auto& C:Loaded) N+=C.Value.BoxJunctions; return N; }
	int32 LoadedVents() const { int32 N=0; for(const auto& C:Loaded) N+=C.Value.Vents.Num(); return N; }
	/** Signs with lettering in the loaded cells, and how many are lettered now (near and facing the rider). */
	int32 LoadedSigns() const { int32 N = 0; for (const auto& C : Loaded) N += C.Value.SignTexts.Num(); return N; }
	int32 ReadableSigns() const { return SignPoolUsed; }
	bool CanArriveAt(FVector2D Point, const AActor* Ignore);
	bool IsGroundReadyAt(const FVector& Location) const;
	/** True in an underpass or tunnel, where riders are meant to be below the ground around them. */
	bool IsBelowStreet(const FVector& Location) const;
#if WITH_EDITOR
	/** Scripted checks only. Blocks until nearby cells and the road graph are in, so a fixed-step clock cannot outrun loading. */
	bool SettleStreaming(double TimeoutSeconds);
#endif
	static AMRGeoWorld* Find(const UObject* WorldContext);

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	/** A good spawn point (Piccadilly Gardens) and spacing for multiple players. */
	FTransform GetSpawnTransform(int32 PlayerIndex) const;

	int32 GetLoadedCellCount() const { return Loaded.Num(); }

	/** Photoreal layer on: hide our own visuals, drop props/building collision, and keep our ground
	 *  collision 60 cm lower as a safety net under the photoreal surface. */
	void SetPhotoMode(bool bOn);
	bool IsPhotoMode() const { return bPhotoMode; }
	FString GetNearestPlaceName(const FVector& Location) const;

	/** Mesh data built on a worker thread, turned into components on the game thread. */
	struct FSection
	{
		TArray<FVector> Verts;
		TArray<int32> Tris;
		TArray<FVector2D> Windows; // per-vertex, buildings only: window bay and storey
		TArray<FColor> Colors; // per-vertex (buildings: wall colour in RGB, roof slate/tile in A); empty otherwise
		int32 Group = 0; // index into the material/surface groups
	};
	/** 2D outline for the HUD minimap: a road/path/water/rail centreline or a building footprint. */
	enum class EMapLine : uint8 { MajorRoad, MinorRoad, Path, Cycle, Water, Rail, Building };
	struct FMapLine
	{
		TArray<FVector2f> Pts; // Unreal X/Y (cm)
		FBox2f Bounds;
		EMapLine Kind = EMapLine::MinorRoad;
	};
	/** One traffic light: the middle lens, which way it faces, and its place in the junction's sequence. */
	struct FSignalHead
	{
		FVector Lens, Facing;
		int32 Junction = 0, Phase = 0;
		bool bTwoPhase = false;
	};
	/** Lettering for one sign, shown by a small pool of text components near the rider. */
	struct FSignText
	{
		FVector P, Facing;
		int32 Name = INDEX_NONE; // street name, or none: Mph, or GIVE WAY when that is 0
		uint8 Mph = 0;
		float Size = 16.f, MaxWidth = 100.f;
	};
	struct FCellBuild
	{
		FIntPoint Cell;
		TArray<FSection> Sections;
		TArray<TPair<FString, FVector>> Places;
		TArray<FMapLine> MapLines;
		TArray<FVector> LampLights; // street lamp heads (night light pool candidates)
		TArray<FVector> Vents;      // street covers that steam (MRSteam.cpp)
		int32 BoxJunctions = 0;
		TArray<FSignalHead> Signals;
		TArray<FSignText> SignTexts;
		TArray<FBox2D> Sunk; // around each piece of underpass or tunnel
	};

	/** Calls Fn for every minimap line in the loaded cells that overlaps Area (Unreal X/Y, cm). */
	void ForEachMapLine(const FBox2f& Area, TFunctionRef<void(const FMapLine&)> Fn) const;

protected:
	UPROPERTY() TObjectPtr<USceneComponent> Root;
	UPROPERTY() TObjectPtr<UMaterialInterface> BaseMaterial;
	UPROPERTY(Transient) TArray<TObjectPtr<UPhysicalMaterial>> SurfaceMaterials;
	UPROPERTY(Transient) TArray<TObjectPtr<UMaterialInterface>> GroupMaterials;
	UPROPERTY(Transient) TArray<TObjectPtr<UProceduralMeshComponent>> LiveComponents; // keeps streamed meshes referenced for GC
	UPROPERTY() TObjectPtr<UMaterialInterface> GroundMaterial;  // /Game/MR/Materials/M_MRGround
	UPROPERTY() TObjectPtr<UMaterialInterface> FacadeMaterial;  // /Game/MR/Materials/M_MRFacade
	UPROPERTY() TObjectPtr<UMaterialInterface> FoliageMaterial; // /Game/MR/Materials/M_MRFoliage (canopies and bark; null = surface material)
	UPROPERTY() TObjectPtr<UMaterialInterface> SurfaceMaterial; // /Game/MR/Materials/M_MRSurface
	UPROPERTY(Transient) TArray<TObjectPtr<class UMaterialInstanceDynamic>> NightFacades; // windows light up at night
	UPROPERTY(Transient) TArray<TObjectPtr<class UMaterialInstanceDynamic>> NightLamps;

private:
	void UpdateStreaming();
	void RequestCell(const FIntPoint& Cell, bool bSynchronous = false);
	void FinishCell(TSharedPtr<FCellBuild> Build);
	void UnloadCell(const FIntPoint& Cell);
	void UpdateNightLighting();
	void UpdateWetSurfaces();
	float NightTimer = 0.f;
	FVector GetViewLocation() const;
	TSharedPtr<struct FMRCityPool> City;
	void TickCity(float DeltaSeconds);
	UPROPERTY(Transient) TObjectPtr<UProceduralMeshComponent> Steam;
	TArray<FVector> ActiveVents;
	float SteamDelay=0;
	void TickSteam(float Dt);
	// Lit lenses near the rider, rebuilt only when a light changes or the set of heads does.
	UPROPERTY(Transient) TObjectPtr<UProceduralMeshComponent> SignalLenses;
	uint32 SignalHash = 0;
	int32 LitHeads = 0;
	float SignalTimer = 0.f;
	void UpdateSignals();
	UPROPERTY(Transient) TArray<TObjectPtr<class UTextRenderComponent>> SignPool;
	TArray<FVector> SignPoolAt; // the sign each pool entry shows (its position identifies it)
	int32 SignPoolUsed = 0;
	float SignTextTimer = 0.f;
	void UpdateSignTexts();

	struct FLoadedCell { TArray<TPair<FString, FVector>> Places; TArray<TObjectPtr<UProceduralMeshComponent>> Components; TArray<FMapLine> MapLines; TArray<FVector> LampLights, Vents; TArray<FSignalHead> Signals; TArray<FSignText> SignTexts; TArray<FBox2D> Sunk; int32 BoxJunctions = 0; bool bGroundReady = false; };
	// Real lights for the nearest street lamps at night (a fixed pool moved to the closest lamp heads).
	UPROPERTY(Transient) TArray<TObjectPtr<class UPointLightComponent>> LampPool;
	float CurrentNight = 0.f;
	bool bPhotoMode = false;
	void ApplyPhotoMode(UProceduralMeshComponent* PMC) const;
	void UpdateLampPool();
	bool BeginFinish(const TSharedPtr<FCellBuild>& Build);
	void FinishSection(FLoadedCell& L, const FSection& S);
	void FinishPending(double Deadline); // Deadline <= 0: finish the current cell completely
	TSharedPtr<FCellBuild> Finishing;
	int32 FinishingNext = 0;
	TMap<FIntPoint, FLoadedCell> Loaded;
	TSet<FIntPoint> Pending;
	using FReadyQueue = TQueue<TSharedPtr<FCellBuild>, EQueueMode::Mpsc>;
	TSharedPtr<FReadyQueue> Ready;

	float CellSizeCm = 25600.f;
	// Keep a broad ring of real road/building cells around the rider.  The old
	// 700 m ring made long roads look empty before the next buildings streamed in.
	float LoadRadiusCm = 110000.f;  // 1.1 km
	float UnloadRadiusCm = 145000.f;
	float StreamTimer = 0.f;
	float StatTimer = 0.f;
	int32 StatFrames = 0;
	TSharedPtr<TAtomic<bool>> bAlive;
};
