#include "TwinViewLibrary.h"

#include "Engine/DataTable.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "Kismet/GameplayStatics.h"
#include "FactoryStateSubsystem.h"
#include "TwinBridgeSubsystem.h"
#include "TwinAlarmSubsystem.h"
#include "AgvActor.h"
#include "TwinPerfSubsystem.h"
#include "TwinPalette.h"

#define LOCTEXT_NAMESPACE "TwinView"

DECLARE_CYCLE_STAT(TEXT("BuildDetail"), STAT_TwinBuildDetail, STATGROUP_Twin);

// =====================================================================
// 이 파일 안에서만 쓰는 도우미 (익명 namespace)
// =====================================================================
namespace
{
	const FText Dash = FText::FromString(TEXT("–"));

	// UI 명세의 색: 지연은 주황, 끊김은 진한 회색
	const FLinearColor StaleOrange = TwinPalette::WarnText();
	const FLinearColor OfflineGray(0.23f, 0.26f, 0.31f, 1.0f);
	const FLinearColor TextDefault(0.06f, 0.09f, 0.16f, 1.0f);
	const FLinearColor AgvStopped(0.35f, 0.45f, 0.55f, 1.0f);
	const FLinearColor AgvMoving = TwinPalette::Accent();

	// 상태 저장소(UFactoryStateSubsystem) 가져오기
	UFactoryStateSubsystem* GetStore(const UObject* WorldContextObject)
	{
		const UGameInstance* GameInstance = UGameplayStatics::GetGameInstance(WorldContextObject);
		return GameInstance ? GameInstance->GetSubsystem<UFactoryStateSubsystem>() : nullptr;
	}

	// DataTable에서 정지 지점 정의 한 줄 찾기 (없으면 nullptr)
	const FStationDefRow* FindDef(const UDataTable* StationDefs, FName StationId)
	{
		return StationDefs
			? StationDefs->FindRow<FStationDefRow>(StationId, TEXT("TwinView"), false)
			: nullptr;
	}

	// 이름이 비어 있으면 "–"
	FText NameOrDash(FName Id)
	{
		return Id.IsNone() ? Dash : FText::FromName(Id);
	}

	// 정지 지점 상태색: 연결이 우선, 그다음 작업 상태
	FLinearColor StationColor(const FStationState& State)
	{
		switch (State.Connection)
		{
		case EDataFreshness::Offline: return OfflineGray;
		case EDataFreshness::Stale:   return StaleOrange;
		default:
			switch (State.Operation)
			{
			case EOperationState::Working: return TwinPalette::Accent();
			case EOperationState::Error: return TwinPalette::ErrorBar();
			case EOperationState::Waiting: return TwinPalette::WarnBg();
			case EOperationState::Complete: return TwinPalette::Selected();
			default: return TwinPalette::ChipGreyBg();
			}
		}
	}

	// Badge backgrounds and text foregrounds use separate contrast rules.
	FLinearColor StationTextColor(const FStationState& State)
	{
		if (State.Connection == EDataFreshness::Offline) return OfflineGray;
		if (State.Connection == EDataFreshness::Stale) return TwinPalette::WarnText();
		switch (State.Operation)
		{
		case EOperationState::Working: return TwinPalette::AccentText();
		case EOperationState::Waiting: return TwinPalette::WarnText();
		case EOperationState::Complete: return TwinPalette::AccentDeep();
		case EOperationState::Error: return TwinPalette::ErrorBar();
		default: return TwinPalette::TextSub();
		}
	}

	// 연결 상태 글자색
	FLinearColor ConnectionColor(EDataFreshness Connection)
	{
		switch (Connection)
		{
		case EDataFreshness::Offline: return OfflineGray;
		case EDataFreshness::Stale:   return StaleOrange;
		default:                      return TextDefault;
		}
	}

	// "ONLINE · 0.4초 전"
	FText ConnectionLine(EDataFreshness Connection, double LastReceivedSeconds)
	{
		return FText::Format(
			LOCTEXT("ConnLine", "{0} · {1}"),
			UFactoryStateSubsystem::GetConnectionLabel(Connection),
			UTwinViewLibrary::FormatAge(LastReceivedSeconds));
	}

	// 상세 패널 한 줄 만들기
	FText TextOrDash(const FString& Text)
	{
		return Text.IsEmpty() ? Dash : FText::FromString(Text);
	}

	// "합격" / "불합격 · 앞바퀴 깨짐" / 검사를 못 했으면 이유만 / 검사 전이면 –
	FText InspectionText(const FBodyState& Body)
	{
		const TCHAR* Head = Body.Result == EInspectionResult::Ok ? TEXT("합격")
			: Body.Result == EInspectionResult::Ng ? TEXT("불합격")
			: Body.Reasons.IsEmpty() ? TEXT("") : TEXT("검사 못 함");
		return TextOrDash(Body.Reasons.IsEmpty() ? FString(Head) : FString(Head) + TEXT(" · ") + Body.Reasons);
	}

	FTwinDetailRow Row(const FText& Label, const FText& Value, const FLinearColor& Color = TextDefault)
	{
		FTwinDetailRow Result;
		Result.Label = Label;
		Result.Value = Value;
		Result.ValueColor = Color;
		return Result;
	}
}

// 05-0: wa 번호 → 정지 지점 ID (DA_StationDefs의 Order로 찾음). 없으면 None
FName StationIdForOrder(const UDataTable* StationDefs, int32 Order)
{
	if (!StationDefs || Order < 0)
	{
		return NAME_None;
	}
	for (const FName& Id : StationDefs->GetRowNames())
	{
		const FStationDefRow* Def = FindDef(StationDefs, Id);
		if (Def && Def->Order == Order)
		{
			return Id;
		}
	}
	return NAME_None;
}

// 05-0: 램프 글자색 (꺼짐·모름은 기본색)
FLinearColor LampTextColor(ELampState Lamp)
{
	switch (Lamp)
	{
	case ELampState::YellowBlink: return StaleOrange;
	case ELampState::Green:       return FLinearColor(0.02f, 0.50f, 0.25f, 1.0f);
	case ELampState::Red:
	case ELampState::RedBlink:    return FLinearColor(0.80f, 0.05f, 0.10f, 1.0f);
	default:                      return TextDefault;
	}
}

// =====================================================================
// 정지 지점 정의
// =====================================================================

// DataTable의 행 이름들을 Order 순서로 정렬해서 돌려줌
TArray<FName> UTwinViewLibrary::GetStationIdsInOrder(const UDataTable* StationDefs)
{
	TArray<FName> Ids;
	if (!StationDefs)
	{
		return Ids;
	}

	Ids = StationDefs->GetRowNames();
	Ids.Sort([StationDefs](const FName& A, const FName& B)
		{
			const FStationDefRow* DefA = FindDef(StationDefs, A);
			const FStationDefRow* DefB = FindDef(StationDefs, B);
			return (DefA ? DefA->Order : 0) < (DefB ? DefB->Order : 0);
		});
	return Ids;
}

// "프레스" (P1 같은 번호는 붙이지 않음)
FText UTwinViewLibrary::GetStationName(const UDataTable* StationDefs, FName StationId)
{
	static const TMap<FName, FText> Names = {
		{ FName(TEXT("LOAD")), LOCTEXT("StLoad", "출발") },
		{ FName(TEXT("P1")),   LOCTEXT("StP1", "프레스") },
		{ FName(TEXT("P2")),   LOCTEXT("StP2", "차체") },
		{ FName(TEXT("P3")),   LOCTEXT("StP3", "도장") },
		{ FName(TEXT("P4")),   LOCTEXT("StP4", "의장") },
		{ FName(TEXT("INSP")), LOCTEXT("StInsp", "검사") },
	};
	if (const FText* Name = Names.Find(StationId))
	{
		return *Name;
	}
	const FStationDefRow* Def = FindDef(StationDefs, StationId);
	return Def ? Def->DisplayName : NameOrDash(StationId);
}

// "2 차체" (순서 번호 + 이름)
FText UTwinViewLibrary::GetStationTitle(const UDataTable* StationDefs, FName StationId)
{
	const FStationDefRow* Def = FindDef(StationDefs, StationId);
	if (!Def)
	{
		return GetStationName(StationDefs, StationId);
	}
	return FText::Format(
		LOCTEXT("StationTitle", "{0} {1}"),
		FText::AsNumber(Def->Order),
		GetStationName(StationDefs, StationId));
}

// =====================================================================
// 목록 한 줄
// =====================================================================

void UTwinViewLibrary::GetStationRowView(
	const UObject* WorldContextObject,
	const UDataTable* StationDefs,
	FName StationId,
	FText& Title,
	FText& StateText,
	FLinearColor& StateColor,
	FLinearColor& ZoneColor)
{
	Title = GetStationTitle(StationDefs, StationId);

	const FStationDefRow* Def = FindDef(StationDefs, StationId);
	ZoneColor = Def ? Def->ZoneColor : FLinearColor::White;

	FStationState State;
	const UFactoryStateSubsystem* Store = GetStore(WorldContextObject);
	if (!Store || !Store->GetStationState(StationId, State))
	{
		// 출발 칸에는 연결할 장치가 없다. 나머지는 값을 못 받았으면 끊긴 것과 같게 보여 준다
		const bool bNoDevice = StationId == TEXT("LOAD");
		StateText = bNoDevice ? Dash : UFactoryStateSubsystem::GetConnectionLabel(EDataFreshness::Offline);
		StateColor = bNoDevice ? AgvStopped : OfflineGray;
		return;
	}

	// 연결이 정상이면 작업 상태, 아니면 연결 상태를 보여 줌
	StateText = (State.Connection == EDataFreshness::Online)
		? UFactoryStateSubsystem::GetOperationLabel(State.Operation)
		: UFactoryStateSubsystem::GetConnectionLabel(State.Connection);
	StateColor = StationColor(State);
}

void UTwinViewLibrary::GetAgvRowView(
	const UObject* WorldContextObject,
	const UDataTable* StationDefs,
	FName AgvId,
	FText& Title,
	FText& StateText,
	FLinearColor& StateColor)
{
	Title = NameOrDash(AgvId);

	FAgvState State;
	const UFactoryStateSubsystem* Store = GetStore(WorldContextObject);
	if (!Store || !Store->GetAgvState(AgvId, State))
	{
		StateText = UFactoryStateSubsystem::GetConnectionLabel(EDataFreshness::Offline);
		StateColor = OfflineGray;
		return;
	}

	if (State.Connection != EDataFreshness::Online)
	{
		StateText = UFactoryStateSubsystem::GetConnectionLabel(State.Connection);
		StateColor = ConnectionColor(State.Connection);
		return;
	}

	if (State.Motion == EAgvMotion::Moving)
	{
		// "이동 · 도장"
		StateText = FText::Format(LOCTEXT("AgvRowMoving", "이동 · {0}"), GetStationName(StationDefs, State.NextStationId));
		StateColor = AgvMoving;
	}
	else
	{
		// "정차 · 차체", 길 중간에 섰으면 "정차 · 길 중간"
		StateText = (!State.bAtStation && !State.LastStationId.IsNone())
			? LOCTEXT("AgvRowStoppedOnWay", "정차 · 길 중간")
			: FText::Format(LOCTEXT("AgvRowStopped", "정차 · {0}"), GetStationName(StationDefs, State.LastStationId));
		StateColor = AgvStopped;
	}
}

// 레벨에 놓인 AGV 액터들의 ID를 이름순으로
TArray<FName> UTwinViewLibrary::GetAgvIdsInWorld(const UObject* WorldContextObject)
{
	TArray<FName> Ids;
	TArray<AActor*> Found;
	UGameplayStatics::GetAllActorsOfClass(WorldContextObject, AAgvActor::StaticClass(), Found);

	for (const AActor* Actor : Found)
	{
		if (const AAgvActor* Agv = Cast<AAgvActor>(Actor))
		{
			Ids.AddUnique(Agv->AgvId);
		}
	}

	Ids.Sort(FNameLexicalLess());
	return Ids;
}

// =====================================================================
// 상세 패널
// =====================================================================

bool UTwinViewLibrary::BuildDetail(
	const UObject* WorldContextObject,
	const UDataTable* StationDefs,
	const FSelectionTarget& Target,
	FText& Title,
	FText& Subtitle,
	TArray<FTwinDetailRow>& Rows)
{
	SCOPE_CYCLE_COUNTER(STAT_TwinBuildDetail);
	Rows.Reset();

	if (!Target.IsSet())
	{
		Title = FText::GetEmpty();
		Subtitle = FText::GetEmpty();
		return false;
	}

	const UFactoryStateSubsystem* Store = GetStore(WorldContextObject);
	const FText NoData = LOCTEXT("NoData", "수신 안 됨");

	switch (Target.Kind)
	{
		// ----- 정지 지점 -----
	case ESelectionKind::Station:
	{
		Title = GetStationTitle(StationDefs, Target.Id);
		Subtitle = LOCTEXT("StationSub", "정지 지점");

		FStationState State;
		if (!Store || !Store->GetStationState(Target.Id, State))
		{
			Rows.Add(Row(LOCTEXT("Operation", "작업 상태"), Dash));
			Rows.Add(Row(LOCTEXT("Connection", "연결"), Target.Id == TEXT("LOAD") ? LOCTEXT("NoDevice", "연결할 장치 없음")
				: UFactoryStateSubsystem::GetConnectionLabel(EDataFreshness::Offline), OfflineGray));
			return true;
		}

		Rows.Add(Row(
			LOCTEXT("Operation", "작업 상태"),
			UFactoryStateSubsystem::GetOperationLabel(State.Operation),
			StationTextColor(State)));

		// 1. 램프 상태
		FText LampText = Dash;

		switch (State.Lamp)
		{
		case ELampState::Off:
			LampText = LOCTEXT("LampOff", "0 꺼짐");
			break;

		case ELampState::YellowBlink:
			LampText = LOCTEXT("LampYellowBlink", "Yb 노랑 깜빡임");
			break;

		case ELampState::Green:
			LampText = LOCTEXT("LampGreen", "G 초록");
			break;

		case ELampState::Red:
			LampText = LOCTEXT("LampRed", "R 빨강");
			break;

		case ELampState::RedBlink:
			LampText = LOCTEXT("LampRedBlink", "Rb 빨강 깜빡임");
			break;

		default:
			break;
		}

		Rows.Add(Row(
			LOCTEXT("Lamp", "램프"),
			LampText,
			LampTextColor(State.Lamp)));

		// 2. 작업 번호
		Rows.Add(Row(
			LOCTEXT("JobId", "작업 번호"),
			NameOrDash(State.JobId)));

		// 3. 상태 지속 시간
		FText DurationText = Dash;

		if (State.StateSinceSeconds > 0.0)
		{
			const double Duration =
				FPlatformTime::Seconds() - State.StateSinceSeconds;

			DurationText = FText::Format(
				LOCTEXT("StateDuration", "{0}초째"),
				FText::AsNumber(
					FMath::FloorToInt(FMath::Max(0.0, Duration))));
		}

		Rows.Add(Row(
			LOCTEXT("Duration", "상태 지속"),
			DurationText));

		Rows.Add(Row(
			LOCTEXT("Connection", "연결"),
			ConnectionLine(State.Connection, State.LastReceivedSeconds),
			ConnectionColor(State.Connection)));

		Rows.Add(Row(
			LOCTEXT("Source", "데이터 출처"),
			UFactoryStateSubsystem::GetSourceLabel(State.Source)));

		Rows.Add(Row(
			LOCTEXT("Body", "현재 차체"),
			NameOrDash(State.BodyId)));

		// 이 정지 지점에 서 있거나 오는 중인 AGV
		FText AgvText = Dash;
		for (const FAgvState& Agv : Store->GetAllAgvs())
		{
			if (Agv.Motion == EAgvMotion::Stopped && Agv.bAtStation && Agv.LastStationId == Target.Id)
			{
				AgvText = FText::Format(LOCTEXT("AgvHere", "{0} 정차 중"), FText::FromName(Agv.AgvId));
				break;  // 서 있는 AGV가 우선
			}

			if (Agv.Motion == EAgvMotion::Moving && Agv.NextStationId == Target.Id)
			{
				AgvText = FText::Format(LOCTEXT("AgvComing", "{0} 오는 중"), FText::FromName(Agv.AgvId));
			}
		}
		Rows.Add(Row(LOCTEXT("AgvRow", "AGV"), AgvText));
		return true;
	}

	// ----- AGV -----
	case ESelectionKind::Agv:
	{
		Title = FText::FromName(Target.Id);
		Subtitle = LOCTEXT("AgvSub", "운반 로봇");

		FAgvState State;
		if (!Store || !Store->GetAgvState(Target.Id, State))
		{
			Rows.Add(Row(LOCTEXT("Motion", "운행 상태"), NoData, OfflineGray));
			Rows.Add(Row(LOCTEXT("Connection", "연결"), NoData, OfflineGray));
			return true;
		}

		const bool  bMoving = State.Motion == EAgvMotion::Moving;
		const FText LastName = GetStationName(StationDefs, State.LastStationId);
		const FText NextName = State.NextStationId.IsNone()
			? Dash
			: GetStationName(StationDefs, State.NextStationId);

		Rows.Add(Row(
			LOCTEXT("Motion", "운행 상태"),
			bMoving ? LOCTEXT("Moving", "이동 중") : LOCTEXT("Stopped", "정차"),
			bMoving ? AgvMoving : AgvStopped));

		Rows.Add(Row(
			LOCTEXT("Where", "현재 위치"),
			(bMoving || !State.bAtStation)
			? FText::Format(LOCTEXT("Between", "{0} → {1} 사이"), LastName, NextName)
			: FText::Format(LOCTEXT("AtStop", "{0} 정지 위치"), LastName)));

		Rows.Add(Row(LOCTEXT("Next", "목적지 (to)"), NextName));

		// wa: 기다리는 자리 번호 → "1 · 프레스"
		{
			const FName WaitStation = StationIdForOrder(StationDefs, State.WaitAt);
			const FText WaitText = (State.WaitAt < 0)
				? Dash
				: FText::Format(LOCTEXT("WaitAt", "{0} · {1}"),
					FText::AsNumber(State.WaitAt),
					WaitStation.IsNone() ? Dash : GetStationName(StationDefs, WaitStation));
			Rows.Add(Row(LOCTEXT("Wait", "대기 위치 (wa)"), WaitText));
		}

		Rows.Add(Row(
			LOCTEXT("Mode", "운전"),
			UFactoryStateSubsystem::GetAgvModeLabel(State.Mode),
			State.Mode == EAgvMode::Manual ? StaleOrange : TextDefault));

		// 배터리: "4/5칸 · 11.4V". 1칸이면 빨강 + 충전 필요
		{
			FText BatteryText = Dash;
			FLinearColor BatteryColor = TextDefault;
			if (State.BatteryLevel > 0)
			{
				const FText Volt = (State.BatteryVolt > 0.0f)
					? FText::FromString(FString::Printf(TEXT("%.1fV"), State.BatteryVolt))
					: Dash;
				BatteryText = (State.BatteryLevel <= 1)
					? FText::Format(LOCTEXT("BatteryLow", "1/5칸 · {0} · 충전 필요"), Volt)
					: FText::Format(LOCTEXT("Battery", "{0}/5칸 · {1}"), FText::AsNumber(State.BatteryLevel), Volt);
				BatteryColor = (State.BatteryLevel <= 1) ? FLinearColor(0.80f, 0.05f, 0.10f, 1.0f) : TextDefault;
			}
			Rows.Add(Row(LOCTEXT("BatteryRow", "배터리"), BatteryText, BatteryColor));
		}

		// 웹캠 위치: "x 412 · y 233 mm · 87°" / 위치 확인 안 됨 / 중계 끊김 / 웹캠 꺼짐 / 수신 안 됨
		{
			// 실습 07: 중계 상태를 함께 본다 (왜 위치를 모르는지 알려 주려고)
			const UTwinBridgeSubsystem* Bridge = UTwinBridgeSubsystem::Get(WorldContextObject);
			const bool bBridgeOn = Bridge && Bridge->IsEnabled();
			const bool bRelayLost = bBridgeOn && Bridge->IsRelayLost();
			const bool bCameraOff = bBridgeOn && !bRelayLost && !Bridge->IsRelayCameraOk();

			FAgvPose Pose;
			FText PoseText = NoData;
			FLinearColor PoseColor = OfflineGray;
			if (Store->GetAgvPose(Target.Id, Pose))
			{
				const FText Coord = FText::FromString(FString::Printf(
					TEXT("x %.0f · y %.0f mm · %.0f°"), Pose.XMm, Pose.YMm, Pose.YawDeg));
				if (bRelayLost && Bridge->HasEverReceived())
				{
					PoseText = FText::Format(LOCTEXT("PoseRelayLost", "중계 끊김 (마지막 {0})"), Coord);
					PoseColor = StaleOrange;
				}
				else if (bCameraOff)
				{
					PoseText = FText::Format(LOCTEXT("PoseCamOff", "웹캠 꺼짐 (마지막 {0})"), Coord);
					PoseColor = StaleOrange;
				}
				else if (UFactoryStateSubsystem::IsPoseLost(Pose))
				{
					PoseText = FText::Format(LOCTEXT("PoseLost", "위치 확인 안 됨 (마지막 {0})"), Coord);
					PoseColor = StaleOrange;
				}
				else
				{
					PoseText = Coord;
					PoseColor = TextDefault;
				}
			}
			else if (bBridgeOn)
			{
				// 아직 한 번도 못 받음: 중계를 기다리는 중인지, 중계는 오는데 웹캠 값만 없는지
				PoseText = bRelayLost
					? FText::Format(LOCTEXT("PoseWaitRelay", "중계 기다리는 중 · UDP {0}"), FText::FromString(FString::FromInt(Bridge->ListenPort)))
					: LOCTEXT("PoseNoCam", "중계 연결 · 웹캠 값 없음");
			}
			Rows.Add(Row(LOCTEXT("Pose", "웹캠 위치"), PoseText, PoseColor));
		}

		Rows.Add(Row(LOCTEXT("Carrier", "적재 차체"), NameOrDash(State.CarrierBodyId)));
		FBodyState Carried;
		if (!State.CarrierBodyId.IsNone() && Store->GetBodyState(State.CarrierBodyId, Carried))
		{
			Rows.Add(Row(LOCTEXT("CarrierOrder", "주문"), TextOrDash(Carried.OrderText)));
			Rows.Add(Row(LOCTEXT("CarrierResult", "검사 결과"), InspectionText(Carried)));
		}

		Rows.Add(Row(
			LOCTEXT("Connection", "연결"),
			ConnectionLine(State.Connection, State.LastReceivedSeconds),
			ConnectionColor(State.Connection)));

		Rows.Add(Row(
			LOCTEXT("Source", "데이터 출처"),
			UFactoryStateSubsystem::GetSourceLabel(State.Source)));
		return true;
	}


	// ----- 차체 (실습 08: /state bodies) -----
	case ESelectionKind::Body:
	{
		Title = FText::FromName(Target.Id);
		Subtitle = LOCTEXT("BodySub", "차체");

		FBodyState Body;
		if (Store && Store->GetBodyState(Target.Id, Body))
		{
			FText StateText;
			FLinearColor StateColor;
			bool bOutline = false;
			FText Ignored;
			GetBodyRowView(WorldContextObject, StationDefs, Target.Id, Ignored, StateText, StateColor, bOutline);
			Rows.Add(Row(LOCTEXT("BodyState", "차체 상태"), UFactoryStateSubsystem::GetBodyStateLabel(Body.State), StateColor));
			Rows.Add(Row(LOCTEXT("BodyOrder", "주문"), TextOrDash(Body.OrderText)));
			Rows.Add(Row(LOCTEXT("BodyResult", "검사 결과"), InspectionText(Body)));
		}
		else
		{
			Rows.Add(Row(LOCTEXT("BodyState", "차체 상태"), NoData, OfflineGray));
		}

		// 이 차체가 최근 이벤트에 남긴 기록 (시간 + 이벤트). 최신이 위
		const UTwinAlarmSubsystem* Alarms = UTwinAlarmSubsystem::Get(WorldContextObject);
		const TArray<FTwinEvent> History = Alarms ? Alarms->GetEventsForBody(Target.Id) : TArray<FTwinEvent>();
		Rows.Add(Row(LOCTEXT("BodyHistory", "이벤트 기록"), History.IsEmpty()
			? LOCTEXT("BodyHistoryNone", "아직 없음")
			: FText::Format(LOCTEXT("BodyHistoryCount", "{0}건"), History.Num())));
		for (const FTwinEvent& Event : History)
		{
			Rows.Add(Row(FormatClock(Event.At), Event.Text, Event.bWarning ? StaleOrange : TextDefault));
		}
		return true;
	}

	default:
		Title = FText::GetEmpty();
		Subtitle = FText::GetEmpty();
		return false;
	}
}

// =====================================================================
// 상태바
// =====================================================================

// "0.4초 전" / "12초 전"
FText UTwinViewLibrary::FormatAge(double LastReceivedSeconds)
{
	if (LastReceivedSeconds <= 0.0)
	{
		return LOCTEXT("NoData", "수신 안 됨");
	}

	const double Age = FMath::Max(0.0, FPlatformTime::Seconds() - LastReceivedSeconds);
	const FString Text = (Age < 10.0)
		? FString::Printf(TEXT("%.1f초 전"), Age)
		: FString::Printf(TEXT("%d초 전"), FMath::FloorToInt(Age));
	return FText::FromString(Text);
}

FText UTwinViewLibrary::GetLastReceiveText(const UObject* WorldContextObject)
{
	const UFactoryStateSubsystem* Store = GetStore(WorldContextObject);
	return FormatAge(Store ? Store->GetLatestReceivedSeconds() : 0.0);
}

FText UTwinViewLibrary::GetClockText()
{
	// 이 PC의 현지 시각. 로그 저장은 나중에 UTC로 따로 함
	return FText::FromString(FDateTime::Now().ToString(TEXT("%H:%M:%S")) + TEXT(" KST"));
}

FLinearColor UTwinViewLibrary::GetSelectionColor()
{
	return FLinearColor(0.015f, 0.028f, 0.11f, 1.0f); // 진한 남색 (#20305F)
}

// =====================================================================
// 실습 08: 알림 · 이벤트 · 차체
// =====================================================================

FText UTwinViewLibrary::GetEntityName(const UDataTable* StationDefs, FName EntityId)
{
	if (EntityId == TEXT("SERVER")) { return LOCTEXT("EntServer", "서버"); }
	if (EntityId == TEXT("RELAY"))  { return LOCTEXT("EntRelay", "중계"); }
	return GetStationName(StationDefs, EntityId); // 정지 지점이 아니면 ID 그대로
}

bool UTwinViewLibrary::SelectEntity(const UObject* WorldContextObject, FName EntityId)
{
	const UFactoryStateSubsystem* Store = GetStore(WorldContextObject);
	const UGameInstance* GameInstance = UGameplayStatics::GetGameInstance(WorldContextObject);
	USelectionSubsystem* Selection = GameInstance ? GameInstance->GetSubsystem<USelectionSubsystem>() : nullptr;
	if (!Store || !Selection || EntityId.IsNone())
	{
		return false;
	}

	FStationState Station;
	FAgvState Agv;
	FBodyState Body;
	if (Store->GetStationState(EntityId, Station)) { Selection->SelectStation(EntityId); return true; }
	if (Store->GetAgvState(EntityId, Agv))         { Selection->SelectAgv(EntityId);     return true; }
	if (Store->GetBodyState(EntityId, Body))       { Selection->SelectBody(EntityId);    return true; }
	return false; // SERVER · RELAY 처럼 고를 대상이 없는 것
}

void UTwinViewLibrary::GetBodyProgress(const UDataTable* StationDefs, const FBodyState& Body, int32& Step, int32& Total)
{
	Total = StationDefs ? StationDefs->GetRowNames().Num() : 6;
	const FStationDefRow* Def = FindDef(StationDefs, Body.LastDoneStationId);
	Step = Def ? FMath::Clamp(Def->Order + 1, 0, Total) : 0;
}

FName UTwinViewLibrary::FindBodyLocation(const UObject* WorldContextObject, const UDataTable* StationDefs, FName BodyId, bool& bAtStation)
{
	bAtStation = false;
	const UFactoryStateSubsystem* Store = GetStore(WorldContextObject);
	if (!Store || BodyId.IsNone())
	{
		return NAME_None;
	}

	// 정지 지점이 "지금 이 차체로 일한다"고 하면 그곳 (작업·대기·완료 중)
	for (const FName& StationId : GetStationIdsInOrder(StationDefs))
	{
		FStationState State;
		if (Store->GetStationState(StationId, State) && State.BodyId == BodyId)
		{
			bAtStation = true;
			return StationId;
		}
	}
	// 아니면 실린 AGV
	for (const FAgvState& Agv : Store->GetAllAgvs())
	{
		if (Agv.CarrierBodyId == BodyId)
		{
			return Agv.AgvId;
		}
	}
	return NAME_None;
}

void UTwinViewLibrary::GetBodyRowView(const UObject* WorldContextObject, const UDataTable* StationDefs, FName BodyId,
	FText& Title, FText& StateText, FLinearColor& StateColor, bool& bOutline)
{
	Title = NameOrDash(BodyId);
	bOutline = false;

	FBodyState Body;
	const UFactoryStateSubsystem* Store = GetStore(WorldContextObject);
	if (!Store || !Store->GetBodyState(BodyId, Body))
	{
		StateText = LOCTEXT("NoData", "수신 안 됨");
		StateColor = OfflineGray;
		return;
	}

	// 검사 결과가 있으면 결과가 먼저 (불합격은 빨강 대신 진한 외곽선: 장비 오류와 구분)
	if (Body.Result == EInspectionResult::Ng)
	{
		StateText = LOCTEXT("BodyNg", "불합격");
		StateColor = TextDefault;
		bOutline = true;
		return;
	}

	if (Body.State == TEXT("RUN"))
	{
		// "차체 · 3/6" (어디 있는지 모르면 "3/6")
		int32 Step = 0;
		int32 Total = 0;
		GetBodyProgress(StationDefs, Body, Step, Total);
		bool bAtStation = false;
		const FName Where = FindBodyLocation(WorldContextObject, StationDefs, BodyId, bAtStation);
		const FText Progress = FText::Format(LOCTEXT("BodyProgress", "{0}/{1}"), Step, Total);
		StateText = bAtStation
			? FText::Format(LOCTEXT("BodyRunAt", "{0} · {1}"), GetStationName(StationDefs, Where), Progress)
			: Progress;
		StateColor = AgvMoving; // 진행 = 파랑 (WORK와 같은 계열)
		return;
	}

	if (Body.Result == EInspectionResult::Ok)
	{
		StateText = LOCTEXT("BodyOk", "합격");
		StateColor = FLinearColor(0.02f, 0.50f, 0.25f, 1.0f);
		return;
	}

	StateText = UFactoryStateSubsystem::GetBodyStateLabel(Body.State);
	StateColor = (Body.State == TEXT("HOLD") || Body.State == TEXT("STOP")) ? StaleOrange : AgvStopped;
}

FText UTwinViewLibrary::FormatClock(const FDateTime& Time)
{
	return FText::FromString(Time.ToString(TEXT("%H:%M:%S")));
}

void UTwinViewLibrary::GetAgvMarkerForStation(const UObject* WorldContextObject, FName StationId,
	FText& Text, bool& bVisible, bool& bHere)
{
	Text = FText::GetEmpty();
	bVisible = false;
	bHere = false;

	const UFactoryStateSubsystem* Store = GetStore(WorldContextObject);
	if (!Store)
	{
		return;
	}

	for (const FAgvState& Agv : Store->GetAllAgvs())
	{
		// v0.2 mv: 이동/정지 두 가지 (Docking 없음). 정지면 at(LastStationId), 이동이면 to(NextStationId)
		const bool bMoving = Agv.Motion == EAgvMotion::Moving;
		if (!bMoving && Agv.bAtStation && Agv.LastStationId == StationId)
		{
			Text = FText::Format(LOCTEXT("MarkHere", "▲ {0}"), FText::FromName(Agv.AgvId));
			bVisible = true;
			bHere = true;
			return; // 서 있는 AGV가 우선
		}
		if (bMoving && Agv.NextStationId == StationId)
		{
			Text = FText::Format(LOCTEXT("MarkComing", "→ {0}"), FText::FromName(Agv.AgvId));
			bVisible = true;
		}
	}
}

#undef LOCTEXT_NAMESPACE
