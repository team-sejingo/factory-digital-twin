#include "TwinOrderSubsystem.h"
#include "TwinPalette.h"

FString UTwinOrderSubsystem::Name(ETwinCarModel Model,bool Local)
{
    return Model==ETwinCarModel::Suv ? TEXT("SUV") : Local ? TEXT("세단") : TEXT("SEDAN");
}
FString UTwinOrderSubsystem::Name(ETwinCarColor Color,bool Local)
{
    static const TCHAR* Codes[]={TEXT("RED"),TEXT("BLUE"),TEXT("WHITE"),TEXT("BLACK")};
    static const TCHAR* Labels[]={TEXT("빨강"),TEXT("파랑"),TEXT("흰색"),TEXT("검정")};
    return (Local?Labels:Codes)[int32(Color)];
}
FLinearColor UTwinOrderSubsystem::Paint(ETwinCarColor Color)
{
    static const TCHAR* Colors[]={TEXT("B93A3A"),TEXT("5F8FE0"),TEXT("FFFFFF"),TEXT("2B2F36")};
    return TwinPalette::Hex(Colors[int32(Color)]);
}
void UTwinOrderSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
    Running.Add({TEXT("O-003"),ETwinCarModel::Suv,ETwinCarColor::Blue,ETwinOrderState::Running,TEXT("BODY-001"),4});
    Waiting.Add({TEXT("O-004"),ETwinCarModel::Sedan,ETwinCarColor::White,ETwinOrderState::Waiting,{},0});
    Waiting.Add({TEXT("O-005"),ETwinCarModel::Suv,ETwinCarColor::Red,ETwinOrderState::Waiting,{},0});
    UE_LOG(LogTemp,Display,TEXT("[TwinOrder] 가짜 주문 데이터 사용 중"));
}
bool UTwinOrderSubsystem::CanRegister(FText& OutReason) const
{
    OutReason=FText::GetEmpty();
    return true;
}
FString UTwinOrderSubsystem::RegisterOrder(ETwinCarModel Model,ETwinCarColor Color)
{
    FText Reason;
    if(!CanRegister(Reason)) return {};
    FString Id=FString::Printf(TEXT("O-%03d"),NextId++);
    Waiting.Add({Id,Model,Color,ETwinOrderState::Waiting,{},0});
    OnOrdersChanged.Broadcast();
    return Id;
}
bool UTwinOrderSubsystem::CancelOrder(const FString& OrderId)
{
    if(!Waiting.RemoveAll([&](const FTwinOrder& O){return O.OrderId==OrderId;})) return false;
    OnOrdersChanged.Broadcast();
    return true;
}
