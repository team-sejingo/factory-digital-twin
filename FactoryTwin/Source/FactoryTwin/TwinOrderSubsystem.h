#pragma once
#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "TwinOrderSubsystem.generated.h"

enum class ETwinCarModel : uint8 { Suv, Sedan };
enum class ETwinCarColor : uint8 { Red, Blue, White, Black };
enum class ETwinOrderState : uint8 { Waiting, Running };
struct FTwinOrder
{
    FString OrderId;
    ETwinCarModel Model;
    ETwinCarColor Color;
    ETwinOrderState State;
    FString BodyId;
    int32 Completed;
};

UCLASS()
class FACTORYTWIN_API UTwinOrderSubsystem : public UGameInstanceSubsystem
{
    GENERATED_BODY()
public:
    void Initialize(FSubsystemCollectionBase& Collection) override;
    FString RegisterOrder(ETwinCarModel Model, ETwinCarColor Color);
    bool CancelOrder(const FString& OrderId);
    bool CanRegister(FText& OutReason) const;
    const TArray<FTwinOrder>& GetRunning() const { return Running; }
    const TArray<FTwinOrder>& GetWaiting() const { return Waiting; }
    FSimpleMulticastDelegate OnOrdersChanged;
    static FString Name(ETwinCarModel Model, bool Local);
    static FString Name(ETwinCarColor Color, bool Local);
    static FLinearColor Paint(ETwinCarColor Color);
private:
    TArray<FTwinOrder> Running, Waiting;
    int32 NextId = 6;
};
