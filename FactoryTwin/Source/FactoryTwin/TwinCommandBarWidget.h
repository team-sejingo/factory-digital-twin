// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "TwinPanelWidget.h"
#include "TwinCommandBarWidget.generated.h"

// 오른쪽 상세 아래의 요청 버튼 자리 (WBP_CommandBar의 부모).
// GT-63: AGV 조작은 현장 HMI에서만 하므로 정지 요청·봤다 버튼을 없앴다.
// WBP_EntityDetail이 아직 이 위젯을 담고 있어서 클래스만 남기고 화면에서는 숨긴다
UCLASS(Abstract)
class FACTORYTWIN_API UTwinCommandBarWidget : public UTwinPanelWidget
{
	GENERATED_BODY()

protected:
	virtual void NativeConstruct() override;
};
