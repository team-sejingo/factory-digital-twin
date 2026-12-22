// Fill out your copyright notice in the Description page of Project Settings.

#include "TwinAlarmSubsystem.h"
#include "Engine/GameInstance.h"
#include "Kismet/GameplayStatics.h"
#include "FactoryStateSubsystem.h"
#include "FactoryApiSubsystem.h"
#include "TwinBridgeSubsystem.h"
#include "TwinViewLibrary.h"

#define LOCTEXT_NAMESPACE "TwinAlarm"

namespace
{
	// 화면 대상 이름으로 쓰는 가짜 ID (정지 지점·AGV가 아닌 것)
	const FName ServerEntity(TEXT("SERVER"));
	const FName RelayEntity(TEXT("RELAY"));

	// "프레스 · 작업 시작", "AGV-001 · 배터리 3칸"
	FText WithEntity(FName EntityId, const FText& Text)
	{
		return FText::Format(LOCTEXT("WithEntity", "{0} · {1}"), UTwinViewLibrary::GetEntityName(nullptr, EntityId), Text);
	}

	bool ParseStageChanged(EAlarmStage Prev, EAlarmStage Next)
	{
		return Prev != Next;
	}
}

// ---------------- 생명 주기 ----------------

UTwinAlarmSubsystem* UTwinAlarmSubsystem::Get(const UObject* WorldContextObject)
{
	const UGameInstance* GameInstance = UGameplayStatics::GetGameInstance(WorldContextObject);
	return GameInstance ? GameInstance->GetSubsystem<UTwinAlarmSubsystem>() : nullptr;
}

void UTwinAlarmSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	// 저장소 방송을 들어야 하므로 저장소를 먼저 만든다
	Collection.InitializeDependency<UFactoryStateSubsystem>();
	Super::Initialize(Collection);

	if (UFactoryStateSubsystem* Store = GetGameInstance()->GetSubsystem<UFactoryStateSubsystem>())
	{
		Store->OnStationChanged.AddUniqueDynamic(this, &UTwinAlarmSubsystem::HandleStationChanged);
		Store->OnAgvChanged.AddUniqueDynamic(this, &UTwinAlarmSubsystem::HandleAgvChanged);
	}

	// 트윈 알림 조건은 0.5초마다 다시 본다 (끊김 판정 주기와 같게)
	TickerHandle = FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateUObject(this, &UTwinAlarmSubsystem::Tick), 0.5f);
}

void UTwinAlarmSubsystem::Deinitialize()
{
	FTSTicker::RemoveTicker(TickerHandle);

	if (UFactoryStateSubsystem* Store = GetGameInstance() ? GetGameInstance()->GetSubsystem<UFactoryStateSubsystem>() : nullptr)
	{
		Store->OnStationChanged.RemoveDynamic(this, &UTwinAlarmSubsystem::HandleStationChanged);
		Store->OnAgvChanged.RemoveDynamic(this, &UTwinAlarmSubsystem::HandleAgvChanged);
	}

	Alarms.Empty();
	Events.Empty();
	LastOperation.Empty();
	OnceOnline.Empty();
	LastAgv.Empty();
	Super::Deinitialize();
}

bool UTwinAlarmSubsystem::Tick(float DeltaTime)
{
	EvaluateTwinAlarms();
	return true;
}

// ---------------- 읽기 ----------------

TArray<FTwinAlarm> UTwinAlarmSubsystem::GetAlarms() const
{
	TArray<FTwinAlarm> Result = Alarms;
	Result.StableSort([](const FTwinAlarm& A, const FTwinAlarm& B)
	{
		const bool bClearedA = A.Stage == EAlarmStage::Cleared;
		const bool bClearedB = B.Stage == EAlarmStage::Cleared;
		if (bClearedA != bClearedB)
		{
			return !bClearedA; // 활성이 위
		}
		return A.RaisedAt > B.RaisedAt; // 최근이 위
	});
	return Result;
}

void UTwinAlarmSubsystem::GetAlarmCounts(int32& Active, int32& Unseen) const
{
	Active = 0;
	Unseen = 0;
	for (const FTwinAlarm& Alarm : Alarms)
	{
		if (Alarm.Stage != EAlarmStage::Cleared)
		{
			++Active;
		}
		if (Alarm.Origin == EAlarmOrigin::Field && Alarm.Stage == EAlarmStage::Raised)
		{
			++Unseen;
		}
	}
}

bool UTwinAlarmSubsystem::HasRaisedFieldFault(FName EntityId) const
{
	for (const FTwinAlarm& Alarm : Alarms)
	{
		if (Alarm.Origin == EAlarmOrigin::Field && Alarm.Stage == EAlarmStage::Raised && Alarm.EntityId == EntityId)
		{
			return true;
		}
	}
	return false;
}

FText UTwinAlarmSubsystem::GetFieldCodeText(FName Code)
{
	// 데이터 요구사항 v0.2에 나온 것만. 코드표(설명서 부록)가 정해지면 여기에 더한다
	static const TMap<FName, FText> Known = {
		{ FName(TEXT("E20")), LOCTEXT("E20", "AGV 선 이탈") },
		{ FName(TEXT("F02")), LOCTEXT("F02", "태그 미판독") },
	};
	const FText* Found = Known.Find(Code);
	return Found ? *Found : FText::GetEmpty();
}

// ---------------- 이벤트 ----------------

TArray<FTwinEvent> UTwinAlarmSubsystem::GetEventsForBody(FName BodyId) const
{
	return Events.FilterByPredicate([BodyId](const FTwinEvent& Event) { return Event.BodyId == BodyId; });
}

FName UTwinAlarmSubsystem::FindBodyFor(FName EntityId) const
{
	const UGameInstance* GameInstance = GetGameInstance();
	const UFactoryStateSubsystem* Store = GameInstance ? GameInstance->GetSubsystem<UFactoryStateSubsystem>() : nullptr;
	if (!Store)
	{
		return NAME_None;
	}

	FAgvState Agv;
	if (Store->GetAgvState(EntityId, Agv))
	{
		return Agv.CarrierBodyId;
	}
	FStationState Station;
	return Store->GetStationState(EntityId, Station) ? Station.BodyId : NAME_None;
}

void UTwinAlarmSubsystem::AddEvent(FName EntityId, FName BodyId, const FText& Text, bool bWarning)
{
	if (BodyId.IsNone())
	{
		return;
	}

	FTwinEvent Event;
	Event.At = FDateTime::Now();
	Event.EntityId = EntityId;
	Event.BodyId = BodyId;
	Event.Text = Text;
	Event.bWarning = bWarning;

	Events.Insert(Event, 0); // 최신이 앞
	if (Events.Num() > MaxEvents)
	{
		Events.SetNum(MaxEvents);
	}
	OnEventAdded.Broadcast(Event);
}

void UTwinAlarmSubsystem::HandleStationChanged(const FStationState& State)
{
	// 처음 받은 값은 이벤트로 남기지 않는다 (Play 시작마다 6줄이 쌓이지 않게)
	const EOperationState* Prev = LastOperation.Find(State.StationId);
	const bool bChanged = Prev && *Prev != State.Operation;
	LastOperation.Add(State.StationId, State.Operation);

	if (!bChanged)
	{
		return; // 연결만 바뀐 방송은 아래 알림 쪽(0.5초 판정)이 맡는다
	}

	switch (State.Operation)
	{
	case EOperationState::Waiting:
		AddEvent(State.StationId, State.BodyId, WithEntity(State.StationId, LOCTEXT("EvWait", "허가 대기")), false);
		break;
	case EOperationState::Working:
		AddEvent(State.StationId, State.BodyId, WithEntity(State.StationId, LOCTEXT("EvWork", "작업 시작")), false);
		break;
	case EOperationState::Complete:
		AddEvent(State.StationId, State.BodyId, WithEntity(State.StationId, LOCTEXT("EvDone", "작업 완료")), false);
		break;
	case EOperationState::Error:
		AddEvent(State.StationId, State.BodyId, WithEntity(State.StationId, LOCTEXT("EvFault", "이상 상태 (FAULT)")), true);
		break;
	default:
		break; // IDLE은 남기지 않음 (DONE 다음마다 오는 값이라 줄만 늘어남)
	}
}

void UTwinAlarmSubsystem::HandleAgvChanged(const FAgvState& State)
{
	const FAgvState* Prev = LastAgv.Find(State.AgvId);
	if (Prev)
	{
		const FName BodyId = State.CarrierBodyId;
		if (Prev->Motion != State.Motion)
		{
			if (State.Motion == EAgvMotion::Moving)
			{
				AddEvent(State.AgvId, BodyId, FText::Format(LOCTEXT("EvDepart", "이동 → {0}"),
					UTwinViewLibrary::GetStationName(nullptr, State.NextStationId)), false);
			}
			else if (!State.bAtStation)
			{
				AddEvent(State.AgvId, BodyId, LOCTEXT("EvStopOnWay", "길 중간에 정지"), false);
			}
			else
			{
				// 멈춘 곳 = 가던 곳. /state의 at이 조금 늦게 와도 맞게 직전 목적지를 쓴다
				const FName Arrived = !Prev->NextStationId.IsNone() ? Prev->NextStationId : State.LastStationId;
				// 도착과 동시에 차체가 내려졌으면 방금까지 실려 있던 차체의 기록
				AddEvent(State.AgvId, BodyId.IsNone() ? Prev->CarrierBodyId : BodyId,
					FText::Format(LOCTEXT("EvArrive", "{0} · 도착"), UTwinViewLibrary::GetStationName(nullptr, Arrived)), false);
			}
		}

		if (Prev->Mode != State.Mode && Prev->Mode != EAgvMode::Unknown && State.Mode != EAgvMode::Unknown)
		{
			AddEvent(State.AgvId, BodyId, WithEntity(State.AgvId, State.Mode == EAgvMode::Manual
				? LOCTEXT("EvManual", "운전 수동으로 바뀜")
				: LOCTEXT("EvAuto", "운전 자동으로 바뀜")), State.Mode == EAgvMode::Manual);
		}

		if (State.BatteryLevel > 0 && Prev->BatteryLevel > 0 && State.BatteryLevel < Prev->BatteryLevel)
		{
			AddEvent(State.AgvId, BodyId, WithEntity(State.AgvId, FText::Format(LOCTEXT("EvBattery", "배터리 {0}칸"), State.BatteryLevel)),
				State.BatteryLevel <= 1);
		}

		if (Prev->CarrierBodyId != State.CarrierBodyId && !State.CarrierBodyId.IsNone())
		{
			AddEvent(State.AgvId, BodyId, WithEntity(State.AgvId, LOCTEXT("EvLoad", "차체 실음")), false);
		}
	}
	LastAgv.Add(State.AgvId, State);
}

// ---------------- 알림: 트윈 판정 ----------------

bool UTwinAlarmSubsystem::SetTwinAlarm(const FString& Key, FName Code, FName EntityId, const FText& Message, bool bActive)
{
	FTwinAlarm* Open = Alarms.FindByPredicate([&Key](const FTwinAlarm& Alarm)
	{
		return Alarm.Key == Key && Alarm.Stage != EAlarmStage::Cleared;
	});

	const FDateTime Now = FDateTime::Now();

	if (bActive && !Open)
	{
		FTwinAlarm Alarm;
		Alarm.Key = Key;
		Alarm.Origin = EAlarmOrigin::Twin;
		Alarm.Code = Code;
		Alarm.EntityId = EntityId;
		Alarm.Stage = EAlarmStage::Raised;
		Alarm.Message = Message;
		Alarm.RaisedAt = Now;
		Alarm.UpdatedAt = Now;
		Alarms.Add(Alarm);
		AddEvent(EntityId, FindBodyFor(EntityId), WithEntity(EntityId, Message), true);
		return true;
	}

	if (bActive && Open && !Open->Message.EqualTo(Message))
	{
		// 같은 대상이 더 나빠짐 (데이터 지연 → 연결 끊김)
		Open->Message = Message;
		Open->UpdatedAt = Now;
		AddEvent(EntityId, FindBodyFor(EntityId), WithEntity(EntityId, Message), true);
		return true;
	}

	if (!bActive && Open)
	{
		Open->Stage = EAlarmStage::Cleared;
		Open->UpdatedAt = Now;
		AddEvent(EntityId, FindBodyFor(EntityId), WithEntity(EntityId, FText::Format(LOCTEXT("EvCleared", "{0} 풀림"), Open->Message)), false);
		TrimClearedTwinAlarms();
		return true;
	}

	return false;
}

void UTwinAlarmSubsystem::TrimClearedTwinAlarms()
{
	int32 Cleared = 0;
	// 뒤(오래된 것)부터 지우려고 최근 것부터 센다
	for (int32 Index = Alarms.Num() - 1; Index >= 0; --Index)
	{
		const FTwinAlarm& Alarm = Alarms[Index];
		if (Alarm.Origin == EAlarmOrigin::Twin && Alarm.Stage == EAlarmStage::Cleared)
		{
			if (++Cleared > MaxClearedTwinAlarms)
			{
				Alarms.RemoveAt(Index);
			}
		}
	}
}

void UTwinAlarmSubsystem::EvaluateTwinAlarms()
{
	const UGameInstance* GameInstance = GetGameInstance();
	const UFactoryStateSubsystem* Store = GameInstance ? GameInstance->GetSubsystem<UFactoryStateSubsystem>() : nullptr;
	if (!Store)
	{
		return;
	}
	const UFactoryApiSubsystem* Api = GameInstance->GetSubsystem<UFactoryApiSubsystem>();
	const UTwinBridgeSubsystem* Bridge = GameInstance->GetSubsystem<UTwinBridgeSubsystem>();

	bool bChanged = false;

	// 1. 서버 (/state). 끊기면 공정 끊김 알림 6개는 따로 띄우지 않는다 (원인이 서버 하나라서)
	const bool bServerLost = Api && Api->IsEnabled() && Api->IsServerLost();
	bChanged |= SetTwinAlarm(TEXT("T-SERVER"), TEXT("T-SERVER"), ServerEntity, LOCTEXT("ServerLost", "서버 끊김"), bServerLost);

	// 2. 중계 · 웹캠 · 위치 (한 번이라도 받은 뒤에만. 중계를 안 켠 날 알림이 늘 떠 있지 않게)
	const bool bBridgeOn = Bridge && Bridge->IsEnabled() && Bridge->HasEverReceived();
	const bool bRelayLost = bBridgeOn && Bridge->IsRelayLost();
	const bool bCamOff = bBridgeOn && !bRelayLost && !Bridge->IsRelayCameraOk();
	bChanged |= SetTwinAlarm(TEXT("T-RELAY"), TEXT("T-RELAY"), RelayEntity, LOCTEXT("RelayLost", "중계 끊김"), bRelayLost);
	bChanged |= SetTwinAlarm(TEXT("T-CAM"), TEXT("T-CAM"), RelayEntity, LOCTEXT("CamOff", "웹캠 꺼짐"), bCamOff);

	if (Bridge)
	{
		FAgvPose Pose;
		const bool bPoseLost = bBridgeOn && !bRelayLost && !bCamOff
			&& Store->GetAgvPose(Bridge->AgvId, Pose)
			&& Pose.LastValidSeconds > 0.0
			&& UFactoryStateSubsystem::IsPoseLost(Pose);
		bChanged |= SetTwinAlarm(TEXT("T-POSE-") + Bridge->AgvId.ToString(), TEXT("T-POSE"), Bridge->AgvId,
			LOCTEXT("PoseLost", "위치 확인 안 됨"), bPoseLost);
	}

	// 3. 공정 연결
	for (const TPair<FName, EOperationState>& Pair : LastOperation)
	{
		FStationState State;
		if (!Store->GetStationState(Pair.Key, State))
		{
			continue;
		}
		if (State.Connection == EDataFreshness::Online) OnceOnline.Add(Pair.Key);
		const bool bBad = !bServerLost && State.Connection != EDataFreshness::Online && OnceOnline.Contains(Pair.Key);
		const FText Message = State.Connection == EDataFreshness::Stale
			? LOCTEXT("StationStale", "데이터 지연")
			: LOCTEXT("StationOffline", "연결 끊김");
		bChanged |= SetTwinAlarm(TEXT("T-LINK-") + Pair.Key.ToString(), TEXT("T-LINK"), Pair.Key, Message, bBad);
	}

	// 4. AGV 연결 · 배터리
	for (const FAgvState& Agv : Store->GetAllAgvs())
	{
		// 서버가 끊겨도 중계 pose로 받고 있으면 AGV는 따로 본다
		const bool bFromRelay = Bridge && Bridge->IsAgvLiveFromRelay(Agv.AgvId);
		const bool bBad = !(bServerLost && !bFromRelay) && Agv.Connection != EDataFreshness::Online;
		const FText Message = Agv.Connection == EDataFreshness::Stale
			? LOCTEXT("AgvStale", "데이터 지연")
			: LOCTEXT("AgvOffline", "AGV 끊김");
		bChanged |= SetTwinAlarm(TEXT("T-LINK-") + Agv.AgvId.ToString(), TEXT("T-LINK"), Agv.AgvId, Message, bBad);

		bChanged |= SetTwinAlarm(TEXT("T-BAT-") + Agv.AgvId.ToString(), TEXT("T-BAT"), Agv.AgvId,
			LOCTEXT("BatteryLow", "배터리 1칸 · 충전 필요 (주행이 느려지고 회전이 약해질 수 있음)"),
			Agv.BatteryLevel == 1);
	}

	if (bChanged)
	{
		OnAlarmsChanged.Broadcast();
	}
}

// ---------------- 알림: 현장 이상 (/state faults) ----------------

void UTwinAlarmSubsystem::SyncFieldFaults(const TArray<FTwinAlarm>& Faults)
{
	bool bChanged = false;
	const FDateTime Now = FDateTime::Now();

	TSet<FString> Seen;
	for (const FTwinAlarm& In : Faults)
	{
		Seen.Add(In.Key);

		FTwinAlarm* Stored = Alarms.FindByPredicate([&In](const FTwinAlarm& Alarm) { return Alarm.Key == In.Key; });
		if (!Stored)
		{
			FTwinAlarm Alarm = In;
			Alarm.Origin = EAlarmOrigin::Field;
			Alarm.RaisedAt = Now;  // 서버가 시각을 주지 않으므로 트윈이 처음 받은 시각
			Alarm.UpdatedAt = Now;
			Alarms.Add(Alarm);
			bChanged = true;

			if (Alarm.Stage != EAlarmStage::Cleared)
			{
				AddEvent(Alarm.EntityId, Alarm.BodyId.IsNone() ? FindBodyFor(Alarm.EntityId) : Alarm.BodyId,
					WithEntity(Alarm.EntityId, FText::Format(LOCTEXT("EvFieldRaised", "이상 발생 · {0}"), Alarm.Message)), true);
			}
			continue;
		}

		if (ParseStageChanged(Stored->Stage, In.Stage) || Stored->bTest != In.bTest)
		{
			const EAlarmStage PrevStage = Stored->Stage;
			Stored->Stage = In.Stage;
			Stored->bTest = In.bTest;
			Stored->BodyId = In.BodyId;
			Stored->UpdatedAt = Now;
			bChanged = true;

			if (PrevStage != In.Stage)
			{
				const FText StageText = In.Stage == EAlarmStage::Seen ? LOCTEXT("StSeen", "봤다")
					: In.Stage == EAlarmStage::Cleared ? LOCTEXT("StCleared", "해제")
					: LOCTEXT("StRaised", "다시 발생");
				AddEvent(Stored->EntityId, Stored->BodyId.IsNone() ? FindBodyFor(Stored->EntityId) : Stored->BodyId,
					WithEntity(Stored->EntityId, FText::Format(LOCTEXT("EvFieldStage", "{0} · {1}"), FText::FromName(Stored->Code), StageText)),
					In.Stage == EAlarmStage::Raised);
			}
		}
	}

	// /state 목록에서 빠진 현장 이상은 지운다 (서버가 정리했거나 새 회차)
	const int32 Removed = Alarms.RemoveAll([&Seen](const FTwinAlarm& Alarm)
	{
		return Alarm.Origin == EAlarmOrigin::Field && !Seen.Contains(Alarm.Key);
	});
	bChanged |= Removed > 0;

	if (bChanged)
	{
		OnAlarmsChanged.Broadcast();
	}
}

#undef LOCTEXT_NAMESPACE
