// Fill out your copyright notice in the Description page of Project Settings.


#include "StationActor.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/GameInstance.h"
#include "FactoryStateSubsystem.h"
#include "Kismet/GameplayStatics.h" 
#include "FactoryMap.h"
#include "SelectionRingComponent.h"
#include "TimerManager.h"
#include "Components/WidgetComponent.h"
#include "TwinBadgeWidget.h"

AStationActor::AStationActor()
{
	PrimaryActorTick.bCanEverTick = false;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	ModelRoot = CreateDefaultSubobject<USceneComponent>(TEXT("ModelRoot"));
	ModelRoot->SetupAttachment(SceneRoot);

	BodyMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BodyMesh"));
	BodyMesh->SetupAttachment(ModelRoot);
	BodyMesh->SetCollisionProfileName(TEXT("BlockAllDynamic"));

	LampMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("LampMesh"));
	LampMesh->SetupAttachment(ModelRoot);
	LampMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	BodyMesh->SetMobility(EComponentMobility::Movable);
	LampMesh->SetMobility(EComponentMobility::Movable);

	SelectionRing = CreateDefaultSubobject<USelectionRingComponent>(TEXT("SelectionRing"));
	SelectionRing->SetupAttachment(SceneRoot);
	SelectionRing->RingRadius = 17.0f * FactoryModel::MapToWorld;

	// 상태 배지. 화면 공간이라 카메라를 늘 바라보고 글자 크기가 그대로. 3D 클릭을 막지 않음
	Badge = CreateDefaultSubobject<UWidgetComponent>(TEXT("Badge"));
	Badge->SetupAttachment(SceneRoot);
	Badge->SetWidgetSpace(EWidgetSpace::Screen);
	Badge->SetDrawSize(FVector2D(132.0f, 26.0f));
	Badge->SetPivot(FVector2D(0.5f, 1.0f)); // 아래 가운데가 기둥 꼭대기에 오게
	Badge->SetCollisionEnabled(ECollisionEnabled::NoCollision);
}

void AStationActor::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	PlaceModelRoot(); // 에디터에서 배치·수정할 때도 모델이 제자리에 보이도록
}

void AStationActor::PlaceModelRoot()
{
	if (bUseMapModels)
	{
		// 액터 위치·회전과 상관없이 맵 모델 기준에 고정
		ModelRoot->SetUsingAbsoluteLocation(true);
		ModelRoot->SetUsingAbsoluteRotation(true);
		ModelRoot->SetUsingAbsoluteScale(true);
		ModelRoot->SetWorldLocationAndRotation(FactoryModel::Origin(), FRotator::ZeroRotator);
		ModelRoot->SetWorldScale3D(FVector(FactoryModel::Scale));
	}
	else
	{
		// 액터를 그대로 따라감
		ModelRoot->SetUsingAbsoluteLocation(false);
		ModelRoot->SetUsingAbsoluteRotation(false);
		ModelRoot->SetUsingAbsoluteScale(false);
		ModelRoot->SetRelativeTransform(FTransform::Identity);
	}
}

void AStationActor::BeginPlay()
{
	Super::BeginPlay();

	PlaceModelRoot();

	LampMID = LampMesh->CreateDynamicMaterialInstance(0);
	if (!LampMID)
	{
		UE_LOG(LogTemp, Warning, TEXT("%s: Check LampMesh material."), *GetName());
	}

	// 아직 데이터 없음: 저장소에 이 공정이 생기기 전까지 OFFLINE으로 보임
	ViewState = FStationState();
	ViewState.StationId = StationId;

	if (UGameInstance* GameInstance = GetGameInstance())
	{
		if (UFactoryStateSubsystem* Store = GameInstance->GetSubsystem<UFactoryStateSubsystem>())
		{
			Store->OnStationChanged.AddDynamic(this, &AStationActor::HandleStationChanged);
			FStationState Existing;
			if (Store->GetStationState(StationId, Existing))
			{
				ViewState = Existing;
			}
		}
	}

	ApplyVisual();

	// 05-0에서 빠진 줄: 깜빡이는 램프(Yb·Rb)용 타이머. 깜빡이지 않는 램프면 아무것도 하지 않음
	GetWorldTimerManager().SetTimer(BlinkTimer, this, &AStationActor::ToggleBlink, 0.5f, true);

	// 선택 고리를 이 공정의 정지 지점 바닥에 두고, 선택 상태에 연결
	if (const AFactoryMap* Map = Cast<AFactoryMap>(UGameplayStatics::GetActorOfClass(this,
		AFactoryMap::StaticClass())))
	{
		if (Map->HasStop(StationId))
		{
			SelectionRing->SetWorldLocation(Map->GetStopLocation(StationId) + FVector(0.0f, 0.0f, 0.5f));
		}
	}
	SelectionRing->Bind(ESelectionKind::Station, StationId);

	// 배지를 기둥 꼭대기 위에 두고, 이 공정의 ID를 알려 줌.
	// 모델 기준점이 매트 중앙이라 액터 위치가 아니라 모델의 경계 상자로 자리를 잡는다.
	// 실습 08: 가로 위치는 상태등(LampMesh, 기둥 꼭대기)에 맞춘다. 전에는 기둥+팔 전체 상자의 가운데라
	// ㄱ자 팔 중간에 떠서 옆 설비를 가렸고, 그 배지를 누르면 엉뚱한 설비가 골라졌다
	if (BodyMesh->GetStaticMesh())
	{
		const FBoxSphereBounds Bounds = BodyMesh->Bounds;
		const FBoxSphereBounds Anchor = LampMesh->GetStaticMesh() ? LampMesh->Bounds : Bounds;
		const FVector2D Offset = BadgeOffsetCm * FactoryModel::MapToWorld;
		Badge->SetWorldLocation(FVector(
			Anchor.Origin.X + Offset.X,
			Anchor.Origin.Y + Offset.Y,
			Bounds.Origin.Z + Bounds.BoxExtent.Z + BadgeGapCm * FactoryModel::MapToWorld));
	}
	else
	{
		Badge->SetRelativeLocation(FVector(0.0f, 0.0f, 30.0f * FactoryModel::MapToWorld));
	}
	Badge->InitWidget();
	if (UTwinBadgeWidget* BadgeWidget = Cast<UTwinBadgeWidget>(Badge->GetUserWidgetObject()))
	{
		BadgeWidget->BindStation(StationId);
	}
}

void AStationActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	GetWorldTimerManager().ClearTimer(BlinkTimer); // 05-0에서 빠진 줄
	if (UGameInstance* GameInstance = GetGameInstance())
	{
		if (UFactoryStateSubsystem* Store = GameInstance->GetSubsystem<UFactoryStateSubsystem>())
		{
			Store->OnStationChanged.RemoveDynamic(this, &AStationActor::HandleStationChanged);
		}
	}
	Super::EndPlay(EndPlayReason);
}

void AStationActor::HandleStationChanged(const FStationState& NewState)
{
	if (NewState.StationId != StationId)
	{
		return; // 다른 공정 소식
	}
	ViewState = NewState;
	ApplyVisual();
}

void AStationActor::SetSimOverride(bool bEnabled)
{
    bSimOverride=bEnabled; ApplyVisual();
}
void AStationActor::ApplySimOperation(EOperationState Operation)
{
    if(SimOperation==Operation) return;
    SimOperation=Operation; ApplyVisual();
}
void AStationActor::ApplyVisual()
{
    FStationState Display=ViewState;
    if(bSimOverride)
    {
        Display.Operation=SimOperation;
        Display.Lamp=SimOperation==EOperationState::Working?ELampState::Green:SimOperation==EOperationState::Complete?ELampState::YellowBlink:ELampState::Off;
        Display.Connection=EDataFreshness::Online;
    }
	if (LampMID)
	{
		LampMID->SetVectorParameterValue(
			TEXT("StatusColor"),
			UFactoryStateSubsystem::GetLampColor(Display, bBlinkOn));
	}
}

void AStationActor::ToggleBlink()
{
	if (!(bSimOverride ? SimOperation==EOperationState::Complete : UFactoryStateSubsystem::IsLampBlinking(ViewState.Lamp)))
	{
		bBlinkOn = true; // 깜빡이지 않는 램프는 늘 켜진 쪽
		return;
	}
	bBlinkOn = !bBlinkOn;
	ApplyVisual();
}