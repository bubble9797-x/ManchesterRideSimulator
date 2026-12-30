#include "World/MRGeoWorld.h"
#include "World/MRRouter.h"
#include "Sim/TrafficRules.h"
#include "Vehicles/MRRideVehicle.h"
#include "World/MRTramRoute.h"
#include "World/MRSignals.h"
#include "World/MRWorldEnvironment.h"
#include "Core/MRPlayerController.h"
#include "Core/MRSaveGame.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/StaticMesh.h"
#include "Misc/FileHelper.h"
#include "Serialization/JsonSerializer.h"

// Visual-only agents. All positions are centimetres in the OSM east/south frame.
struct FMRCityPool
{
	struct FAgent
	{
		int32 Code=-1, Segment=0, Model=0, Lane=0; // Lane: on motorways, 0 is the slow one
		float Along=0, Clock=0, Speed=0, Waiting=0, Think=0, Desired=0;
		bool Far=false;
		bool Turning=false;
		float Age=0;
		int32 Next[3]={-1,-1,-1}; // roads already chosen beyond this one, so short pieces cannot hide a red light
		bool Held=false;          // cars: waiting for a light, or queueing behind someone who is
		int32 Cross=-1, LastCross=-1; // walkers: crossing in use, and the last one considered
		bool OnRoad=false;
		float Along2=0;           // walkers: distance walked across the road
		float Side=1, Lateral=0;  // walkers: pavement (1 = left of travel) and position across the road
		float Gazing=0; // walkers: above 0 while looking at a crash
		float Dodge=0, Startled=0; // walkers: step out of a rider's way (+ = away from the road), seconds left
		MRCity::FApproach Junction;
		FVector Pos=FVector::ZeroVector, Forward=FVector::ForwardVector;
	};
	struct FBatch
	{
		TWeakObjectPtr<UInstancedStaticMeshComponent> Mesh;
		TWeakObjectPtr<UMaterialInstanceDynamic> Material;
		TArray<FTransform> Transforms;
	};
	TArray<FAgent> Cars, Walkers;
	TArray<FMRTramRoute> Services;
	TArray<FVector> TramSections;
	float ServiceSeconds=0;
	FBatch Batches[11];
	float Elapsed=0, Report=0;
	TSharedPtr<const FMRSignals> Signals;
	double Now=0;
	FVector Rider=FVector::ZeroVector, RiderVelocity=FVector::ZeroVector;
	bool RiderDown=false;     // crashed: people nearby stop and look
	float Rain=0;             // 0..1: umbrellas and brisker walking
	AMRGeoWorld::FCityStats Stats;
	FRandomStream Random{583};
	TMap<int32,int32> BusSides;
	TArray<TArray<FVector2D>> Platforms;
	struct FRoofed { uint32 Slots=0,Seen=0; double Until=0; };
	TMap<int32,FRoofed> Roofed; // by platform: waiting places with a low roof through them, looked at again now and then
	void LoadLanes(const FMRRouteGraph& Graph)
	{
		FString Text;
		TSharedPtr<FJsonObject> Data;
		const TArray<TSharedPtr<FJsonValue>>* Entries=nullptr;
		if (!FFileHelper::LoadFileToString(Text,*FPaths::Combine(AMRGeoWorld::GeoDataDir(),TEXT("transit.json"))) ||
			!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text),Data) || !Data ||
			!Data->TryGetArrayField(TEXT("reservations"),Entries)) return;
		for (const auto& Entry:*Entries)
		{
			const TArray<TSharedPtr<FJsonValue>>* Fields=nullptr;
			if (!Entry->TryGetArray(Fields) || Fields->Num()!=6) continue;
			int32 V[6]={};
			bool Valid=true;
			for (int I=0; I<6; ++I) Valid &= (*Fields)[I]->TryGetNumber(V[I]);
			if (!Valid || !Graph.Edges.IsValidIndex(V[0]) || (V[1]!=1 && V[1]!=-1)) continue;
			const int First=Graph.Edges[V[0]].First;
			if (Graph.Points[First]==FVector2f(V[2],V[3]) && Graph.Points[First+1]==FVector2f(V[4],V[5]))
				BusSides.Add(V[0],V[1]);
		}
		UE_LOG(LogTemp,Display,TEXT("Transit reservations loaded: %d"),BusSides.Num());
	}
	void LoadPlatforms()
	{
		FString Text;
		TSharedPtr<FJsonObject> Data;
		const TArray<TSharedPtr<FJsonValue>>* Stops=nullptr;
		if (!FFileHelper::LoadFileToString(Text,*FPaths::Combine(AMRGeoWorld::GeoDataDir(),TEXT("transit.json"))) ||
			!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text),Data) || !Data ||
			!Data->TryGetArrayField(TEXT("platforms"),Stops)) return;
		for (const auto& Stop:*Stops)
		{
			const TSharedPtr<FJsonObject>* Obj=nullptr;
			const TArray<TSharedPtr<FJsonValue>>* Ring=nullptr;
			if (!Stop->TryGetObject(Obj) || !(*Obj)->TryGetArrayField(TEXT("ring"),Ring) || Ring->Num()<3 || Ring->Num()>128) continue;
			TArray<FVector2D> P;
			for (const auto& V:*Ring)
			{
				const TArray<TSharedPtr<FJsonValue>>* XY=nullptr;
				double X=0,Y=0;
				if (V->TryGetArray(XY) && XY->Num()==2 && (*XY)[0]->TryGetNumber(X) && (*XY)[1]->TryGetNumber(Y)) P.Emplace(X,Y);
			}
			if (P.Num()==Ring->Num()) Platforms.Add(MoveTemp(P));
		}
	}
	/** People waiting on tram platforms. While a tram stands alongside, half of them have boarded. */
	int32 WaitingPassengers(AMRGeoWorld* World,const FVector& View,int32 Percent)
	{
		int32 Shown=0;
		for (int32 Index=0;Index<Platforms.Num();++Index)
		{
			const auto& Ring=Platforms[Index];
			FVector2D C(0,0);
			for (const auto& P:Ring) C+=P/Ring.Num();
			if (FVector2D::DistSquared(C,FVector2D(View))>FMath::Square(15000.)) continue;
			const bool Boarding=TramSections.ContainsByPredicate([&](const FVector& Tram){return FVector2D::Distance(FVector2D(Tram),C)<900;});
			const int32 People=FMath::DivideAndRoundUp((Boarding?4:9)*Percent,100);
			FRoofed& Roof=Roofed.FindOrAdd(Index);
			if (Now>=Roof.Until) Roof={0,0,Now+3};
			for (int32 I=0;I<People;++I)
			{
				// Spread along the ring, well inside the edge line.
				const double At=I*double(Ring.Num())/9.;
				const int32 K=int32(At);
				const FVector2D P=FMath::Lerp(FMath::Lerp(Ring[K%Ring.Num()],Ring[(K+1)%Ring.Num()],At-K),C,.45+.06*(I%4));
				float Ground=0;
				if (!World->GetGroundHeight(P.X,P.Y,Ground)) continue;
				FAgent A;
				A.Code=I*2; A.Model=I%4;
				A.Pos=FVector(P,Ground+57);
				if (!World->IsGroundReadyAt(A.Pos)) continue;
				// Some stations are mapped as one solid building over the platforms.
				FHitResult Hit;
				if (!(Roof.Seen&(1u<<I)) && World->GetWorld()->LineTraceSingleByChannel(Hit,A.Pos+FVector(0,0,400),A.Pos+FVector(0,0,70),ECC_Visibility,FCollisionQueryParams(SCENE_QUERY_STAT(MRPlatformRoof),false))) Roof.Slots|=1u<<I;
				Roof.Seen|=1u<<I;
				if (Roof.Slots&(1u<<I)) continue;
				A.Forward=FRotator(0,I*77.+12*FMath::Sin(Now*.2+I),0).Vector();
				A.Far=FVector::DistSquared(A.Pos,View)>FMath::Square(9000.);
				Draw(A,true);
				++Shown;
			}
		}
		return Shown;
	}
	bool Lane(const FMRRouteGraph& G,int32 Code,bool Bus,float& Offset) const
	{
		return MRCity::FRoad{G.Edges[Code/2].Flags}.TrafficLane(BusSides.FindRef(Code/2),(Code&1)!=0,Bus,Offset);
	}
	bool Init(AMRGeoWorld* World)
	{
		Services=FMRTramRoute::Load();
		UStaticMesh* Cube=LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Cube.Cube"));
		auto* Cylinder=LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
		auto* Sphere=LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Sphere.Sphere"));
		if (!Cube || !Cylinder || !Sphere) return false;
		// Tools/city_material.py. The engine shape material ignores the colours when instanced.
		auto* Paint=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/MR/Materials/M_MRCity.M_MRCity"));
		if (!Paint) UE_LOG(LogTemp,Warning,TEXT("M_MRCity missing: run Tools/make_materials.bat"));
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
			// Paint and glass are glossy; clothing, tyres and skin are not.
			static const float Rough[]={.75f,.08f,.35f,.35f,.35f,.4f,.8f,.9f,.3f,.7f,.3f};
			if(auto* Mat=C->CreateDynamicMaterialInstance(0,Paint))
			{
				Mat->SetVectorParameterValue(TEXT("Color"),Colours[I]);
				Mat->SetScalarParameterValue(TEXT("Roughness"),Rough[I]);
				Mat->SetScalarParameterValue(TEXT("Metallic"),I==8?.8f:0.f);
				Batches[I].Material=Mat;
			}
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
			// About two in three people carry an umbrella; which ones depends on where they started.
			if (Rain>.15f && (A.Code/2+A.Model)%3)
			{
				Part(2+(A.Code/2+A.Model*2)%4,{8,0,212+Bob},{104,104,5});
				Part(2+(A.Code/2+A.Model*2)%4,{8,0,217+Bob},{66,66,5});
				if (!A.Far) Part(0,{8,0,170+Bob},{3,3,84});
			}
			if (A.Far) { Part(0,{0,0,40},{19,35,80}); return; }
			for (int Side : {-1,1})
			{
				const double Angle=Side*Swing;
				Part(0,{Angle*14,Side*11.,40},{17,17,80},FRotator(Angle*20,0,0).Quaternion());
				Part(0,{Angle*27+6,Side*11.,6},{27,17,11});
				// Startled people throw their arms up.
				if (A.Startled>0) Part(2+A.Model,{16,Side*27.,148},{14,13,58},FRotator(35,0,0).Quaternion());
				else Part(2+A.Model,{-Angle*12,Side*28.,108+Bob},{14,13,63},FRotator(-Angle*22,0,0).Quaternion());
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
			// The central lines are set by when they reach Piccadilly.
			const float Start=FMath::Fmod(ServiceSeconds+Route.Anchor-14+Line*38, float(Period));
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
					float Rail=0;
					if (!Route.Height(D,Ground,Rail)) continue;
					const FVector P(XY,Rail+13);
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
		return E.Num>=2 && (Walk?(Kind==1 || Kind==2 || Kind==6 || Kind==7):Kind<=2 || Kind==8);
	}
	static float Length(const FMRRouteGraph& G,int32 Point)
	{
		return FVector2f::Distance(G.Points[Point],G.Points[Point+1]);
	}
	/** Distance of an agent from the A end of its road. */
	static float AlongRoad(const FMRRouteGraph& G,const FAgent& A)
	{
		const auto& E=G.Edges[A.Code/2];
		float S=0;
		for (int32 I=0;I<A.Segment && I<E.Num-1;++I) S+=Length(G,E.First+I);
		return (A.Code&1)?S+A.Along:S-A.Along;
	}
	int32 PickNext(const FMRRouteGraph& G,int32 Code,bool Walk,bool Bus)
	{
		const auto& E=G.Edges[Code/2];
		const int Node=(Code&1)?E.B:E.A;
		const int Begin=G.AdjStart[Node], N=G.AdjStart[Node+1]-Begin;
		if (!N) return -1;
		const int Start=Random.RandRange(0,N-1);
		for (int I=0;I<N;++I)
		{
			const int C=G.Adj[Begin+(Start+I)%N];
			float Offset=0;
			if (C/2!=Code/2 && Allowed(G.Edges[C/2],Walk) && (Walk || Lane(G,C,Bus,Offset))) return C;
		}
		return -1;
	}
	/** Move on to the first planned road, or (Entered false) plan from scratch. */
	void PlanAhead(const FMRRouteGraph& G,FAgent& A,bool Walk,bool Entered)
	{
		for (int I=0;I<3;++I)
		{
			const int32 From=I?A.Next[I-1]:A.Code;
			A.Next[I]=Entered && I<2?A.Next[I+1]:From<0?-1:PickNext(G,From,Walk,A.Model==3);
		}
	}
	static float Nose(const FAgent& A) { return A.Model==3?460.f:235.f; }
	/** Red lights and occupied crossings on this road and the next one. */
	void ObeySignals(const FMRRouteGraph& G,FAgent& A)
	{
		if (!Signals) return;
		float Base=0, BlockedBox=-1;
		int32 Code=A.Code;
		float S=AlongRoad(G,A);
		for (int Road=0;Road<4 && Code>=0;++Road)
		{
			const auto& E=G.Edges[Code/2];
			const bool Forward=(Code&1)!=0;
			auto Gap=[&](float At) { return Base+(Forward?At-S:S-At)-Nose(A); };
			for (auto It=Signals->StopsOn.CreateConstKeyIterator(Code/2);It;++It)
			{
				const auto& Stop=Signals->Stops[It.Value()];
				if (Stop.bForward!=Forward) continue;
				const float D=Gap(Stop.S);
				// Keep the junction clear: on green, wait at the line while the road beyond is full.
				if (D>0 && D<1500 && D>A.Speed*A.Speed/1300.f && Road<3 && A.Next[Road]>=0) BlockedBox=D;
				if (D>3500 || !MRCity::MustStop(Stop.Plan().Light(Stop.Phase,Now),D,A.Speed)) continue;
				// Watch the light every tick. At the slower distant rate a car can pass the whole
				// stretch between "start braking" and "too late to stop" without looking.
				A.Think=.05f;
				BlockedBox=-1;
				const float Limit=MRCity::ApproachSpeed(D-40,A.Desired);
				if (Limit<A.Desired) { A.Desired=Limit; A.Held=true; }
			}
			for (auto It=Signals->CrossingsOn.CreateConstKeyIterator(Code/2);It;++It)
			{
				const float D=Gap(Signals->Crossings[It.Value()].S)-230;
				if (D<-60 || D>3500) continue;
				if (!Walkers.ContainsByPredicate([&](const FAgent& W){return W.Code>=0 && W.Cross==It.Value();})) continue;
				// Give way unless it is too late to stop comfortably.
				if (D<A.Speed*A.Speed/1300.f-50) continue;
				A.Desired=MRCity::ApproachSpeed(D,A.Desired);
			}
			if (BlockedBox>=0)
			{
				const int32 Exit=A.Next[Road];
				for (const auto& Other:Cars)
				{
					if (&Other==&A || Other.Code!=Exit) continue;
					const float In=(Exit&1)?AlongRoad(G,Other):G.Edges[Exit/2].Len-AlongRoad(G,Other);
					if (!MRCity::ExitBlocked(In-Nose(Other),Other.Speed,Nose(A)*2)) continue;
					A.Desired=MRCity::ApproachSpeed(BlockedBox-40,A.Desired);
					A.Think=.05f;
					if (A.Speed<30) ++Stats.BoxWaits;
					break;
				}
				BlockedBox=-1;
			}
			Base+=Forward?E.Len-S:S;
			Code=Road<3?A.Next[Road]:-1;
			if (Code>=0) S=(Code&1)?0:G.Edges[Code/2].Len;
		}
	}
	/** Safe to step out: the green man with enough time, or a zebra with nobody bearing down on it. */
	bool MayCross(const FMRSignals::FCrossing& C,const FAgent& A,float Distance) const
	{
		if (C.Junction!=INDEX_NONE && C.Plan().WalkTime(Now)*128.f<Distance+60) return false;
		auto Bearing=[&](const FVector& P,const FVector2D& Dir,float Speed,float Front)
		{
			if (Speed<60 || FMath::Abs(P.Z-A.Pos.Z)>300) return false;
			const FVector2D D=C.P-FVector2D(P);
			const double Ahead=D|Dir;
			return Ahead>-Front && Ahead<Front+Speed*Speed/1300.f+Speed && FMath::Abs(D.X*Dir.Y-D.Y*Dir.X)<700;
		};
		for (const auto& Car:Cars) if (Car.Code>=0 && Bearing(Car.Pos,FVector2D(Car.Forward),Car.Speed,Nose(Car))) return false;
		const FVector2D V(RiderVelocity);
		return !Bearing(Rider,V.GetSafeNormal(),V.Size(),100);
	}
	/** Compare the light each car faced with where it went, so tests measure behaviour, not intent. */
	void AuditStops(const FMRRouteGraph& G,const FAgent& A,int32 WasCode,float WasS)
	{
		if (!Signals || A.Code!=WasCode) return;
		const bool Forward=(A.Code&1)!=0;
		const float S=AlongRoad(G,A), Front=Forward?Nose(A):-Nose(A);
		for (auto It=Signals->StopsOn.CreateConstKeyIterator(A.Code/2);It;++It)
		{
			const auto& Stop=Signals->Stops[It.Value()];
			if (Stop.bForward!=Forward) continue;
			const bool Passed=Forward?(WasS+Front<=Stop.S && S+Front>Stop.S):(WasS+Front>=Stop.S && S+Front<Stop.S);
			const auto Light=Stop.Plan().Light(Stop.Phase,Now);
			if (!Passed) continue;
			if (Light!=MRCity::ELight::Red && Light!=MRCity::ELight::RedAmber) {++Stats.PassedOnGreen;continue;}
			++Stats.RedLightsRun;
			UE_LOG(LogTemp,Verbose,TEXT("Red light run: age %.2f s, speed %.0f, wanted %.0f, step %.0f, past line %.0f, line at %.0f of %.0f, light %d for %.2f s, far %d, held %d"),
				A.Age,A.Speed,A.Desired,FMath::Abs(S-WasS),FMath::Abs(S+Front-Stop.S),Stop.S,G.Edges[A.Code/2].Len,int(Light),
				Stop.Plan().Clock(Now),A.Far,A.Held);
		}
	}
	// Compute priorities from last tick before moving anyone. Incoming lanes share the same node id.
	void PlanJunctions(const FMRRouteGraph& G)
	{
		for (int I=0; I<Cars.Num(); ++I)
		{
			auto& A=Cars[I];
			A.Junction={};
			if (A.Code<0 || A.Held) continue; // a queue at a red light has no claim on the junction
			const auto& Edge=G.Edges[A.Code/2];
			const int Node=(A.Code&1)?Edge.B:Edge.A;
			if (G.AdjStart[Node+1]-G.AdjStart[Node]<2) continue;
			const MRCity::FRoad Road{Edge.Flags};
			const float Distance=FVector2D::Distance(FVector2D(A.Pos),FVector2D(G.Nodes[Node]));
			if (Distance<1650.f) A.Junction={Node,Road.Rank(),Distance,I};
		}
	}
	void ConsiderCrossing(const FMRRouteGraph& G,FAgent& A)
	{
		if (!Signals || ((G.Edges[A.Code/2].Flags>>8)&255)>2) return;
		const float S=AlongRoad(G,A);
		for (auto It=Signals->CrossingsOn.CreateConstKeyIterator(A.Code/2);It;++It)
		{
			if (It.Value()==A.LastCross || FMath::Abs(Signals->Crossings[It.Value()].S-S)>30) continue;
			A.LastCross=It.Value();
			if (Random.FRand()<.6f) {A.Cross=It.Value();A.OnRoad=false;}
			return;
		}
	}
	void WalkAcross(AMRGeoWorld* World,FAgent& A)
	{
		const auto& C=Signals->Crossings[A.Cross];
		const double Reach=FMath::Abs(A.Lateral);
		// The walker still faces along the road until stepping off, so left is fixed on the first step.
		if (!A.OnRoad)
		{
			A.Speed=0;
			if (!MayCross(C,A,Reach*2)) return;
			A.OnRoad=true;
			A.Forward=FVector(A.Forward.Y,-A.Forward.X,0)*(A.Lateral>0?-1.:1.);
			A.Clock=0; A.Along2=0;
		}
		A.Speed=128;
		const float Step=FMath::Min(A.Speed*Elapsed,float(Reach*2-A.Along2));
		A.Along2+=Step; A.Clock+=Step;
		A.Pos+=A.Forward*Step;
		float Ground=0;
		if (World->GetGroundHeight(A.Pos.X,A.Pos.Y,Ground) && FMath::Abs(Ground+5-A.Pos.Z)<200) A.Pos.Z=Ground+5;
		if (C.Junction!=INDEX_NONE && A.Along2<Reach*2-60)
		{
			const auto Plan=C.Plan();
			if (Plan.Light(0,Now)==MRCity::ELight::Green || Plan.Light(1,Now)==MRCity::ELight::Green) ++Stats.UnsafeCrossings;
		}
		if (A.Along2<Reach*2-1) return;
		A.Side=-A.Side; A.Cross=-1; A.OnRoad=false; A.Waiting=0;
		++Stats.Crossed;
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
				A.Lane=Walk?0:Random.RandRange(0,2);
				if (!Walk && !Lane(G,A.Code,A.Model==3,A.Lateral)) { A.Code=-1; continue; }
				PlanAhead(G,A,Walk,false);
			}
			const MRCity::FRoad Road{G.Edges[A.Code/2].Flags};
			// On a motorway the lanes run at different speeds: about 54, 60 and 67 mph.
			const float Cruise=Walk?128.f*(1+.3f*Rain):Road.Cruise(A.Model==3)*(Road.Motorway()?.9f+.11f*A.Lane:1.f);
			A.Think-=Elapsed;
			A.Age+=Elapsed;
			const int32 WasCode=A.Code;
			const float WasS=Fresh?0.f:AlongRoad(G,A);
			if (A.Cross>=0)
			{
				WalkAcross(World,A);
				Draw(A,Walk);
				continue;
			}
			if (Fresh || A.Think<=0.f)
			{
				const bool WasHeld=A.Held;
				A.Held=false;
				A.Think=A.Far && !WasHeld?.18f:.05f;
				A.Desired=Cruise;
				if (!Fresh)
				{
					// Slow gradually as the free gap shrinks. Include both vehicles' lengths.
					auto Avoid=[&](const FVector& B,float Radius)
					{
						const FVector D=B-A.Pos;
						const double Ahead=D|A.Forward;
						if (Ahead<=0 || Ahead>FMath::Max(2600.f,A.Speed*A.Speed/1300.f+1200.f) || FMath::Abs(D.Z)>200 ||
							FMath::Abs(D.X*A.Forward.Y-D.Y*A.Forward.X)>(Walk?75:160)) return false;
						const float Gap=Ahead-Radius-(Walk?75.f:A.Model==3?620.f:380.f);
						const float Limit=MRCity::ApproachSpeed(Gap,A.Desired);
						const bool Slowed=Limit<A.Desired;
						A.Desired=Limit;
						return Slowed;
					};
					Avoid(View,150.f);
					for (const auto& Tram:TramSections) Avoid(Tram,730.f);
					for (const auto& Other:List)
					{
						if (&Other==&A || Other.Code<0) continue;
						// Join a queue at the lights, but not one whose driver faces the other way.
						if (Avoid(Other.Pos,Walk?35.f:Other.Model==3?460.f:245.f) && Other.Held && (Other.Forward|A.Forward)>.5) A.Held=true;
						if (!Walk && A.Junction.YieldsTo(Other.Junction))
							A.Desired=MRCity::ApproachSpeed(A.Junction.Distance-(A.Model==3?740.f:515.f),A.Desired);
					}
					if (!Walk)
					{
						for (const auto& Other:Walkers) if(Other.Code>=0) Avoid(Other.Pos+Other.Forward*Other.Speed*.5,65.f);
						ObeySignals(G,A);
						if (A.Held && !WasHeld) ++Stats.StopsAtRed;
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
			if (Fresh && !Walk)
			{
				// Cars appear already moving, so never closer to a red light than they could stop.
				ObeySignals(G,A);
				if (A.Held) {A.Code=-1;continue;}
			}
			if (Walk && !Fresh && A.Cross<0)
			{
				const FVector2D V(RiderVelocity), Way=V.GetSafeNormal(), D(A.Pos-Rider);
				const float Off=float(D.X*Way.Y-D.Y*Way.X);
				const float Step=FMath::Abs(Rider.Z-A.Pos.Z)>300?0.f:MRCity::StepAside(float(D|Way),Off,float(V.Size()));
				if (Step>0 && A.Startled<=0)
				{
					// Away from the rider, but never more than a small step towards the road.
					const FVector2D Left(A.Forward.Y,-A.Forward.X);
					const bool Outside=-(D|Left)*A.Side>0;
					A.Dodge=Outside?-35.f:Step;
					++Stats.SteppedAside;
				}
				if (Step>0) A.Startled=1.1f;
				else if ((A.Startled-=Elapsed)<=0) { A.Startled=0; A.Dodge=0; }
				if (RiderDown && D.SizeSquared()<FMath::Square(1400.))
				{
					A.Desired=0; A.Waiting=0; A.Think=.05f;
					A.Forward=FMath::VInterpTo(A.Forward,FVector(-D.GetSafeNormal(),0),Elapsed,5.f).GetSafeNormal();
					A.Speed=0;
					if (A.Gazing<=0) ++Stats.Watching; // counted once each time
					A.Gazing=1.f;
					Draw(A,true);
					continue;
				}
			}
			const float Speed=FMath::Min(Cruise,A.Desired);
			A.Waiting=Speed==0 && !A.Held?A.Waiting+Elapsed:0;
			if (A.Waiting>9) {A.Code=-1;continue;}
			A.Speed=Fresh?Speed:FMath::FInterpConstantTo(A.Speed,Speed,Elapsed,Speed==0?1500.f:Speed<A.Speed?900.f:265.f); // brake harder than ApproachSpeed plans for
			if (!A.Turning) A.Along+=Elapsed*A.Speed;
			A.Clock+=Elapsed*A.Speed;
			if (Walk)
			{
				A.Gazing=FMath::Max(0.f,A.Gazing-Elapsed);
				if (A.Speed>30) { Stats.WalkCm+=Elapsed*A.Speed; Stats.WalkSeconds+=Elapsed; }
			}
			bool Placed=false;
			for (int Hop=0;Hop<10;++Hop)
			{
				const auto& E=G.Edges[A.Code/2];
				const int Step=(A.Code&1)?1:-1;
				const int Next=A.Segment+Step;
				if (Next<0 || Next>=E.Num)
				{
					const int32 Pick=A.Next[0];
					if (Pick<0) break;
					A.Code=Pick;
					PlanAhead(G,A,Walk,true);
					A.Segment=(Pick&1)?0:G.Edges[Pick/2].Num-1;
					continue;
				}
				const FVector2D P(G.Points[E.First+A.Segment]),D=FVector2D(G.Points[E.First+Next])-P;
				const float Len=D.Size();
				if (A.Along>=Len || Len<1) {A.Along=FMath::Max(0.f,A.Along-Len);A.Segment=Next;continue;}
				const FVector2D Dir=D/Len;
				const MRCity::FRoad SegmentRoad{E.Flags};
				float Offset=(SegmentRoad.Offset(Walk)+A.Dodge)*A.Side;
				if (!Walk && !Lane(G,A.Code,A.Model==3,Offset)) break;
				if (!Walk && SegmentRoad.Motorway())
				{
					// Keep to one lane, and drift across when the number of lanes changes.
					Offset=SegmentRoad.MotorwayLane(A.Lane);
					if (!Fresh) Offset=FMath::FInterpConstantTo(A.Lateral,Offset,Elapsed,220.f);
				}
				A.Lateral=Offset;
				FVector2D XY=P+Dir*A.Along+FVector2D(Dir.Y,-Dir.X)*Offset;
				FVector Heading(Dir,0);
				if (Walk && !Fresh)
				{
					const FVector2D Gap=XY-FVector2D(A.Pos);
					const double Budget=FMath::Max(A.Speed,A.Startled>0?330.f:0.f)*Elapsed;
					A.Turning=Gap.SizeSquared()>FMath::Square(Budget+.1);
					if (A.Turning)
					{
						Heading=FVector(Gap.GetSafeNormal(),0);
						XY=FVector2D(A.Pos)+FVector2D(Heading)*Budget;
					}
				}
				const double Dist=FVector2D::Distance(XY,FVector2D(View));
				if (Dist>18500 || (Fresh && Dist<3800)) break;
				float Ground=0;
				if (!World->GetGroundHeight(XY.X,XY.Y,Ground)) break;
				{
					// The same rules as the road itself (Ribbon and Bed in MRGeoWorld.cpp).
					const float* Z0=G.DeckZ.Find(E.First+A.Segment);
					const float* Z1=G.DeckZ.Find(E.First+Next);
					const FVector2D Mid=P+Dir*A.Along;
					float Centre=Ground;
					World->GetGroundHeight(Mid.X,Mid.Y,Centre);
					if (!Walk && !SegmentRoad.Sunk() && (SegmentRoad.Kind()<=3 || SegmentRoad.Motorway())) Ground=FMath::Max(Ground,Centre-float(FVector2D::Distance(XY,Mid))*(SegmentRoad.Motorway()?.05f:.12f));
					if (Z0 && Z1)
					{
						float Deck=FMath::Lerp(*Z0,*Z1,A.Along/Len);
						if (!SegmentRoad.Sunk()) Deck=FMath::Max(Deck,Centre);
						Ground=MRDeckSurface(Deck,Centre,Ground);
					}
				}
				if (!Walk && (SegmentRoad.Kind()<=3 || SegmentRoad.Motorway()) && Dist<12000)
				{
					// Where roads meet or lie on a slope the surface is no plain matter: drive on what is there.
					FHitResult Top;
					if (World->GetWorld()->LineTraceSingleByObjectType(Top,FVector(XY,Ground+210),FVector(XY,Ground-210),FCollisionObjectQueryParams(ECC_WorldStatic)) && Top.ImpactNormal.Z>.85) Ground=float(Top.ImpactPoint.Z)-12;
				}
				A.Far=Dist>(A.Far?8500.:10000.);
				A.Pos=FVector(XY,Ground+5);
				if (Fresh && List.ContainsByPredicate([&](const FAgent& Other){
					return &A!=&Other && Other.Code>=0 && FVector::DistSquared(A.Pos,Other.Pos)<
						FMath::Square(Walk?105.:A.Model==3 || Other.Model==3?950.:535.);
				})) break;
				if(!World->IsGroundReadyAt(A.Pos)) break;
				A.Forward=Fresh?Heading:FMath::VInterpTo(A.Forward,Heading,Elapsed,12.f).GetSafeNormal();
				if (A.Forward.IsNearlyZero()) A.Forward=Heading;
				Placed=true;break;
			}
			if (!Placed) {A.Code=-1;continue;}
			if (Walk) { if (!A.Turning) ConsiderCrossing(G,A); }
			else if (!Fresh) AuditStops(G,A,WasCode,WasS);
			Draw(A,Walk);
		}
	}
};

AMRGeoWorld::FCityStats AMRGeoWorld::GetCityStats() const
{
	return City?City->Stats:FCityStats{};
}

#if WITH_EDITOR
TArray<AMRGeoWorld::FCityCar> AMRGeoWorld::GetCityCars() const
{
	TArray<FCityCar> Out;
	const auto Graph=FMRRouteGraph::Get();
	if (City && Graph) for (const auto& A:City->Cars)
	{
		if (A.Code<0) continue;
		const auto& E=Graph->Edges[A.Code/2];
		Out.Add({A.Pos,A.Forward,A.Speed,E.Motorway() && MRCity::FRoad{E.Flags}.Width()>=1000,A.Model==3,(E.Flags&1) && !(A.Code&1),A.Lane});
	}
	return Out;
}
#endif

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
		City->LoadLanes(*Graph);
		City->LoadPlatforms();
	}
	City->Elapsed+=Dt;
	if (City->Elapsed<.05f) return;
	const FVector View=GetViewLocation();
	City->Now=GetWorld()->GetTimeSeconds();
	if (!City->Signals)
	{
		// Only use stop lines made for this exact road graph.
		const auto Loaded_=FMRSignals::Get();
		if (Loaded_ && Loaded_->GraphPoints==uint32(Graph->Points.Num()) && Loaded_->GraphEdges==uint32(Graph->Edges.Num())) City->Signals=Loaded_;
	}
	City->Rider=View;
	const auto* Ride=PC->GetVehicle();
	City->RiderVelocity=Ride?Ride->GetActorForwardVector()*Ride->GetSpeedMps()*100.:FVector::ZeroVector;
	const bool Solo=PC->CanPlaySolo();
	City->RiderDown=Ride && Ride->GetSimState().bCrashed;
#if WITH_EDITOR
	// Scripted check: an imaginary rider comes up behind each walker in turn at 9 m/s.
	static const bool bProbe=FParse::Param(FCommandLine::Get(),TEXT("MRPedestrianProbe"));
	if (bProbe && City->Walkers.Num())
	{
		const auto& W=City->Walkers[int32(City->Now/3)%City->Walkers.Num()];
		if (W.Code>=0 && W.Cross<0) { City->Rider=W.Pos-W.Forward*500+FVector(W.Forward.Y,-W.Forward.X,0)*40; City->RiderVelocity=W.Forward*900; }
	}
	// Scripted check: for five seconds in every ten, that rider has crashed beside a walker.
	static const bool bCrashProbe=FParse::Param(FCommandLine::Get(),TEXT("MRCrashProbe"));
	if (bCrashProbe && City->Walkers.Num() && FMath::Fmod(City->Now,10.)<5)
	{
		const auto& W=City->Walkers[int32(City->Now/10)%City->Walkers.Num()];
		if (W.Code>=0) { City->Rider=W.Pos+W.Forward*600; City->RiderVelocity=FVector::ZeroVector; City->RiderDown=true; }
	}
#endif
	const auto* Env=AMRWorldEnvironment::Get(this);
	City->Rain=Env?FMath::Clamp(Env->RainLevel(),0.f,1.f):0.f;
	City->RunTrams(this,View,Solo?FMath::Clamp(Profile->TramFrequency,0,3):0);
	City->Update(this,*Graph,View,Solo && !PC->TrafficHidden()?FMath::Clamp(Profile->TrafficPercent,0,100)*24/100:0,false);
	City->Update(this,*Graph,View,Solo?FMath::Clamp(Profile->PedestrianPercent,0,100)*40/100:0,true);
	City->Stats.Waiting=Solo?City->WaitingPassengers(this,View,FMath::Clamp(Profile->PedestrianPercent,0,100)):0;
	City->Flush();
	int32 Queue=0;
	for (const auto& A:City->Cars) Queue+=A.Code>=0 && A.Held && A.Speed<30;
	City->Stats.MaxQueue=FMath::Max(City->Stats.MaxQueue,Queue);
	City->Report+=City->Elapsed;
	if (City->Report>=5)
	{
		const auto Counts=ActiveCityCounts();
		UE_LOG(LogTemp,Display,TEXT("City pool: %d cars, %d pedestrians"),Counts.X,Counts.Y);
		const auto& S=City->Stats;
		UE_LOG(LogTemp,Display,TEXT("City signals: %d stops at red, %d run, %d passed on green, %d crossed, %d unsafe, most held at once %d, %d heads lit, %d waits for a clear exit, %d stepped aside, %d on platforms"),
			S.StopsAtRed,S.RedLightsRun,S.PassedOnGreen,S.Crossed,S.UnsafeCrossings,S.MaxQueue,LitHeads,S.BoxWaits,S.SteppedAside,S.Waiting);
		UE_LOG(LogTemp,Display,TEXT("City people: %d stopped to look, walking at %.2f m/s, rain %.2f"),S.Watching,S.WalkSeconds>0?S.WalkCm/S.WalkSeconds/100:0,City->Rain);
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
