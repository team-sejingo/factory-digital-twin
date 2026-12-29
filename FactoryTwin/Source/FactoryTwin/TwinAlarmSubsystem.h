// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Containers/Ticker.h"
#include "FactoryTypes.h"
#include "TwinAlarmSubsystem.generated.h"

// 알림 목록이 바뀌었을 때 (줄이 생김 · 단계가 바뀜 · 해제됨)
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnTwinAlarmsChanged);
// 최근 이벤트가 하나 들어왔을 때
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnTwinEventAdded, const FTwinEvent&, Event);

// 실습 08: 아래 알림(WBP_AlarmList)과 최근 이벤트(WBP_EventTicker)가 읽는 곳.
//
// 알림은 두 갈래가 한 목록에 섞인다.
//  - 현장 이상: /state faults (Pi5가 판정, 코드 E/F/C, 단계 발생·봤다·해제). FactoryApiSubsystem이 SyncFieldFaults로 넣음
//  - 트윈 알림: 트윈이 스스로 판정 (서버 끊김, 중계 끊김, 웹캠 꺼짐, 위치 확인 안 됨, 공정·AGV 끊김, 배터리 1칸).
//    0.5초마다 조건을 다시 보고, 조건이 풀리면 '해제'로 바꾼다
//
// 이벤트는 서버가 이벤트 흐름을 주지 않으므로 저장소 방송(OnStationChanged·OnAgvChanged)에서
// "값이 바뀐 순간"을 골라 만든다. 차체 기준이라 차체와 관계없는 일(서버 끊김, 빈 AGV 이동 등)은 남기지 않는다.
UCLASS()
class FACTORYTWIN_API UTwinAlarmSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	static UTwinAlarmSubsystem* Get(const UObject* WorldContextObject);

	// 화면 순서: 활성(발생·봤다)이 위, 그 안에서 최근이 위. 해제된 것은 아래
	UFUNCTION(BlueprintPure, Category = "Twin|Alarm")
	TArray<FTwinAlarm> GetAlarms() const;

	// Active = 해제 안 된 것 전부, Unseen = 현장 이상 중 '발생'(아직 아무도 안 봄)
	UFUNCTION(BlueprintPure, Category = "Twin|Alarm")
	void GetAlarmCounts(int32& Active, int32& Unseen) const;

	// 이 대상에 '발생' 단계 현장 이상이 있는지 (SEEN 버튼 판단용)
	UFUNCTION(BlueprintPure, Category = "Twin|Alarm")
	bool HasRaisedFieldFault(FName EntityId) const;

	// 최신이 앞 (C++ 전용: 복사하지 않으려고 참조로 돌려줌)
	const TArray<FTwinEvent>& GetEvents() const { return Events; }

	// 이 차체의 지난 이벤트. 최신이 앞
	TArray<FTwinEvent> GetEventsForBody(FName BodyId) const;

	// FactoryApiSubsystem이 /state를 받을 때마다 부른다. 목록에 없는 현장 이상은 지운다
	void SyncFieldFaults(const TArray<FTwinAlarm>& Faults);

	// BodyId가 None이면 남기지 않는다
	UFUNCTION(BlueprintCallable, Category = "Twin|Alarm")
	void AddEvent(FName EntityId, FName BodyId, const FText& Text, bool bWarning);

	// 현장 코드 설명 (아는 것만). 모르면 빈 글자
	UFUNCTION(BlueprintPure, Category = "Twin|Alarm")
	static FText GetFieldCodeText(FName Code);

	UPROPERTY(BlueprintAssignable, Category = "Twin|Alarm")
	FOnTwinAlarmsChanged OnAlarmsChanged;

	UPROPERTY(BlueprintAssignable, Category = "Twin|Alarm")
	FOnTwinEventAdded OnEventAdded;

	// 지난 차체의 기록까지 볼 수 있게 넉넉히 둔다 (최근 이벤트 칸은 이 중 앞의 50개만 보여 줌)
	static constexpr int32 MaxEvents = 2000;
	// 해제된 트윈 알림은 최근 것 몇 개만 남긴다 (목록이 끝없이 길어지지 않게)
	static constexpr int32 MaxClearedTwinAlarms = 8;

private:
	TArray<FTwinAlarm> Alarms;
	TArray<FTwinEvent> Events;

	// 이벤트를 만들려고 기억해 두는 "직전 값"
	TMap<FName, EOperationState> LastOperation;
	TSet<FName> OnceOnline;   // 한 번이라도 붙었던 공정. 처음부터 꺼져 있던 공정은 끊김 알림을 띄우지 않는다
	TMap<FName, FAgvState> LastAgv;

	FTSTicker::FDelegateHandle TickerHandle;

	// 이 공정·AGV에 지금 있는 차체. 없으면 None
	FName FindBodyFor(FName EntityId) const;

	bool Tick(float DeltaTime);
	void EvaluateTwinAlarms();

	// bActive가 바뀌는 순간에만 줄을 만들거나 해제로 바꾸고 이벤트를 남긴다
	bool SetTwinAlarm(const FString& Key, FName Code, FName EntityId, const FText& Message, bool bActive);
	void TrimClearedTwinAlarms();

	UFUNCTION()
	void HandleStationChanged(const FStationState& State);

	UFUNCTION()
	void HandleAgvChanged(const FAgvState& State);
};
