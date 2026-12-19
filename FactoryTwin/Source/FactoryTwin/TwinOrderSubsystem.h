#pragma once
#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Containers/Ticker.h"
#include "HttpFwd.h"
#include "FactoryTypes.h"
#include "TwinOrderSubsystem.generated.h"

enum class ETwinCarModel : uint8 { Suv, Sedan };
enum class ETwinCarColor : uint8 { Red, Blue, White, Black };
enum class ETwinOrderState : uint8 { Waiting, Running, Done };
struct FTwinOrder
{
    int32 No = 0;                                        // Spring 주문 번호 (3)
    FString OrderId;                                     // 화면에 쓰는 번호 (O-003)
    ETwinCarModel Model = ETwinCarModel::Suv;
    ETwinCarColor Color = ETwinCarColor::Red;
    ETwinOrderState State = ETwinOrderState::Waiting;
    FString BodyId;
    int32 Completed = 0;                                 // 끝낸 칸 수 (출발 1 ~ 검사 6)
    EInspectionResult Result = EInspectionResult::None;  // 마지막 검사 결과
    FString Note;                                        // 결과와 이유 한 줄. 없으면 빈 글자
    double Pos = 0.0;                                    // 생산 순서. 작을수록 먼저
    FString Key() const;                                 // 화면에 보이는 값이 바뀌었는지 비교용
};

// 주문 요청의 결과. bRegistered = 새 주문이 등록됨
DECLARE_MULTICAST_DELEGATE_TwoParams(FOnTwinOrderNotice, bool /*bRegistered*/, const FString& /*Text*/);

// 생산 주문: Spring의 POST /orders, GET /orders, POST /orders/{번호}/cancel 을 부른다.
// - 주소는 FactoryApiSubsystem의 BaseUrl을 같이 쓴다 (DefaultGame.ini)
// - 그쪽 bEnabled가 False면 서버 없이 화면만 보는 가짜 주문을 쓴다
// - 취소됐는지는 엣지가 정하므로, 요청한 뒤 목록에서 결과를 확인한다
UCLASS()
class FACTORYTWIN_API UTwinOrderSubsystem : public UGameInstanceSubsystem
{
    GENERATED_BODY()
public:
    void Initialize(FSubsystemCollectionBase& Collection) override;
    void Deinitialize() override;
    void RegisterOrder(ETwinCarModel Model, ETwinCarColor Color);
    void CancelOrder(const FString& OrderId);
    bool CanRegister(FText& OutReason) const;
    const TArray<FTwinOrder>& GetRunning() const { return Running; }
    const TArray<FTwinOrder>& GetWaiting() const { return Waiting; }
    const TArray<FTwinOrder>& GetDone() const { return Done; }   // 최근에 끝난 것이 앞
    FSimpleMulticastDelegate OnOrdersChanged;
    FOnTwinOrderNotice OnNotice;
    static FString Name(ETwinCarModel Model, bool Local);
    static FString Name(ETwinCarColor Color, bool Local);
    static FLinearColor Paint(ETwinCarColor Color);
    static bool ParseCar(const FString& Type, const FString& PaintName, ETwinCarModel& OutModel, ETwinCarColor& OutColor);
    // "FRONT_WHEEL_BROKEN" → "앞바퀴 깨짐". 여러 개는 쉼표로 잇는다
    static FString ReasonText(const TArray<FString>& Codes);
private:
    TArray<FTwinOrder> Running, Waiting, Done;
    TSet<int32> Canceling;            // 취소를 요청하고 엣지의 답을 기다리는 주문
    FString BaseUrl;
    bool bLocal = false;              // 서버 없이 가짜 주문
    bool bSending = false;            // 등록 요청의 답을 기다리는 중
    bool bConnected = false;          // 최근에 주문 목록을 받았나
    double NextPollSeconds = 0.0;
    double LastListSeconds = 0.0;
    int32 NextLocalId = 6;
    FString LastKey;
    FHttpRequestPtr ListRequest;
    FTSTicker::FDelegateHandle TickerHandle;

    bool Tick(float DeltaTime);
    void RequestList();
    void HandleList(FHttpRequestPtr Request, FHttpResponsePtr Response, bool bOk);
    void HandleRegistered(FHttpRequestPtr Request, FHttpResponsePtr Response, bool bOk);
    void HandleCanceled(FHttpRequestPtr Request, FHttpResponsePtr Response, bool bOk, int32 No);
    bool ParseList(const FString& Body);
    void BroadcastIfChanged();
    void SetConnected(bool bNow);
};
