#include "TwinOrderSubsystem.h"
#include "TwinPalette.h"
#include "FactoryApiSubsystem.h"
#include "FactoryStateSubsystem.h"
#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Engine/GameInstance.h"

namespace
{
    constexpr double ListPollSeconds = 1.0;
    constexpr double ListLostSeconds = 3.0;
    constexpr float SendTimeoutSeconds = 3.0f;
    constexpr int32 MaxDone = 5;

    FString MakeOrderId(int32 No) { return FString::Printf(TEXT("O-%03d"), No); }

    TSharedPtr<FJsonObject> ReadJson(const FHttpResponsePtr& Response)
    {
        TSharedPtr<FJsonObject> Root;
        if (Response.IsValid())
        {
            const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Response->GetContentAsString());
            FJsonSerializer::Deserialize(Reader, Root);
        }
        return Root;
    }

    TSharedRef<IHttpRequest, ESPMode::ThreadSafe> MakePost(const FString& Url, const FString& Content)
    {
        TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = FHttpModule::Get().CreateRequest();
        Request->SetURL(Url);
        Request->SetVerb(TEXT("POST"));
        Request->SetHeader(TEXT("Content-Type"), TEXT("application/json"));
        Request->SetContentAsString(Content);
        Request->SetTimeout(SendTimeoutSeconds);
        return Request;
    }

    FTwinOrder LocalOrder(int32 No, ETwinCarModel Model, ETwinCarColor Color)
    {
        FTwinOrder Order;
        Order.No = No;
        Order.OrderId = MakeOrderId(No);
        Order.Model = Model;
        Order.Color = Color;
        Order.Pos = No;
        return Order;
    }
}

// ---------------- 이름 ----------------

FString FTwinOrder::Key() const
{
    return FString::Printf(TEXT("%d|%d|%d|%d|%s|%d|%d|%s;"), No, int32(Model), int32(Color), int32(State),
        *BodyId, Completed, int32(Result), *Note);
}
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
bool UTwinOrderSubsystem::ParseCar(const FString& Type, const FString& PaintName, ETwinCarModel& OutModel, ETwinCarColor& OutColor)
{
    bool bModel = false;
    bool bColor = false;
    for (ETwinCarModel M : {ETwinCarModel::Suv, ETwinCarModel::Sedan})
    {
        if (Type.Equals(Name(M, false), ESearchCase::IgnoreCase)) { OutModel = M; bModel = true; }
    }
    for (ETwinCarColor C : {ETwinCarColor::Red, ETwinCarColor::Blue, ETwinCarColor::White, ETwinCarColor::Black})
    {
        if (PaintName.Equals(Name(C, false), ESearchCase::IgnoreCase)) { OutColor = C; bColor = true; }
    }
    return bModel && bColor;
}
FString UTwinOrderSubsystem::ReasonText(const TArray<FString>& Codes)
{
    // 엣지 judge.py, edge.py 가 내는 이유. 모르는 글자는 그대로 보여 준다
    static const TMap<FString, FString> Known = {
        {TEXT("TYPE_MISMATCH"), TEXT("차종 다름")}, {TEXT("COLOR_MISMATCH"), TEXT("색 다름")},
        {TEXT("FRONT_WHEEL_BROKEN"), TEXT("앞바퀴 깨짐")}, {TEXT("REAR_WHEEL_BROKEN"), TEXT("뒷바퀴 깨짐")}, {TEXT("MIRROR_BROKEN"), TEXT("미러 깨짐")},
        {TEXT("FRONT_WHEEL_MISSING"), TEXT("앞바퀴 없음")}, {TEXT("REAR_WHEEL_MISSING"), TEXT("뒷바퀴 없음")}, {TEXT("MIRROR_MISSING"), TEXT("미러 없음")},
        {TEXT("FRONT_WHEEL_LOW_SCORE"), TEXT("앞바퀴 점수 낮음")}, {TEXT("REAR_WHEEL_LOW_SCORE"), TEXT("뒷바퀴 점수 낮음")}, {TEXT("MIRROR_LOW_SCORE"), TEXT("미러 점수 낮음")},
        {TEXT("TYPE_LOW_SCORE"), TEXT("차종 점수 낮음")}, {TEXT("COLOR_LOW_SCORE"), TEXT("색 점수 낮음")},
        {TEXT("TYPE_NOT_SEEN"), TEXT("차를 못 찾음")}, {TEXT("COLOR_NOT_SEEN"), TEXT("색을 못 봄")},
        {TEXT("CAMERA_FAIL"), TEXT("카메라 오류")}, {TEXT("NO_RESULT"), TEXT("검사 Pi 응답 없음")}, {TEXT("INSPECT_FAIL"), TEXT("검사 프로그램 오류")},
        {TEXT("E20"), TEXT("AGV 선 이탈")}, {TEXT("NO_JUDGE"), TEXT("검사 못 함")}, {TEXT("INSP_SKIPPED"), TEXT("검사 칸을 지나침")},
    };
    TArray<FString> Texts;
    for (const FString& Code : Codes)
    {
        const FString* Found = Known.Find(Code);
        Texts.Add(Found ? *Found : Code);
    }
    return FString::Join(Texts, TEXT(", "));
}

// ---------------- 생명 주기 ----------------

void UTwinOrderSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
    Collection.InitializeDependency<UFactoryStateSubsystem>();
    Collection.InitializeDependency<UFactoryApiSubsystem>();
    Super::Initialize(Collection);

    const UFactoryApiSubsystem* Api = GetGameInstance()->GetSubsystem<UFactoryApiSubsystem>();
    bLocal = !Api || !Api->IsEnabled();
    if (bLocal)
    {
        FTwinOrder Order = LocalOrder(3, ETwinCarModel::Suv, ETwinCarColor::Blue);
        Order.State = ETwinOrderState::Running;
        Order.BodyId = TEXT("BODY-001");
        Order.Completed = 4;
        Running.Add(Order);
        Waiting.Add(LocalOrder(4, ETwinCarModel::Sedan, ETwinCarColor::White));
        Waiting.Add(LocalOrder(5, ETwinCarModel::Suv, ETwinCarColor::Red));
        UE_LOG(LogTemp,Display,TEXT("[TwinOrder] 가짜 주문 데이터 사용 중"));
        return;
    }

    BaseUrl = Api->BaseUrl;
    BaseUrl.RemoveFromEnd(TEXT("/"));
    TickerHandle = FTSTicker::GetCoreTicker().AddTicker(
        FTickerDelegate::CreateUObject(this, &UTwinOrderSubsystem::Tick), 0.1f);
    UE_LOG(LogTemp,Display,TEXT("[TwinOrder] %s/orders 로 주문을 주고받습니다"),*BaseUrl);
}

void UTwinOrderSubsystem::Deinitialize()
{
    FTSTicker::RemoveTicker(TickerHandle);
    if (ListRequest.IsValid())
    {
        ListRequest->OnProcessRequestComplete().Unbind();
        ListRequest->CancelRequest();
        ListRequest.Reset();
    }
    Super::Deinitialize();
}

bool UTwinOrderSubsystem::Tick(float DeltaTime)
{
    const double Now = FPlatformTime::Seconds();
    if (!ListRequest.IsValid() && Now >= NextPollSeconds)
    {
        RequestList();
    }
    if (bConnected && Now - LastListSeconds >= ListLostSeconds)
    {
        SetConnected(false);
    }
    return true;
}

void UTwinOrderSubsystem::SetConnected(bool bNow)
{
    if (bConnected == bNow) return;
    bConnected = bNow;
    if (bNow) { UE_LOG(LogTemp,Display,TEXT("[TwinOrder] 주문 목록 받는 중")); }
    else      { UE_LOG(LogTemp,Warning,TEXT("[TwinOrder] 주문 서버 끊김")); }
    OnOrdersChanged.Broadcast();      // 등록 버튼을 켜고 끄려고
}

// ---------------- 목록 ----------------

void UTwinOrderSubsystem::RequestList()
{
    NextPollSeconds = FPlatformTime::Seconds() + ListPollSeconds;
    TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = FHttpModule::Get().CreateRequest();
    Request->SetURL(BaseUrl + TEXT("/orders"));
    Request->SetVerb(TEXT("GET"));
    Request->SetTimeout(2.0f);
    Request->OnProcessRequestComplete().BindUObject(this, &UTwinOrderSubsystem::HandleList);
    if (Request->ProcessRequest())
    {
        ListRequest = Request;
    }
}

void UTwinOrderSubsystem::HandleList(FHttpRequestPtr Request, FHttpResponsePtr Response, bool bOk)
{
    ListRequest.Reset();
    if (!bOk || !Response.IsValid() || !EHttpResponseCodes::IsOk(Response->GetResponseCode())
        || !ParseList(Response->GetContentAsString()))
    {
        return;      // 마지막 목록은 그대로 두고, 3초가 지나면 끊김으로 본다
    }
    LastListSeconds = FPlatformTime::Seconds();
    SetConnected(true);
    BroadcastIfChanged();
}

bool UTwinOrderSubsystem::ParseList(const FString& Body)
{
    TSharedPtr<FJsonObject> Root;
    const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Body);
    const TArray<TSharedPtr<FJsonValue>>* List = nullptr;
    if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid() || !Root->TryGetArrayField(TEXT("orders"), List))
    {
        return false;
    }

    const UFactoryStateSubsystem* Store = GetGameInstance()->GetSubsystem<UFactoryStateSubsystem>();
    Running.Reset();
    Waiting.Reset();
    Done.Reset();
    TArray<FString> Notices;
    for (const TSharedPtr<FJsonValue>& Value : *List)
    {
        const TSharedPtr<FJsonObject>* Object = nullptr;
        if (!Value.IsValid() || !Value->TryGetObject(Object)) continue;
        const TSharedPtr<FJsonObject>& Json = *Object;

        FTwinOrder Order;
        FString Type, PaintName, St, Result, Why;
        double Number = 0.0;
        if (!Json->TryGetNumberField(TEXT("id"), Number)) continue;
        Order.No = static_cast<int32>(Number);
        Order.OrderId = MakeOrderId(Order.No);
        Order.Pos = Json->TryGetNumberField(TEXT("pos"), Number) ? Number : Order.No;
        Json->TryGetStringField(TEXT("type"), Type);
        Json->TryGetStringField(TEXT("color"), PaintName);
        Json->TryGetStringField(TEXT("st"), St);
        Json->TryGetStringField(TEXT("body"), Order.BodyId);
        Json->TryGetStringField(TEXT("result"), Result);
        Json->TryGetStringField(TEXT("why"), Why);

        // 취소를 요청한 주문이 어떻게 됐나
        if (Canceling.Contains(Order.No) && St != TEXT("WAIT"))
        {
            Canceling.Remove(Order.No);
            Notices.Add(Order.OrderId + (St == TEXT("CANCELED") ? TEXT(" 주문을 취소했습니다")
                : TEXT(" 주문은 이미 투입되어 취소하지 못했습니다")));
        }
        if (St == TEXT("CANCELED") || !ParseCar(Type, PaintName, Order.Model, Order.Color)) continue;

        Order.Result = Result == TEXT("PASS") ? EInspectionResult::Ok
            : Result == TEXT("FAIL") ? EInspectionResult::Ng : EInspectionResult::None;
        TArray<FString> Codes;
        Json->TryGetStringArrayField(TEXT("reasons"), Codes);

        if (St == TEXT("RUN"))
        {
            // 어디까지 했는지와 방금 나온 검사 결과는 /state 의 차체에 있다
            Order.State = ETwinOrderState::Running;
            FBodyState Car;
            if (Store && Store->GetBodyState(FName(*Order.BodyId), Car))
            {
                static const TArray<FName> Stops = {TEXT("LOAD"), TEXT("P1"), TEXT("P2"), TEXT("P3"), TEXT("P4"), TEXT("INSP")};
                Order.Completed = Stops.IndexOfByKey(Car.LastDoneStationId) + 1;      // 없으면 -1 + 1 = 0
                Order.Result = Car.Result;
                Order.Note = Car.Result == EInspectionResult::Ok ? FString(TEXT("검사 합격"))
                    : Car.Result == EInspectionResult::Ng ? TEXT("검사 불합격 · ") + Car.Reasons
                    : Order.Completed >= 6 ? TEXT("검사 못 함 · ") + Car.Reasons : FString();
            }
            Running.Add(Order);
        }
        else if (St == TEXT("DONE"))
        {
            Order.State = ETwinOrderState::Done;
            Order.Note = TEXT("합격");
            Done.Add(Order);
        }
        else
        {
            if (Canceling.Contains(Order.No))                  Order.Note = TEXT("취소하는 중");
            else if (Order.Result == EInspectionResult::Ng)    Order.Note = TEXT("재생산 · 불합격: ") + ReasonText(Codes);
            else if (Why == TEXT("NO_JUDGE"))                  Order.Note = TEXT("다시 대기 · 검사 못 함: ") + ReasonText(Codes);
            else if (Why == TEXT("E20") || Why == TEXT("INSP_SKIPPED")) Order.Note = TEXT("다시 대기 · ") + ReasonText({Why});
            Waiting.Add(Order);
        }
    }
    Waiting.StableSort([](const FTwinOrder& A, const FTwinOrder& B) { return A.Pos < B.Pos; });
    Done.StableSort([](const FTwinOrder& A, const FTwinOrder& B) { return A.BodyId > B.BodyId; });
    if (Done.Num() > MaxDone) Done.SetNum(MaxDone);

    for (const FString& Text : Notices) OnNotice.Broadcast(false, Text);
    return true;
}

void UTwinOrderSubsystem::BroadcastIfChanged()
{
    FString Key;
    for (const TArray<FTwinOrder>* List : {&Running, &Waiting, &Done})
    {
        for (const FTwinOrder& Order : *List) Key += Order.Key();
        Key += TEXT("/");
    }
    if (Key == LastKey) return;
    LastKey = Key;
    OnOrdersChanged.Broadcast();
}

// ---------------- 등록 · 취소 ----------------

bool UTwinOrderSubsystem::CanRegister(FText& OutReason) const
{
    OutReason=FText::GetEmpty();
    if (bLocal) return true;
    if (!bConnected) { OutReason=FText::FromString(TEXT("주문 서버에 연결되지 않음")); return false; }
    if (bSending) { OutReason=FText::FromString(TEXT("등록하는 중")); return false; }
    return true;
}

void UTwinOrderSubsystem::RegisterOrder(ETwinCarModel Model,ETwinCarColor Color)
{
    FText Reason;
    if(!CanRegister(Reason)) return;
    if (bLocal)
    {
        const FTwinOrder Order = LocalOrder(NextLocalId++, Model, Color);
        Waiting.Add(Order);
        OnOrdersChanged.Broadcast();
        OnNotice.Broadcast(true, Order.OrderId + TEXT(" 주문을 등록했습니다"));
        return;
    }
    // 검사 AI·엣지와 같은 이름을 쓴다: SUV / SEDAN, blue / red / black / white
    TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = MakePost(BaseUrl + TEXT("/orders"),
        FString::Printf(TEXT("{\"type\":\"%s\",\"color\":\"%s\"}"), *Name(Model, false), *Name(Color, false).ToLower()));
    Request->OnProcessRequestComplete().BindUObject(this, &UTwinOrderSubsystem::HandleRegistered);
    bSending = true;                 // 답이 올 때까지 버튼을 꺼서 두 번 등록되지 않게
    if (!Request->ProcessRequest())
    {
        bSending = false;
        OnNotice.Broadcast(false, TEXT("주문을 보내지 못했습니다"));
    }
}

void UTwinOrderSubsystem::HandleRegistered(FHttpRequestPtr Request, FHttpResponsePtr Response, bool bOk)
{
    bSending = false;
    NextPollSeconds = 0.0;           // 목록을 바로 다시 받는다
    const int32 Code = (bOk && Response.IsValid()) ? Response->GetResponseCode() : 0;
    double No = 0.0;
    const TSharedPtr<FJsonObject> Json = ReadJson(Response);
    if (EHttpResponseCodes::IsOk(Code) && Json.IsValid() && Json->TryGetNumberField(TEXT("id"), No))
    {
        OnNotice.Broadcast(true, MakeOrderId(static_cast<int32>(No)) + TEXT(" 주문을 등록했습니다"));
        return;
    }
    UE_LOG(LogTemp,Warning,TEXT("[TwinOrder] 등록 실패 · HTTP %d"),Code);
    OnNotice.Broadcast(false, Code == 0
        ? FString(TEXT("서버 응답이 없습니다. 생산 대기 목록에 들어갔는지 확인하세요"))
        : FString::Printf(TEXT("주문을 등록하지 못했습니다 (HTTP %d)"), Code));
}

void UTwinOrderSubsystem::CancelOrder(const FString& OrderId)
{
    const FTwinOrder* Order = Waiting.FindByPredicate([&](const FTwinOrder& O){return O.OrderId==OrderId;});
    if (!Order || Canceling.Contains(Order->No)) return;
    const int32 No = Order->No;
    if (bLocal)
    {
        Waiting.RemoveAll([No](const FTwinOrder& O){return O.No==No;});
        OnOrdersChanged.Broadcast();
        OnNotice.Broadcast(false, OrderId + TEXT(" 주문을 취소했습니다"));
        return;
    }
    TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = MakePost(
        FString::Printf(TEXT("%s/orders/%d/cancel"), *BaseUrl, No), TEXT("{}"));
    Request->OnProcessRequestComplete().BindUObject(this, &UTwinOrderSubsystem::HandleCanceled, No);
    if (Request->ProcessRequest())
    {
        Canceling.Add(No);
        OnNotice.Broadcast(false, OrderId + TEXT(" 취소를 요청했습니다"));
    }
}

void UTwinOrderSubsystem::HandleCanceled(FHttpRequestPtr Request, FHttpResponsePtr Response, bool bOk, int32 No)
{
    NextPollSeconds = 0.0;
    const int32 Code = (bOk && Response.IsValid()) ? Response->GetResponseCode() : 0;
    if (EHttpResponseCodes::IsOk(Code)) return;      // 정말 취소됐는지는 목록에서 본다
    Canceling.Remove(No);
    OnNotice.Broadcast(false, MakeOrderId(No) + (Code == 409
        ? TEXT(" 주문은 이미 투입되어 취소하지 못했습니다") : TEXT(" 주문을 취소하지 못했습니다. 다시 시도하세요")));
}
