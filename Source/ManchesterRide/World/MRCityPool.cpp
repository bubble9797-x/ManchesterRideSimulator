#include "World/MRGeoWorld.h"
#include "World/MRRouter.h"
#include "Sim/TrafficRules.h"
#include "World/MRTramRoute.h"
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
		float Along=0, Clock=0, Speed=0, Waiting=0, Think=0, Desired=0;
		bool Far=false;
		MRCity::FApproach Junction;
		FVector Pos=FVector::ZeroVector, Forward=FVector::ForwardVector;
	};
	struct FBatch
	{
		TWeakObjectPtr<UInstancedStaticMeshComponent> Mesh;
		TArray<FTransform> Transforms;
	};
	TArray<FAgent> Cars, Walkers;
	TArray<FMRTramRoute> Services;
	TArray<FVector> TramSections;
	float ServiceSeconds=0;
	FBatch Batches[11];
	float Elapsed=0, Report=0;
	FRandomStream Random{583};
	bool Init(AMRGeoWorld* World)
	{
		Services=FMRTramRoute::Load();
		UStaticMesh* Cube=LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Cube.Cube"));
		auto* Cylinder=LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
		auto* Sphere=LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Sphere.Sphere"));
		if (!Cube || !Cylinder || !Sphere) return false;
		const FLinearColor Colours[]={{.017f,.023f,.03f},{.08f,.17f,.22f},{.72f,.75f,.73f},{.52f,.05f,.03f},{.06f,.15f,.39f},{.85f,.57f,.07f},{.42f,.23f,.14f},
			{.013f,.017f,.021f},{.34f,.37f,.4f},{.42f,.23f,.14f},{.9f,.82f,.35f}};
		for (int I=0;I<11;++I)
		{
			auto* C=NewObject<UInstancedStaticMeshComponent>(World);
			C->SetMobility(EComponentMobility::Movable);
			C->SetStaticMesh(I==9?Sphere:I==7 || I==8?Cylinder:Cube);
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
		auto Part=[&](int Material,FVector At,FVector Size,FQuat Rotation=FQuat::Identity)
		{
			Batches[Material].Transforms.Emplace(Q*Rotation,A.Pos+Q.RotateVector(At),Size*.01);
		};
		if (Walk)
		{
			const double Swing=FMath::Sin(A.Clock*.046f)*FMath::Min(A.Speed/128.f,1.f);
			const double Bob=FMath::Abs(Swing)*3;
			Part(2+A.Model,{0,0,110+Bob},{31,46,67});
			Part(9,{2,0,158+Bob},{25,24,30});
			if (A.Far) { Part(0,{0,0,40},{19,35,80}); return; }
			for (int Side : {-1,1})
			{
				const double Angle=Side*Swing;
				Part(0,{Angle*14,Side*11.,40},{17,17,80},FRotator(Angle*20,0,0).Quaternion());
				Part(0,{Angle*27+6,Side*11.,6},{27,17,11});
				Part(2+A.Model,{-Angle*12,Side*28.,108+Bob},{14,13,63},FRotator(-Angle*22,0,0).Quaternion());
			}
			return;
		}
		const bool Bus=A.Model==3, Van=A.Model==2;
		const double L=Bus?920:Van?515:A.Model==1?460:398;
		const double W=Bus?230:179;
		const int Colour=Bus?3:Van?2:A.Model==4?0:A.Model+3;
		Part(Colour,{0,0,66},{L,W,79});
		Part(1,{-12,0,125},{L*(Van||Bus?.95:.63),W-12,46});
		Part(Colour,{-12,0,154},{L*(Van||Bus?.95:.63),W-10,13});
		if (Van) Part(2,{-76,0,151},{L-152,W,108});
		if (Bus)
		{
			Part(3,{0,0,192},{L,W,70});
			Part(1,{0,0,267},{L-6,W-4,80});
			Part(3,{0,0,320},{L,W,26});
		}
		for (int Side : {-1,1})
		{
			for (int Axle : {-1,1})
			{
				const FQuat Wheel=FRotator(0,0,90).Quaternion();
				Part(7,{Axle*L*.32,Side*W*.46,31},{62,62,24},Wheel);
				if (!A.Far) Part(8,{Axle*L*.32,Side*(W*.46+13.),31},{34,34,4},Wheel);
			}
			if (A.Far) continue;
			Part(Colour,{-15,Side*(W*.5-6),125},{9,8,47});
			Part(0,{L*.26,Side*(W*.5+5),110},{16,17,10});
			Part(2,{L*.5,Side*W*.34,70},{5,30,16});
			Part(3,{-L*.5,Side*W*.34,70},{5,30,16});
		}
		if (A.Far) return;
		Part(5,{-L*.5-2,0,56},{4,49,12});
		Part(0,{L*.5+1,0,57},{4,W*.45,22});
		if (A.Model==4) Part(10,{25,0,169},{22,50,16});
		if (Bus) for (int I=-4;I<=4;++I)
			Part(3,{I*93.,0,265},{6,W-2,80});
	}
	void RunTrams(AMRGeoWorld* World,const FVector& View,int Frequency)
	{
		TramSections.Reset();
		const int Period=MRCity::FTramSchedule::Interval(Frequency);
		if (!Period) return;
		ServiceSeconds+=Elapsed;
		for (int Line=0;Line<Services.Num();++Line)
		{
			const auto& Route=Services[Line];
			const auto& Schedule=Route.Schedule;
			const float Start=FMath::Fmod(ServiceSeconds+Schedule.Duration(Schedule.Stop)-14+Line*38, float(Period));
			for (float Clock=Start; Clock<Schedule.TripTime(); Clock+=Period)
			{
				const float Centre=Schedule.Position(Clock);
				if (FVector2D::DistSquared(Route.Sample(Centre),FVector2D(View))>FMath::Square(20000.)) continue;
				// Sample each bogie pair separately so the two halves articulate around corners.
				for (int Section : {-1,1})
				{
					const float D=Centre+Section*705.f;
					if (D<675 || D>Schedule.Length-675) continue;
					const FVector2D A=Route.Sample(D-440),B=Route.Sample(D+440);
					const FVector2D XY=(A+B)*.5;
					float Ground=0;
					if (!World->GetGroundHeight(XY.X,XY.Y,Ground)) continue;
					const FVector P(XY,Ground+13);
					if (!World->IsGroundReadyAt(P)) continue;
					TramSections.Add(P);
					const auto Q=FVector(B-A,0).Rotation().Quaternion();
					auto Part=[&](int Material,FVector At,FVector Size){
						Batches[Material].Transforms.Emplace(Q,P+Q.RotateVector(At),Size*.01);
					};
					Part(0,{0,0,38},{1280,210,55});
					Part(2,{0,0,100},{1370,242,96});
					Part(1,{0,0,200},{1370,240,111});
					Part(5,{0,0,280},{1370,244,50});
					Part(0,{0,0,312},{670,172,20});
					Part(5,{Section*673.,0,112},{32,246,126});
					Part(0,{-Section*694.,0,167},{28,231,258});
					for (int Side : {-1,1})
					{
						Part(10,{Section*691.,Side*85.,108},{5,33,17});
						for (int Door : {-1,1})
						{
							Part(5,{Door*350.,Side*122.,162},{125,6,202});
							Part(1,{Door*350.,Side*126.,188},{101,3,107});
							Part(0,{Door*350.,Side*128.,162},{4,2,202});
						}
						for (int I=-2;I<=2;I++) Part(2,{I*230.,Side*121.,203},{8,4,108});
					}
				}
			}
		}
	}
	void Flush()
	{
		for (auto& B:Batches)
		{
			auto* C=B.Mesh.Get();
			if (!C) continue;
			const int Count=B.Transforms.Num();
			if (Count==0) { if (C->GetInstanceCount()) C->ClearInstances(); }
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
	// Compute priorities from last tick before moving anyone. Incoming lanes share the same node id.
	void PlanJunctions(const FMRRouteGraph& G)
	{
		for (int I=0; I<Cars.Num(); ++I)
		{
			auto& A=Cars[I];
			A.Junction={};
			if (A.Code<0) continue;
			const auto& Edge=G.Edges[A.Code/2];
			const int Node=(A.Code&1)?Edge.B:Edge.A;
			if (G.AdjStart[Node+1]-G.AdjStart[Node]<2) continue;
			const MRCity::FRoad Road{Edge.Flags};
			const float Distance=FVector2D::Distance(FVector2D(A.Pos),FVector2D(G.Nodes[Node]));
			if (Distance<1650.f) A.Junction={Node,Road.Roundabout()?0:1+int(Road.Kind()),Distance,I};
		}
	}
	void Update(AMRGeoWorld* World,const FMRRouteGraph& G,FVector View,int Count,bool Walk)
	{
		auto& List=Walk?Walkers:Cars;
		const int X=FMath::FloorToInt((View.X-G.GridMin.X)/G.BucketCm);
		const int Y=FMath::FloorToInt((View.Y-G.GridMin.Y)/G.BucketCm);
		List.SetNum(Count,EAllowShrinking::No);
		if (!Walk) PlanJunctions(G);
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
			const MRCity::FRoad Road{G.Edges[A.Code/2].Flags};
			const float Cruise=Walk?128.f:Road.Cruise(A.Model==3);
			A.Think-=Elapsed;
			if (Fresh || A.Think<=0.f)
			{
				A.Think=A.Far?.18f:.05f;
				A.Desired=Cruise;
				if (!Fresh)
				{
					// Slow gradually as the free gap shrinks. Include both vehicles' lengths.
					auto Avoid=[&](const FVector& B,float Radius)
					{
						const FVector D=B-A.Pos;
						const double Ahead=D|A.Forward;
						if (Ahead<=0 || Ahead>2600 || FMath::Abs(D.Z)>200 ||
							FMath::Abs(D.X*A.Forward.Y-D.Y*A.Forward.X)>(Walk?75:160)) return;
						const float Gap=Ahead-Radius-(Walk?75.f:A.Model==3?620.f:380.f);
						A.Desired=MRCity::ApproachSpeed(Gap,A.Desired);
					};
					Avoid(View,150.f);
					for (const auto& Tram:TramSections) Avoid(Tram,730.f);
					for (const auto& Other:List)
					{
						if (&Other==&A || Other.Code<0) continue;
						Avoid(Other.Pos,Walk?35.f:Other.Model==3?460.f:245.f);
						if (!Walk && A.Junction.YieldsTo(Other.Junction))
							A.Desired=MRCity::ApproachSpeed(A.Junction.Distance-(A.Model==3?740.f:515.f),A.Desired);
					}
					if (!Walk)
					{
						for (const auto& Other:Walkers) if(Other.Code>=0) Avoid(Other.Pos+Other.Forward*Other.Speed*.5,65.f);
					}
					else
					{
						// Pause on the pavement when the next step crosses a moving car's path.
						for (const auto& Car:Cars)
						{
							if (Car.Code<0 || Car.Speed<120 || FMath::Abs(Car.Pos.Z-A.Pos.Z)>180) continue;
							const FVector D=A.Pos-Car.Pos;
							const double Ahead=D|Car.Forward;
							if (Ahead<0 || Ahead>Car.Speed*2+300) continue;
							const FVector Future=D+A.Forward*128.*FMath::Min(2.,Ahead/Car.Speed);
							if (FMath::Abs(Future.X*Car.Forward.Y-Future.Y*Car.Forward.X)<160) A.Desired=0;
						}
					}
				}
			}
			const float Speed=FMath::Min(Cruise,A.Desired);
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
				const MRCity::FRoad SegmentRoad{E.Flags};
				const double Lane=SegmentRoad.Offset(Walk);
				const FVector2D XY=P+Dir*A.Along+FVector2D(Dir.Y,-Dir.X)*Lane;
				const double Dist=FVector2D::Distance(XY,FVector2D(View));
				if (Dist>18500 || (Fresh && Dist<3800)) break;
				float Ground=0;
				if (!World->GetGroundHeight(XY.X,XY.Y,Ground)) break;
				if (SegmentRoad.Bridge())
				{
					const float* Z0=G.DeckZ.Find(E.First+A.Segment);
					const float* Z1=G.DeckZ.Find(E.First+Next);
					if (Z0 && Z1)
					{
						const float Deck=FMath::Lerp(*Z0,*Z1,A.Along/Len);
						Ground=FMath::Lerp(Ground,Deck,FMath::Clamp((Deck-Ground-250.f)/200.f,0.f,1.f));
					}
				}
				A.Far=Dist>(A.Far?8500.:10000.);
				A.Pos=FVector(XY,Ground+5);
				if (Fresh && List.ContainsByPredicate([&](const FAgent& Other){
					return &A!=&Other && Other.Code>=0 && FVector::DistSquared(A.Pos,Other.Pos)<
						FMath::Square(Walk?105.:A.Model==3 || Other.Model==3?950.:535.);
				})) break;
				if(!World->IsGroundReadyAt(A.Pos)) break;
				const FVector Heading(Dir,0);
				A.Forward=Fresh?Heading:FMath::VInterpTo(A.Forward,Heading,Elapsed,12.f).GetSafeNormal();
				if (A.Forward.IsNearlyZero()) A.Forward=Heading;
				Placed=true;break;
			}
			if (!Placed) {A.Code=-1;continue;}
			Draw(A,Walk);
		}
	}
};

int32 AMRGeoWorld::VisibleTramSections() const
{
	return City?City->TramSections.Num():0;
}

FIntPoint AMRGeoWorld::ActiveCityCounts() const
{
	FIntPoint Counts(0,0);
	if (City)
	{
		for (const auto& A:City->Cars) Counts.X+=(A.Code>=0);
		for (const auto& A:City->Walkers) Counts.Y+=(A.Code>=0);
	}
	return Counts;
}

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
	City->RunTrams(this,View,Solo?FMath::Clamp(Profile->TramFrequency,0,3):0);
	City->Update(this,*Graph,View,Solo && !PC->TrafficHidden()?FMath::Clamp(Profile->TrafficPercent,0,100)*24/100:0,false);
	City->Update(this,*Graph,View,Solo?FMath::Clamp(Profile->PedestrianPercent,0,100)*40/100:0,true);
	City->Flush();
	City->Report+=City->Elapsed;
	if (City->Report>=5)
	{
		const auto Counts=ActiveCityCounts();
		UE_LOG(LogTemp,Display,TEXT("City pool: %d cars, %d pedestrians"),Counts.X,Counts.Y);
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
		for (const auto& Tram:City->TramSections) if (FVector::DistSquared2D(Site,Tram)<1000000) return false;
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
