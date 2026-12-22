// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "FactoryTypes.h"
#include "SelectionSubsystem.h"
#include "TwinViewLibrary.generated.h"

class UDataTable;

// 화면 위젯이 쓰는 "보여 줄 글자와 색" 계산 모음.
// 저장소 값을 읽어 문구로 바꾸기만 하고, 값을 바꾸지는 않는다.
// 값이 없으면 0이나 정상으로 채우지 않고 "–" 또는 "수신 안 됨"으로 둔다 (UI 명세 9장).
UCLASS()
class FACTORYTWIN_API UTwinViewLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()
	
public:
	// ---- 정지 지점 정의 (DA_StationDefs) ----
	// 한 바퀴 순서(Order)대로 정렬한 StationId 목록
	UFUNCTION(BlueprintPure, Category = "Twin|View")
	static TArray<FName> GetStationIdsInOrder(const UDataTable* StationDefs);

	// 실제 공정 이름: P1 → "프레스", INSP → "검사". 정의에 없으면 ID 그대로, None이면 "–".
	// 공정 ID를 화면에 보여 줄 때는 모두 이 함수를 쓴다 (StationDefs는 없어도 됨)
	UFUNCTION(BlueprintPure, Category = "Twin|View")
	static FText GetStationName(const UDataTable* StationDefs, FName StationId);

	// "2 차체" (번호 + 이름)
	UFUNCTION(BlueprintPure, Category = "Twin|View")
	static FText GetStationTitle(const UDataTable* StationDefs, FName StationId);

	// ---- 목록 한 줄 ----
	UFUNCTION(BlueprintCallable, Category = "Twin|View", meta = (WorldContext = "WorldContextObject"))
	static void GetStationRowView(const UObject* WorldContextObject, const UDataTable* StationDefs, FName StationId,
		FText& Title, FText& StateText, FLinearColor& StateColor, FLinearColor& ZoneColor);
	
	UFUNCTION(BlueprintCallable, Category = "Twin|View", meta = (WorldContext = "WorldContextObject"))
	static void GetAgvRowView(const UObject* WorldContextObject, const UDataTable* StationDefs, FName AgvId,
		FText& Title, FText& StateText, FLinearColor& StateColor);
	
	// 레벨에 놓인 AGV 액터들의 AgvId
	UFUNCTION(BlueprintCallable, Category = "Twin|View", meta = (WorldContext = "WorldContextObject"))
	static TArray<FName> GetAgvIdsInWorld(const UObject* WorldContextObject);
	
	// ---- 상세 패널 ----
	// 선택 대상의 제목·부제·항목 줄을 만든다. 선택이 없으면 false
	UFUNCTION(BlueprintCallable, Category = "Twin|View", meta = (WorldContext = "WorldContextObject"))
	static bool BuildDetail(const UObject* WorldContextObject, const UDataTable* StationDefs, const
		FSelectionTarget& Target, FText& Title, FText& Subtitle, TArray<FTwinDetailRow>& Rows);
	
	// ---- 상태바 ----
	// "0.4초 전" / "수신 안 됨". 인자는 FPlatformTime 기준 수신 시각
	UFUNCTION(BlueprintPure, Category = "Twin|View")
	static FText FormatAge(double LastReceivedSeconds);
	
	// 모든 대상 중 가장 최근 수신이 몇 초 전인지
	UFUNCTION(BlueprintCallable, Category = "Twin|View", meta = (WorldContext = "WorldContextObject"))
	static FText GetLastReceiveText(const UObject* WorldContextObject);
	
	// "14:02:31 KST" (이 PC의 현지 시각)
	UFUNCTION(BlueprintPure, Category = "Twin|View")
	static FText GetClockText();
	
	// 선택 표시용 진한 남색
	UFUNCTION(BlueprintPure, Category = "Twin|View")
	static FLinearColor GetSelectionColor();

	// 스트립 칸에 쓰는 AGV 표시. 정차 중이면 "▲ AGV-001"(bHere), 오는 중이면 "→ AGV-001"
	// ---- 실습 08 ----
	// 알림·이벤트의 대상 이름: 정지 지점이면 "차체", SERVER → "서버", RELAY → "중계", 그 밖은 ID
	UFUNCTION(BlueprintPure, Category = "Twin|View")
	static FText GetEntityName(const UDataTable* StationDefs, FName EntityId);

	// ID만 알 때 고르기 (정지 지점 → AGV → 차체 순으로 저장소에서 찾음). 못 찾으면 false
	UFUNCTION(BlueprintCallable, Category = "Twin|View", meta = (WorldContext = "WorldContextObject"))
	static bool SelectEntity(const UObject* WorldContextObject, FName EntityId);

	// 차체 진행: 마지막으로 끝낸 정지 지점의 순서 + 1 (아무것도 안 끝냈으면 0). Total = 정지 지점 수
	UFUNCTION(BlueprintPure, Category = "Twin|View")
	static void GetBodyProgress(const UDataTable* StationDefs, const FBodyState& Body, int32& Step, int32& Total);

	// 차체 목록 한 줄. bOutline = 배지를 외곽선으로 (NG: 품질 결과라 빨강 대신 외곽선)
	UFUNCTION(BlueprintCallable, Category = "Twin|View", meta = (WorldContext = "WorldContextObject"))
	static void GetBodyRowView(const UObject* WorldContextObject, const UDataTable* StationDefs, FName BodyId,
		FText& Title, FText& StateText, FLinearColor& StateColor, bool& bOutline);

	// 이 차체가 지금 있는 곳: 정지 지점(그 지점의 body) → 그 ID, AGV에 실림 → AGV ID, 모름 → None
	UFUNCTION(BlueprintCallable, Category = "Twin|View", meta = (WorldContext = "WorldContextObject"))
	static FName FindBodyLocation(const UObject* WorldContextObject, const UDataTable* StationDefs, FName BodyId, bool& bAtStation);

	// "14:02:27"
	UFUNCTION(BlueprintPure, Category = "Twin|View")
	static FText FormatClock(const FDateTime& Time);

	UFUNCTION(BlueprintCallable, Category = "Twin|View", meta = (WorldContext = "WorldContextObject"))
	static void GetAgvMarkerForStation(const UObject* WorldContextObject, FName StationId,
		FText& Text, bool& bVisible, bool& bHere);
};
