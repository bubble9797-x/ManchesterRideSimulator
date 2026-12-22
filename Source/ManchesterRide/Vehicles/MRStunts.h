#pragma once
#include "MRRiderBuilder.h"

namespace MRStunts
{
enum class EFit { All, Seat, Light, Deck, Dirt, Air };
struct FDef { const TCHAR* Label; int Points; EFit Fit = EFit::All; };
// Stable wire IDs. Append only.
inline constexpr FDef List[] = {
 {TEXT("Cancel"),0}, {TEXT("One hand"),40}, {TEXT("No hands"),65}, {TEXT("Knee knock"),60},
 {TEXT("Seat stand"),110,EFit::Seat}, {TEXT("Bar stand"),150}, {TEXT("Superman"),135,EFit::Seat},
 {TEXT("Star stand"),120,EFit::Seat}, {TEXT("Seat salute"),100,EFit::Seat}, {TEXT("Super split"),155,EFit::Seat},
 {TEXT("Double reach"),145,EFit::Seat}, {TEXT("Side saddle"),75,EFit::Seat}, {TEXT("Reverse side"),75,EFit::Seat},
 {TEXT("Can-can"),85}, {TEXT("Mirror can"),85}, {TEXT("Nac-nac"),95},
 {TEXT("Heel click"),105}, {TEXT("Barspin"),120,EFit::Light}, {TEXT("Tailwhip"),155,EFit::Light},
 {TEXT("Tabletop"),105,EFit::Air}, {TEXT("Orbit 360"),150,EFit::Air}, {TEXT("Wave"),35},
 {TEXT("Victory"),55}, {TEXT("Wings"),65}, {TEXT("Deck glide"),90,EFit::Deck},
 {TEXT("Dirt hang"),105,EFit::Dirt}, {TEXT("Left salute"),40}, {TEXT("Sky kick"),85},
 {TEXT("Tuck"),60}, {TEXT("Scissor"),95}, {TEXT("Cross salute"),70}
};
inline const TCHAR* FitText(EFit F)
{
 switch(F){
 case EFit::Seat:return TEXT("Seated bikes");
 case EFit::Light:return TEXT("BMX / scooter, airborne");
 case EFit::Deck:return TEXT("E-scooter");
 case EFit::Dirt:return TEXT("Dirt / e-bike / MTB / DH");
 case EFit::Air:return TEXT("All, airborne");
 default:return TEXT("All");
 }
}
inline bool Available(int Id, MRSim::EVehicleCategory C, bool Air)
{
 using E = MRSim::EVehicleCategory;
 if (Id<0 || Id>=int(UE_ARRAY_COUNT(List))) return false;
 switch(List[Id].Fit){
 case EFit::Seat:return C!=E::EScooter;
 case EFit::Light:return Air && (C==E::BMX || C==E::EScooter);
 case EFit::Deck:return C==E::EScooter;
 case EFit::Dirt:return C==E::DirtBike || C==E::EBike || C==E::MountainBike || C==E::DownhillBike;
 case EFit::Air:return Air;
 default:return true;
 }
}

inline void Pose(FMRRiderTargets& T,int Id,float W,float Time,float H,FVector Seat,FVector Bars)
{
 if (!Id || W<=0) return;
 FMRRiderTargets A=T;
 auto D=[H](double X,double Y,double Z){return FVector(X,Y,Z)*(H/178.f);};
 const FVector Hip=T.Hip;
 const float Wave=FMath::Sin(Time*7);
 auto Lean=[&](float Angle){A.PoseLean=Angle; A.PoseWeight=1;};
 switch(Id){
 case 1:A.Grip[1]=Hip+D(20,72,50);break;
 case 2:A.Grip[0]=Hip+D(25,-45,90);A.Grip[1]=Hip+D(25,45,90);break;
 case 3:A.KneeOut=-.25f;A.FootBall[0]+=D(0,-22,13);A.FootBall[1]+=D(0,22,13);break;
 case 4:case 5:case 7:case 8:{
  const FVector Base=Id==5?Bars:Seat;
  A.Hip=Base+D(-10,0,91); Lean(.04f);
  for(int I=0;I<2;++I){
   int Side=2*I-1;
   A.FootBall[I]=Base+D(0,Side*(Id==5?19:7),3);
   A.Grip[I]=A.Hip+D(6,Side*(Id==7?54:22),Id==7?89:2);
  }
  if(Id==8) A.Grip[1]=A.Hip+D(8,23,108);
  break;}
 case 6:case 9:case 10:
  Lean(1.57f); A.Hip=Seat+D(-51,0,54); A.HeadPitch=-.48f;
  A.Grip[0]=Seat+D(0,-7,2); A.Grip[1]=Seat+D(57,17,55);
  if(Id==10) A.Grip[1]=Seat+D(0,7,2);
  for(int I=0;I<2;++I) A.FootBall[I]=A.Hip+D(Id==9?-74:-91,(2*I-1)*(Id==9?47:11),-6);
  break;
 case 11:case 12:{
  int S=Id==11?1:-1;
  A.Hip=Seat+D(0,13*S,9);
  A.FootBall[0]=A.Hip+D(28,43*S,-59);A.FootBall[1]=A.Hip+D(1,52*S,-58);break;}
 case 13:case 14:A.Hip.Z+=H*.14f; A.FootBall[Id-13]=Hip+D(25,Id==13?69:-69,14);break;
 case 15:A.Hip.Z+=H*.12f;A.FootBall[1]=Hip+D(-61,-46,12);break;
 case 16:A.Hip.Z+=H*.17f; A.KneeOut=1.2f;for(int I=0;I<2;++I) A.FootBall[I]=Hip+D(64,I?6:-6,62);break;
 case 17:for(int I=0;I<2;++I) A.Grip[I]=Bars+D(0,I?39:-39,24);break;
 case 18:A.Hip=Bars+D(-20,0,47);for(int I=0;I<2;++I) A.FootBall[I]=Bars+D(-57,I?31:-31,8);break;
 case 19:A.BodyRoll=-.65f; A.Hip+=D(0,-27,17);break;
 case 20:A.TorsoBias=.4f;A.KneeOut=.65f;break;
 case 21:A.Grip[1]=Hip+D(22,36+Wave*19,94);break;
 case 22:A.Grip[0]=Hip+D(18,-20,103);A.Grip[1]=Hip+D(18,20,103);break;
 case 23:for(int I=0;I<2;++I) A.Grip[I]=Hip+D(6,I?74:-74,43);break;
 case 24:A.FootBall[1]=Hip+D(-76,23,-28);A.Grip[1]=Hip+D(-29,47,57);break;
 case 25:A.Hip=Seat+D(-10,-45,-7);A.BodyRoll=.55f; A.FootBall[0]=A.Hip+D(-49,-27,-42);A.FootBall[1]=Seat+D(-22,-29,-58);break;
 case 26:A.Grip[0]=Hip+D(24,-16,106);break;
 case 27:A.FootBall[1]=Hip+D(3,68,50);A.Hip.Z+=H*.13f;break;
 case 28:Lean(1.05f);A.Hip+=D(-13,0,12);A.KneeOut=.9f;break;
 case 29:A.Hip.Z+=H*.2f;A.FootBall[0]=Hip+D(-57,-26,-16);A.FootBall[1]=Hip+D(55,27,-19);break;
 case 30:A.Grip[0]=Hip+D(29,24,63);A.Grip[1]=Hip+D(29,-24,63);break;
 }
 T.PoseWeight=A.PoseWeight*W;T.PoseLean=A.PoseLean;
 T.Hip=FMath::Lerp(Hip,A.Hip,W); T.HeadHint+=T.Hip-Hip;
 T.HeadPitch=FMath::Lerp(T.HeadPitch,A.HeadPitch,W);
 T.BodyRoll=FMath::Lerp(T.BodyRoll,A.BodyRoll,W);
 T.TorsoBias=FMath::Lerp(T.TorsoBias,A.TorsoBias,W);
 T.KneeOut=FMath::Lerp(T.KneeOut,A.KneeOut,W);
 for(int I=0;I<2;++I){
  T.Grip[I]=FMath::Lerp(T.Grip[I],A.Grip[I],W);
  T.FootBall[I]=FMath::Lerp(T.FootBall[I],A.FootBall[I],W);
  T.FootPitch[I]*=1-W;
 }
}
}
