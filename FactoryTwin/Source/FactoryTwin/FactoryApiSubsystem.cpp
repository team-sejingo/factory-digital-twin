// Fill out your copyright notice in the Description page of Project Settings.

#include "FactoryApiSubsystem.h"
#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Engine/GameInstance.h"
#include "Kismet/GameplayStatics.h"
#include "FactoryStateSubsystem.h"
#include "TwinBridgeSubsystem.h"
#include "TwinAlarmSubsystem.h"
#include "TwinOrderSubsystem.h"

// ---------------- /state 글자 → 언리얼 값 ----------------
namespace
{
	// v0.2 st: IDLE / WAIT / WORK / DONE / FAULT
	bool ParseOperation(const FString& Text, EOperationState& Out)
	{
		if (Text == TEXT("IDLE"))  { Out = EOperationState::Idle;     return true; }
		if (Text == TEXT("WAIT"))  { Out = EOperationState::Waiting;  return true; }
		if (Text == TEXT("WORK"))  { Out = EOperationState::Working;  return true; }
		if (Text == TEXT("DONE"))  { Out = EOperationState::Complete; return true; }
		if (Text == TEXT("FAULT")) { Out = EOperationState::Error;    return true; }
		return false;
	}

	// v0.2 lamp: 0 / Yb / G / R / Rb
	bool ParseLamp(const FString& Text, ELampState& Out)
	{
		if (Text == TEXT("0"))  { Out = ELampState::Off;         return true; }
		if (Text == TEXT("Yb")) { Out = ELampState::YellowBlink; return true; }
		if (Text == TEXT("G"))  { Out = ELampState::Green;       return true; }
		if (Text == TEXT("R"))  { Out = ELampState::Red;         return true; }
		if (Text == TEXT("Rb")) { Out = ELampState::RedBlink;    return true; }
		return false;
	}

	// 글자 필드. 없거나 null이거나 빈 글자면 NAME_None (v0.2: 없는 값을 지어내지 않음)
	FName GetNameField(const TSharedPtr<FJsonObject>& Json, const TCHAR* Field)
	{
		FString Value;
		return (Json->TryGetStringField(Field, Value) && !Value.IsEmpty()) ? FName(*Value) : NAME_None;
	}

	// "~초 전" 필드를 이 PC 시계의 시각으로 바꿈. 없거나 null이면 0 (= 저장소가 정함)
	double AgeToSeconds(const TSharedPtr<FJsonObject>& Json, const TCHAR* Field, double Now)
	{
		double Age = 0.0;
		return Json->TryGetNumberField(Field, Age) ? Now - FMath::Max(0.0, Age) : 0.0;
	}

	// link: 1 = 살아 있음, 0 = 끊김 (Pi5가 판정). 없거나 null이면 서버가 판정하지 않은 것으로 보고 Online
	EDataFreshness LinkFromJson(const TSharedPtr<FJsonObject>& Json)
	{
		double Link = 1.0;
		if (!Json->TryGetNumberField(TEXT("link"), Link))
		{
			return EDataFreshness::Online;
		}
		return Link >= 1.0 ? EDataFreshness::Online : EDataFreshness::Offline;
	}
}

// ---------------- 생명 주기 ----------------

UFactoryApiSubsystem* UFactoryApiSubsystem::Get(const UObject* WorldContextObject)
{
	const UGameInstance* GameInstance = UGameplayStatics::GetGameInstance(WorldContextObject);
	return GameInstance ? GameInstance->GetSubsystem<UFactoryApiSubsystem>() : nullptr;
}

void UFactoryApiSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	// 저장소가 먼저 만들어져 있어야 받은 값을 넣을 수 있음
	Collection.InitializeDependency<UFactoryStateSubsystem>();
	Super::Initialize(Collection);

	if (!bEnabled)
	{
		UE_LOG(LogTemp, Display, TEXT("[TwinApi] 꺼짐 (DefaultGame.ini bEnabled=False) · Mock 데이터를 씁니다"));
		return;
	}

	BaseUrl.RemoveFromEnd(TEXT("/"));
	StartSeconds = FPlatformTime::Seconds();
	NextPollSeconds = StartSeconds;

	// 0.1초마다 "보낼 때가 됐나, 끊겼나"만 확인 (요청 간격은 PollSeconds)
	TickerHandle = FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateUObject(this, &UFactoryApiSubsystem::Tick), 0.1f);

	UE_LOG(LogTemp, Display, TEXT("[TwinApi] 켜짐 · %s/state 를 %.1f초마다 받습니다"), *BaseUrl, PollSeconds);
}

void UFactoryApiSubsystem::Deinitialize()
{
	FTSTicker::RemoveTicker(TickerHandle);

	if (InFlight.IsValid())
	{
		// 종료 뒤에 답이 와서 지워진 저장소를 건드리지 않게 연결을 먼저 끊는다
		InFlight->OnProcessRequestComplete().Unbind();
		InFlight->CancelRequest();
		InFlight.Reset();
	}

	Super::Deinitialize();
}

// ---------------- 주기 ----------------

bool UFactoryApiSubsystem::Tick(float DeltaTime)
{
	const double Now = FPlatformTime::Seconds();

	// 앞 요청이 아직 끝나지 않았으면 보내지 않음 (겹침 방지)
	if (!InFlight.IsValid() && Now >= NextPollSeconds)
	{
		SendPoll();
	}

	// 받은 적이 있으면 마지막 성공부터, 없으면 시작부터 잰다
	const double Since = (LastSuccessSeconds > 0.0) ? LastSuccessSeconds : StartSeconds;
	SetServerLost(Now - Since >= ServerLostSeconds);

	return true; // 계속
}

void UFactoryApiSubsystem::SendPoll()
{
	TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = FHttpModule::Get().CreateRequest();
	Request->SetURL(BaseUrl + TEXT("/state"));
	Request->SetVerb(TEXT("GET"));
	Request->SetHeader(TEXT("Accept"), TEXT("application/json"));
	Request->SetTimeout(TimeoutSeconds);
	Request->OnProcessRequestComplete().BindUObject(this, &UFactoryApiSubsystem::HandleResponse);

	// 다음 요청 시각은 "보낸 때" 기준. 답이 늦으면 답이 온 뒤에 보냄
	NextPollSeconds = FPlatformTime::Seconds() + PollSeconds;

	if (Request->ProcessRequest())
	{
		InFlight = Request;
	}
}

void UFactoryApiSubsystem::HandleResponse(FHttpRequestPtr Request, FHttpResponsePtr Response, bool bConnectedSuccessfully)
{
	InFlight.Reset();

	const int32 Code = Response.IsValid() ? Response->GetResponseCode() : 0;
	const bool bHttpOk = bConnectedSuccessfully && Response.IsValid() && EHttpResponseCodes::IsOk(Code);
	const bool bParsed = bHttpOk && ParseState(Response->GetContentAsString());

	if (bParsed)
	{
		if (LastSuccessSeconds <= 0.0 || FailCount > 0)
		{
			UE_LOG(LogTemp, Display, TEXT("[TwinApi] 서버 응답 받음 (%s/state)"), *BaseUrl);
		}
		LastSuccessSeconds = FPlatformTime::Seconds();
		FailCount = 0;
		SetServerLost(false);
		return;
	}

	// 실패: 처음 한 번만 로그 (0.5초마다 같은 경고가 쌓이지 않게)
	if (FailCount == 0)
	{
		UE_LOG(LogTemp, Warning, TEXT("[TwinApi] /state 실패 · 연결 %s · HTTP %d%s"),
			bConnectedSuccessfully ? TEXT("됨") : TEXT("안 됨"), Code,
			bHttpOk ? TEXT(" · JSON을 읽지 못함") : TEXT(""));
	}
	++FailCount;
}

void UFactoryApiSubsystem::SetServerLost(bool bLost)
{
	if (bServerLost == bLost)
	{
		return;
	}
	bServerLost = bLost;

	if (bLost)
	{
		UE_LOG(LogTemp, Warning, TEXT("[TwinApi] 서버 끊김 (%.1f초 동안 응답 없음)"), ServerLostSeconds);
	}
	OnServerLostChanged.Broadcast(bLost);
}

void UFactoryApiSubsystem::WarnOnce(const FString& What)
{
	if (!Warned.Contains(What))
	{
		Warned.Add(What);
		UE_LOG(LogTemp, Warning, TEXT("[TwinApi] 모르는 값: %s (무시함)"), *What);
	}
}

// ---------------- /state 읽기 ----------------

bool UFactoryApiSubsystem::ParseState(const FString& Body)
{
	UFactoryStateSubsystem* Store = GetGameInstance() ? GetGameInstance()->GetSubsystem<UFactoryStateSubsystem>() : nullptr;
	if (!Store)
	{
		return false;
	}

	TSharedPtr<FJsonObject> Root;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Body);
	if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
	{
		return false;
	}

	double Run = -1.0;
	RunId = Root->TryGetNumberField(TEXT("run_id"), Run) ? static_cast<int32>(Run) : -1;

	const TArray<TSharedPtr<FJsonValue>>* Stations = nullptr;
	if (Root->TryGetArrayField(TEXT("stations"), Stations))
	{
		for (const TSharedPtr<FJsonValue>& Value : *Stations)
		{
			const TSharedPtr<FJsonObject>* Object = nullptr;
			if (Value.IsValid() && Value->TryGetObject(Object))
			{
				ParseStation(*Store, *Object);
			}
		}
	}

	// 실습 08: 차체를 AGV보다 먼저 읽는다 (AGV의 적재 차체를 bodies에서 정하므로)
	const TArray<TSharedPtr<FJsonValue>>* Bodies = nullptr;
	const bool bHasBodies = Root->TryGetArrayField(TEXT("bodies"), Bodies);
	const FName Carrier = bHasBodies ? ParseBodies(*Store, *Bodies) : NAME_None;

	// AGV: "agv" 하나(초안) 또는 "agvs" 배열 둘 다 받음
	const TSharedPtr<FJsonObject>* AgvObject = nullptr;
	if (Root->TryGetObjectField(TEXT("agv"), AgvObject))
	{
		ParseAgv(*Store, *AgvObject, bHasBodies, Carrier);
	}
	const TArray<TSharedPtr<FJsonValue>>* Agvs = nullptr;
	if (Root->TryGetArrayField(TEXT("agvs"), Agvs))
	{
		for (const TSharedPtr<FJsonValue>& Value : *Agvs)
		{
			const TSharedPtr<FJsonObject>* Object = nullptr;
			if (Value.IsValid() && Value->TryGetObject(Object))
			{
				ParseAgv(*Store, *Object, bHasBodies, Carrier);
			}
		}
	}

	// 실습 08: 이상 → 아래 알림. devices(스마트태그 link)는 P2라 아직 읽지 않는다
	const TArray<TSharedPtr<FJsonValue>>* Faults = nullptr;
	if (Root->TryGetArrayField(TEXT("faults"), Faults))
	{
		ParseFaults(*Faults);
	}
	return true;
}

void UFactoryApiSubsystem::ParseStation(UFactoryStateSubsystem& Store, const TSharedPtr<FJsonObject>& Json)
{
	const FName Id = GetNameField(Json, TEXT("id"));
	if (Id.IsNone())
	{
		return;
	}
	const double Now = FPlatformTime::Seconds();

	// 저장된 값에서 시작. st가 null이면 이전 상태를 그대로 둔다 (상태에는 '모름' 값이 없음)
	FStationState Update;
	Store.GetStationState(Id, Update);
	Update.StationId = Id;

	FString St;
	if (Json->TryGetStringField(TEXT("st"), St))
	{
		EOperationState Operation;
		if (ParseOperation(St, Operation))
		{
			Update.Operation = Operation;
		}
		else
		{
			WarnOnce(FString::Printf(TEXT("%s st=%s"), *Id.ToString(), *St));
		}
	}

	// lamp·job·body는 null이면 '모름'으로 (0이나 이전 값으로 채우지 않음)
	FString LampText;
	ELampState Lamp = ELampState::Unknown;
	if (Json->TryGetStringField(TEXT("lamp"), LampText) && !ParseLamp(LampText, Lamp))
	{
		WarnOnce(FString::Printf(TEXT("%s lamp=%s"), *Id.ToString(), *LampText));
	}
	Update.Lamp = Lamp;
	Update.JobId = GetNameField(Json, TEXT("job"));
	Update.BodyId = GetNameField(Json, TEXT("body"));
	Update.Source = EDataSource::Observed;
	Update.SourceLink = LinkFromJson(Json);

	// st_age_s: 서버가 계산한 "그 상태가 된 지 몇 초" → 이 PC 시계로 바꿈 (NTP 필요 없음)
	Update.StateSinceSeconds = AgeToSeconds(Json, TEXT("st_age_s"), Now);
	// last_age_s: 서버가 그 공정에서 마지막으로 받은 지 몇 초 → 상세의 "n초 전"
	Update.LastReceivedSeconds = AgeToSeconds(Json, TEXT("last_age_s"), Now);

	Store.ApplyStationUpdate(Update);
}

void UFactoryApiSubsystem::ParseAgv(UFactoryStateSubsystem& Store, const TSharedPtr<FJsonObject>& Json, bool bHasBodies, FName CarrierBodyId)
{
	const FName Id = GetNameField(Json, TEXT("id"));
	if (Id.IsNone())
	{
		return;
	}
	const double Now = FPlatformTime::Seconds();

	// 저장된 값에서 시작. /state는 어디 있는지·움직이는지만 준다.
	// 중계가 pose를 보내는 동안에는 움직임·mode·배터리를 건드리지 않는다 (서로 덮어쓰지 않게)
	FAgvState Update;
	Store.GetAgvState(Id, Update);
	Update.AgvId = Id;

	const FName At = GetNameField(Json, TEXT("at"));
	Update.bAtStation = !At.IsNone();
	if (!At.IsNone())
	{
		Update.LastStationId = At;
	}

	// 실습 08: 적재 차체는 /state 몫 (AGV는 차체 번호를 모른다. Pi5가 투입·P1 태그로 묶는다)
	if (bHasBodies)
	{
		Update.CarrierBodyId = CarrierBodyId;
	}

	// 실습 07: 중계가 살아 있고 pose를 받고 있으면 움직임·목적지·연결은 pose(5Hz)가 주인이다.
	// /state(2Hz)는 at(마지막 정지 지점)만 넣고 나머지는 저장된 값 그대로 둔다.
	// (둘 다 넣으면 출발·도착 순간에 두 값이 엇갈려 MOVING ↔ STOPPED가 한 번 더 방송됨)
	const UTwinBridgeSubsystem* Bridge = GetGameInstance() ? GetGameInstance()->GetSubsystem<UTwinBridgeSubsystem>() : nullptr;
	if (Bridge && Bridge->IsAgvLiveFromRelay(Id))
	{
		Update.Source = EDataSource::Observed;
		Store.ApplyAgvUpdate(Update); // LastReceivedSeconds는 저장된 값(마지막 pose) 그대로
		return;
	}

	const FName To = GetNameField(Json, TEXT("to"));
	if (!To.IsNone())
	{
		Update.NextStationId = To;
	}

	// mv(0/1)가 있으면 그것을, 없으면 seen 글자에 MOVING이 들어 있는지로 본다
	double Moving = 0.0;
	FString Seen;
	if (Json->TryGetNumberField(TEXT("mv"), Moving))
	{
		Update.Motion = Moving >= 1.0 ? EAgvMotion::Moving : EAgvMotion::Stopped;
	}
	else if (Json->TryGetStringField(TEXT("seen"), Seen))
	{
		Update.Motion = Seen.Contains(TEXT("MOVING")) ? EAgvMotion::Moving : EAgvMotion::Stopped;
	}

	// AGV 상태는 엣지 → Spring → /state 로 온다. 값이 null이면 저장된 값을 그대로 둔다
	double Number = 0.0;
	if (Json->TryGetNumberField(TEXT("batLv"), Number))
	{
		Update.BatteryLevel = FMath::Clamp(static_cast<int32>(Number), 0, 5);
	}
	if (Json->TryGetNumberField(TEXT("batV"), Number))
	{
		Update.BatteryVolt = static_cast<float>(Number);
	}
	FString ModeText;
	if (Json->TryGetStringField(TEXT("mode"), ModeText))
	{
		Update.Mode = ModeText == TEXT("AUTO") ? EAgvMode::Auto
			: ModeText == TEXT("MANUAL") ? EAgvMode::Manual : EAgvMode::Unknown;
	}

	Update.PositionSource = (Update.Motion == EAgvMotion::Moving)
		? EPositionSource::Estimated : EPositionSource::StationConfirmed;
	Update.Source = EDataSource::Observed;
	Update.SourceLink = LinkFromJson(Json);
	Update.LastReceivedSeconds = AgeToSeconds(Json, TEXT("last_age_s"), Now);

	Store.ApplyAgvUpdate(Update);
}

// ---------------- 실습 08: 차체 · 이상 ----------------

FName UFactoryApiSubsystem::ParseBodies(UFactoryStateSubsystem& Store, const TArray<TSharedPtr<FJsonValue>>& Bodies)
{
	TArray<FBodyState> List;
	FName Carrier = NAME_None;

	for (const TSharedPtr<FJsonValue>& Value : Bodies)
	{
		const TSharedPtr<FJsonObject>* Object = nullptr;
		if (!Value.IsValid() || !Value->TryGetObject(Object))
		{
			continue;
		}
		const TSharedPtr<FJsonObject>& Json = *Object;

		FBodyState Body;
		Body.BodyId = GetNameField(Json, TEXT("id"));
		if (Body.BodyId.IsNone())
		{
			continue;
		}

		Json->TryGetStringField(TEXT("state"), Body.State); // null이면 빈 글자 = 모름
		Body.LastDoneStationId = GetNameField(Json, TEXT("last_done"));

		FString Result;
		if (Json->TryGetStringField(TEXT("result"), Result))
		{
			// 엣지는 PASS / FAIL. 예전 시험 서버(fake-server)의 OK / NG도 받는다
			if (Result == TEXT("PASS") || Result == TEXT("OK"))      { Body.Result = EInspectionResult::Ok; }
			else if (Result == TEXT("FAIL") || Result == TEXT("NG")) { Body.Result = EInspectionResult::Ng; }
			else { WarnOnce(FString::Printf(TEXT("%s result=%s"), *Body.BodyId.ToString(), *Result)); }
		}

		TArray<FString> Reasons;
		if (Json->TryGetStringArrayField(TEXT("reasons"), Reasons))
		{
			Body.Reasons = UTwinOrderSubsystem::ReasonText(Reasons);
		}
		double OrderNo = 0.0;
		FString CarType, CarColor;
		ETwinCarModel Model = ETwinCarModel::Suv;
		ETwinCarColor Color = ETwinCarColor::Red;
		if (Json->TryGetNumberField(TEXT("order"), OrderNo) && Json->TryGetStringField(TEXT("type"), CarType)
			&& Json->TryGetStringField(TEXT("color"), CarColor) && UTwinOrderSubsystem::ParseCar(CarType, CarColor, Model, Color))
		{
			Body.OrderText = FString::Printf(TEXT("O-%03d · %s · %s"), static_cast<int32>(OrderNo),
				*UTwinOrderSubsystem::Name(Model, true), *UTwinOrderSubsystem::Name(Color, true));
		}

		// AGV는 한 대이고 차체는 출발부터 검사까지 실린 채 다닌다 → 진행(RUN) 중인 차체 = 실린 차체
		if (Carrier.IsNone() && Body.State == TEXT("RUN"))
		{
			Carrier = Body.BodyId;
		}
		List.Add(Body);
	}

	Store.SyncBodies(List);
	return Carrier;
}

void UFactoryApiSubsystem::ParseFaults(const TArray<TSharedPtr<FJsonValue>>& Faults)
{
	UTwinAlarmSubsystem* AlarmSystem = GetGameInstance() ? GetGameInstance()->GetSubsystem<UTwinAlarmSubsystem>() : nullptr;
	if (!AlarmSystem)
	{
		return;
	}

	TArray<FTwinAlarm> List;
	for (const TSharedPtr<FJsonValue>& Value : Faults)
	{
		const TSharedPtr<FJsonObject>* Object = nullptr;
		if (!Value.IsValid() || !Value->TryGetObject(Object))
		{
			continue;
		}
		const TSharedPtr<FJsonObject>& Json = *Object;

		double Seq = -1.0;
		const FName Code = GetNameField(Json, TEXT("code"));
		if (!Json->TryGetNumberField(TEXT("seq"), Seq) || Code.IsNone())
		{
			continue; // 순번·코드가 없으면 같은 이상인지 알 수 없어 받지 않는다
		}

		FTwinAlarm Alarm;
		// (회차, 발생 순번)이 열쇠. 새 회차면 같은 순번이라도 다른 이상
		Alarm.Key = FString::Printf(TEXT("F-%d-%d"), RunId, static_cast<int32>(Seq));
		Alarm.Origin = EAlarmOrigin::Field;
		Alarm.Code = Code;
		Alarm.EntityId = GetNameField(Json, TEXT("at"));
		Alarm.BodyId = GetNameField(Json, TEXT("body"));

		FString Stage;
		Json->TryGetStringField(TEXT("stage"), Stage);
		if (Stage == TEXT("SEEN"))                                   { Alarm.Stage = EAlarmStage::Seen; }
		else if (Stage == TEXT("CLEARED") || Stage == TEXT("CLEAR")) { Alarm.Stage = EAlarmStage::Cleared; }
		else
		{
			Alarm.Stage = EAlarmStage::Raised;
			if (Stage != TEXT("RAISED"))
			{
				WarnOnce(FString::Printf(TEXT("fault stage=%s"), *Stage));
			}
		}

		double Test = 0.0;
		Alarm.bTest = Json->TryGetNumberField(TEXT("test"), Test) && Test >= 1.0;

		// "F02 태그 미판독" (설명을 모르는 코드는 코드만)
		const FText CodeText = UTwinAlarmSubsystem::GetFieldCodeText(Code);
		Alarm.Message = CodeText.IsEmpty()
			? FText::FromName(Code)
			: FText::Format(NSLOCTEXT("TwinApi", "FaultMsg", "{0} {1}"), FText::FromName(Code), CodeText);

		List.Add(Alarm);
	}

	AlarmSystem->SyncFieldFaults(List);
}
