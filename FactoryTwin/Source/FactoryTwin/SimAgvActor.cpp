#include "SimAgvActor.h"

#include "Components/SceneComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Animation/AnimationAsset.h"
#include "Kismet/GameplayStatics.h"
#include "FactoryMap.h"
#include "FactoryTypes.h"
#include "SimulationSubsystem.h"
#include "AgvActor.h"
#include "Components/WidgetComponent.h"
#include "TwinSimLabelWidget.h"
#include "TwinViewLibrary.h"

ASimAgvActor::ASimAgvActor()
{
	PrimaryActorTick.bCanEverTick = true;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	// AAgvActor와 같은 방향·배율 (모델 앞 -Y → 진행 방향 +X)
	AgvMesh = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("AgvMesh"));
	AgvMesh->SetupAttachment(SceneRoot);
	AgvMesh->SetRelativeRotation(FRotator(0.0f, FactoryModel::AgvYaw, 0.0f));
	AgvMesh->SetRelativeScale3D(FVector(FactoryModel::Scale));
	AgvMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision); // 클릭 선택에 걸리지 않게

	Label = CreateDefaultSubobject<UTextRenderComponent>(TEXT("Label"));
	Label->SetupAttachment(SceneRoot);
	Label->SetRelativeLocation(FVector(0.0f, 0.0f, 30.0f * FactoryModel::MapToWorld));
	Label->SetHorizontalAlignment(EHTA_Center);
	Label->SetWorldSize(6.0f * FactoryModel::MapToWorld);
	Label->SetTextRenderColor(FColor(0, 140, 150));
	Label->SetVisibility(false);
	ScreenLabel=CreateDefaultSubobject<UWidgetComponent>(TEXT("ScreenLabel"));
	ScreenLabel->SetupAttachment(SceneRoot);
	// Keep vehicle labels below the station badge band in the overview camera.
	ScreenLabel->SetRelativeLocation(FVector(0,0,12*FactoryModel::MapToWorld));
	ScreenLabel->SetWidgetSpace(EWidgetSpace::Screen);
	ScreenLabel->SetDrawSize(FVector2D(180,24));
	ScreenLabel->SetWidgetClass(UTwinSimLabelWidget::StaticClass());
	ScreenLabel->SetCollisionEnabled(ECollisionEnabled::NoCollision);
}

void ASimAgvActor::CopyAppearance(AAgvActor* Source)
{
    if(!Source) return;
    auto* Mesh=Source->FindComponentByClass<USkeletalMeshComponent>(); if(!Mesh) return;
    AgvMesh->SetSkeletalMeshAsset(Mesh->GetSkeletalMeshAsset());
    for(int32 I=0;I<Mesh->GetNumMaterials();++I) AgvMesh->SetMaterial(I,Mesh->GetMaterial(I));
    AgvMesh->SetRelativeTransform(Mesh->GetRelativeTransform());
    MoveAnim=Source->MoveAnim; IdleAnim=Source->IdleAnim;
}
void ASimAgvActor::BeginPlay()
{
	Super::BeginPlay();
	Map = Cast<AFactoryMap>(UGameplayStatics::GetActorOfClass(this, AFactoryMap::StaticClass()));
	SetActorHiddenInGame(true); // 시뮬레이션 모드에서 결과가 있을 때만 보임
}

void ASimAgvActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	USimulationSubsystem* Sim = USimulationSubsystem::Get(this);
	const bool bShow = Sim && Map
		&& Sim->GetMode() == ETwinViewMode::Simulation
		&& Sim->HasResult()
		&& SimAgvId <= Sim->GetSelectedAgvCount();

	if (IsHidden() == bShow)
	{
		SetActorHiddenInGame(!bShow);
	}
	if (!bShow)
	{
		return;
	}

	const double T = Sim->GetTimeSec();
	FSimSegment Seg;
	int32 QueueIndex = 0;
	if (!Sim->GetAgvSegmentAt(SimAgvId, T, Seg, QueueIndex))
	{
		return;
	}

	bool bMoving = false;
	const float D = DistanceFor(Seg, QueueIndex, T, bMoving);
	SetActorLocationAndRotation(Map->GetLocationAtDistance(D), Map->GetRotationAtDistance(D));
	SetAnimMoving(bMoving && Sim->IsPlaying());

	static const TCHAR* TypeText[] = { TEXT("MOVE"), TEXT("WAIT"), TEXT("BLOCK"), TEXT("WORK") };
	const FName Where = (Seg.Type == ESimSegmentType::Move) ? Seg.To : Seg.StationId;
	if(auto* Badge=Cast<UTwinSimLabelWidget>(ScreenLabel->GetUserWidgetObject()))
		Badge->SetLabel(FString::Printf(TEXT("SIM-%d  %s %s"),SimAgvId,*UTwinViewLibrary::GetStationName(nullptr,Where).ToString(),TypeText[static_cast<uint8>(Seg.Type)]));
}

float ASimAgvActor::DistanceFor(const FSimSegment& Seg, int32 QueueIndex, double T, bool& bOutMoving) const
{
    bOutMoving=false;
    if(Seg.bHasPathDistance)
    {
        const double A=FMath::Clamp((T-Seg.StartSec)/(Seg.EndSec-Seg.StartSec),0.0,1.0);
        bOutMoving=Seg.EndDistanceCm>Seg.StartDistanceCm && A<1.0;
        return Map->WrapDistance(FMath::Lerp(Seg.StartDistanceCm,Seg.EndDistanceCm,A)*FactoryModel::MapToWorld);
    }
	switch (Seg.Type)
	{
	case ESimSegmentType::Move:
	{
		if (!Map->HasStop(Seg.From) || !Map->HasStop(Seg.To))
		{
			return 0.0f;
		}
		// 진행률 0~1. 49초면 (49-40)/(58-40) = 0.5
		const double Alpha = FMath::Clamp((T - Seg.StartSec) / (Seg.EndSec - Seg.StartSec), 0.0, 1.0);
		const float X = Map->GetStopDistance(Seg.From);
		const float Y = Map->GetStopDistance(Seg.To);
		// INSP → LOAD는 고리 끝(0)을 넘어간다: ForwardDistance가 늘 '앞으로 간 거리'를 주고 WrapDistance가 0~길이로 되돌림
		bOutMoving = Alpha < 1.0;
		return Map->WrapDistance(X + static_cast<float>(Alpha) * Map->ForwardDistance(X, Y));
	}
	case ESimSegmentType::Wait:
	{
		// fifo-v1: 정지 지점 뒤로 줄을 선다. (QueueIndex + 1)번째 자리
		const float Stop = Map->GetStopDistance(Seg.StationId);
		const float Back = (QueueIndex + 1) * QueueGapCm * FactoryModel::MapToWorld;
		return Map->WrapDistance(Stop - Back);
	}
	case ESimSegmentType::Block:
	case ESimSegmentType::Work:
	default:
		return Map->GetStopDistance(Seg.StationId);
	}
}

void ASimAgvActor::SetAnimMoving(bool bMoving)
{
	const int8 NewState = bMoving ? 1 : 0;
	if (NewState == AnimState)
	{
		return;
	}
	AnimState = NewState;

	if (UAnimationAsset* Anim = bMoving ? MoveAnim.Get() : IdleAnim.Get())
	{
		AgvMesh->PlayAnimation(Anim, true);
	}
	else
	{
		AgvMesh->Stop();
	}
}
