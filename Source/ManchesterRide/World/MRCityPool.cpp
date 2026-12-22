#include "World/MRGeoWorld.h"
#include "World/MRRouter.h"
#include "Core/MRPlayerController.h"
#include "Core/MRSaveGame.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/StaticMesh.h"

// Visual-only agents. All positions are centimetres in the OSM east/south frame.
struct FMRCityPool
{
	struct FAgent
	{
		int32 Code=-1, Segment=0, Model=0;
		float Along=0, Clock=0, Speed=0, Waiting=0;
		FVector Pos=FVector::ZeroVector, Forward=FVector::ForwardVector;
	};
	struct FBatch
	{
		TWeakObjectPtr<UInstancedStaticMeshComponent> Mesh;
		TArray<FTransform> Transforms;
	};
	TArray<FAgent> Cars, Walkers;
	FBatch Batches[7];
	float Elapsed=0, Report=0;
	FRandomStream Random{583};
	bool Init(AMRGeoWorld* World)
	{
		UStaticMesh* Cube=LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Cube.Cube"));
		if (!Cube) return false;
		const FLinearColor Colours[]={{.017f,.023f,.03f},{.08f,.17f,.22f},{.72f,.75f,.73f},{.52f,.05f,.03f},{.06f,.15f,.39f},{.85f,.57f,.07f},{.42f,.23f,.14f}};
		for (int I=0;I<7;++I)
		{
			auto* C=NewObject<UInstancedStaticMeshComponent>(World);
			C->SetMobility(EComponentMobility::Movable);
			C->SetStaticMesh(Cube);
			C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			C->SetCanEverAffectNavigation(false);
			C->SetCastShadow(false);
			C->SetCullDistances(16500,20000);
			C->RegisterComponent();
			if(auto* Mat=C->CreateDynamicMaterialInstance(0)) Mat->SetVectorParameterValue(TEXT("Color"),Colours[I]);
			Batches[I].Mesh=C;
		}
		return true;
	}
	void Draw(const FAgent& A,bool Walk)
	{
		const FQuat Q=A.Forward.Rotation().Quaternion();
		auto Part=[&](int Material,FVector At,FVector Size)
		{
			Batches[Material].Transforms.Emplace(Q,A.Pos+Q.RotateVector(At),Size*.01);
		};
		if (Walk)
		{
			const double Swing=FMath::Sin(A.Clock*.06f)*12;
			Part(2+A.Model,{0,0,110},{31,46,67});
			Part(6,{1,0,158},{23,23,29});
			for (int Side : {-1,1})
			{
				Part(0,{Side*Swing,Side*12.,40},{17,18,80});
				Part(2+A.Model,{-Side*Swing,Side*28.,106},{15,12,63});
			}
			return;
		}
		const bool Bus=A.Model==3, Van=A.Model==2;
		const double L=Bus?920:Van?515:A.Model==1?460:398;
		const double W=Bus?230:179;
		const int Colour=Bus?5:Van?2:A.Model==4?0:A.Model+3;
		Part(Colour,{0,0,66},{L,W,79});
		Part(1,{-12,0,125},{L*(Van||Bus?.95:.63),W-12,46});
		Part(Colour,{-12,0,154},{L*(Van||Bus?.95:.63),W-10,13});
		if (Van) Part(2,{-76,0,151},{L-152,W,108});
		if (Bus)
		{
			Part(5,{0,0,192},{L,W,70});
			Part(1,{0,0,267},{L-6,W-4,80});
			Part(5,{0,0,320},{L,W,26});
		}
		for (int Side : {-1,1})
		{
			for (int Axle : {-1,1}) Part(0,{Axle*L*.32,Side*W*.46,31},{62,24,62});
			Part(2,{L*.5,Side*W*.34,70},{5,30,16});
			Part(3,{-L*.5,Side*W*.34,70},{5,30,16});
		}
	}
	void Flush()
	{
		for (auto& B:Batches)
		{
			auto* C=B.Mesh.Get();
			if (!C) continue;
			const int Count=B.Transforms.Num();
			if (Count==0) C->ClearInstances();
			else if (C->GetInstanceCount()!=Count)
			{
				C->ClearInstances(); C->AddInstances(B.Transforms,false,true,false);
			}
			else C->BatchUpdateInstancesTransforms(0,B.Transforms,true,true,true);
			B.Transforms.Reset();
		}
	}
	static bool Allowed(const FMRRouteGraph::FEdge& E,bool Walk)
	{
		const uint32 Kind=(E.Flags>>8)&255;
		return E.Num>=2 && (Walk?(Kind==1 || Kind==2 || Kind==6 || Kind==7):Kind<=2);
	}
	void Update(AMRGeoWorld* World,const FMRRouteGraph& G,FVector View,int Count,bool Walk)
	{
		auto& List=Walk?Walkers:Cars;
		const int X=FMath::FloorToInt((View.X-G.GridMin.X)/G.BucketCm);
		const int Y=FMath::FloorToInt((View.Y-G.GridMin.Y)/G.BucketCm);
		List.SetNum(Count,EAllowShrinking::No);
		for (auto& A:List)
		{
			bool Fresh=A.Code<0;
			if (Fresh)
			{
				const int U=X+Random.RandRange(-1,1), V=Y+Random.RandRange(-1,1);
				if (U<0 || V<0 || U>=G.GridW || V>=G.GridH) continue;
				const auto& Bucket=G.Buckets[V*G.GridW+U];
				if (!Bucket.Num()) continue;
				const int Index=Bucket[Random.RandRange(0,Bucket.Num()-1)];
				const auto& E=G.Edges[Index];
				if (!Allowed(E,Walk)) continue;
				const bool Forward=(!Walk && (E.Flags&1)) || Random.FRand()<.5f;
				A=FAgent{};
				A.Code=Index*2+int(Forward);
				A.Segment=Random.RandRange(0,E.Num-2)+(Forward?0:1);
				A.Model=Random.RandRange(0,Walk?3:4);
				if (!Walk && A.Model==3 && ((E.Flags>>8)&255)!=0) A.Model=0;
			}
			float Speed=Walk?128.f:A.Model==3?710.f:890.f;
			if (!Fresh)
			{
				auto Blocked=[&](const FVector& B)
				{
					const FVector D=B-A.Pos;
					const double Ahead=D|A.Forward;
					return Ahead>0 && Ahead<(Walk?180:1000) && FMath::Abs(D.Z)<200 &&
						FMath::Abs(D.X*A.Forward.Y-D.Y*A.Forward.X)<(Walk?65:155);
				};
				if(Blocked(View)) Speed=0;
				for(const auto& Other:List) if (&Other!=&A && Other.Code>=0 && Blocked(Other.Pos)) Speed=0;
				if (!Walk) for(const auto& Other:Walkers) if(Other.Code>=0 && Blocked(Other.Pos)) Speed=0;
			}
			A.Waiting=Speed==0?A.Waiting+Elapsed:0;
			if (A.Waiting>9) {A.Code=-1;continue;}
			A.Speed=Fresh?Speed:FMath::FInterpConstantTo(A.Speed,Speed,Elapsed,Speed>0?265.f:1500.f);
			A.Along+=Elapsed*A.Speed;
			A.Clock+=Elapsed*A.Speed;
			bool Placed=false;
			for (int Hop=0;Hop<10;++Hop)
			{
				const auto& E=G.Edges[A.Code/2];
				const int Step=(A.Code&1)?1:-1;
				const int Next=A.Segment+Step;
				if (Next<0 || Next>=E.Num)
				{
					const int Node=Step>0?E.B:E.A;
					const int Begin=G.AdjStart[Node], N=G.AdjStart[Node+1]-Begin;
					if (!N) break;
					int Pick=-1;
					const int Start=Random.RandRange(0,N-1);
					for(int I=0;I<N;++I)
					{
						const int C=G.Adj[Begin+(Start+I)%N];
						if (C/2!=A.Code/2 && Allowed(G.Edges[C/2],Walk)) {Pick=C;break;}
					}
					if (Pick<0) break;
					A.Code=Pick;
					A.Segment=(Pick&1)?0:G.Edges[Pick/2].Num-1;
					continue;
				}
				const FVector2D P(G.Points[E.First+A.Segment]),D=FVector2D(G.Points[E.First+Next])-P;
				const float Len=D.Size();
				if (A.Along>=Len || Len<1) {A.Along=FMath::Max(0.f,A.Along-Len);A.Segment=Next;continue;}
				const FVector2D Dir=D/Len;
				const int Kind=(E.Flags>>8)&255;
				const double Lane=Walk?(Kind>=6?50.:425.):(E.Flags&1)?0.:155.;
				const FVector2D XY=P+Dir*A.Along+FVector2D(Dir.Y,-Dir.X)*Lane;
				const double Dist=FVector2D::Distance(XY,FVector2D(View));
				if (Dist>18500 || (Fresh && Dist<3800)) break;
				float Ground=0;
				if (!World->GetGroundHeight(XY.X,XY.Y,Ground)) break;
				A.Pos=FVector(XY,Ground+5);
				if(!World->IsGroundReadyAt(A.Pos)) break;
				A.Forward=FVector(Dir,0);
				Placed=true;break;
			}
			if (!Placed) {A.Code=-1;continue;}
			Draw(A,Walk);
		}
	}
};

void AMRGeoWorld::TickCity(float Dt)
{
	if (GetNetMode()==NM_DedicatedServer) return;
	auto* PC=Cast<AMRPlayerController>(GetWorld()->GetFirstPlayerController());
	auto* Profile=PC?PC->GetProfile():nullptr;
	const auto Graph=FMRRouteGraph::Get();
	if (!Profile || !Graph || !Graph->GridW) return;
	if (!City)
	{
		City=MakeShared<FMRCityPool>();
		if (!City->Init(this)) {City.Reset();return;}
	}
	City->Elapsed+=Dt;
	if (City->Elapsed<.05f) return;
	const FVector View=GetViewLocation();
	const bool Solo=PC->CanPlaySolo();
	City->Update(this,*Graph,View,Solo?FMath::Clamp(Profile->TrafficPercent,0,100)*24/100:0,false);
	City->Update(this,*Graph,View,Solo?FMath::Clamp(Profile->PedestrianPercent,0,100)*40/100:0,true);
	City->Flush();
	City->Report+=City->Elapsed;
	if (City->Report>=5)
	{
		auto Count=[](const auto& Agents){int N=0;for(const auto& Agent:Agents) N+=Agent.Code>=0;return N;};
		UE_LOG(LogTemp,Display,TEXT("City pool: %d cars, %d pedestrians"),Count(City->Cars),Count(City->Walkers));
		City->Report=0;
	}
	City->Elapsed=0;
}

bool AMRGeoWorld::CanArriveAt(FVector2D Point,const AActor* Ignore)
{
	float Z=0;
	if (!GetGroundHeight(Point.X,Point.Y,Z)) return false;
	const FIntPoint Key(FMath::FloorToInt(Point.X/CellSizeCm),FMath::FloorToInt(Point.Y/CellSizeCm));

	if (!Loaded.Contains(Key)) {Pending.Remove(Key);RequestCell(Key,true);}
	const FVector Site(Point,Z);
	if (!IsGroundReadyAt(Site)) return false;
	if (City)
	{
		for (const auto& Agent:City->Cars) if (Agent.Code>=0 && FVector::DistSquared2D(Site,Agent.Pos)<640000) return false;
		for (const auto& Agent:City->Walkers) if (Agent.Code>=0 && FVector::DistSquared2D(Site,Agent.Pos)<90000) return false;
	}
	FCollisionQueryParams Query(SCENE_QUERY_STAT(MRArrival),false,Ignore);
	FHitResult Ground;
	if (!GetWorld()->LineTraceSingleByChannel(Ground,Site+FVector(0,0,26000),Site-FVector(0,0,100),ECC_Visibility,Query)
		|| Ground.ImpactNormal.Z<.9 || FMath::Abs(Ground.ImpactPoint.Z-Z)>50) return false;
	return !GetWorld()->OverlapBlockingTestByChannel(Ground.ImpactPoint+FVector(0,0,150),FQuat::Identity,
		ECC_Pawn,FCollisionShape::MakeBox(FVector(135,135,115)),Query);
}
