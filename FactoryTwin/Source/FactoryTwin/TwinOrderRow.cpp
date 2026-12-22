#include "TwinOrderRow.h"
#include "TwinPalette.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/HorizontalBox.h"
#include "Components/TextBlock.h"

void UTwinOrderRow::ShowOrder(const FTwinOrder& Order)
{
    OrderNumber->SetText(FText::FromString(Order.OrderId));
    CarDetails->SetText(FText::FromString(UTwinOrderSubsystem::Name(Order.Model,true)
        + TEXT(" · ") + UTwinOrderSubsystem::Name(Order.Color,true)));
    PaintFill->SetBrushColor(UTwinOrderSubsystem::Paint(Order.Color));
}

void UTwinRunningOrderCard::SetOrder(const FTwinOrder& Order)
{
    ShowOrder(Order);
    BodyNumber->SetText(FText::FromString(Order.BodyId));
    UBorder* Bars[] = {Departure,P1,P2,P3,P4,Inspection};
    const TCHAR* Steps[] = {TEXT("출발"),TEXT("프레스"),TEXT("차체"),TEXT("도장"),TEXT("의장"),TEXT("검사")};
    const int32 Completed=FMath::Clamp(Order.Completed,0,6);
    for(int32 Index=0;Index<6;++Index)
        Bars[Index]->SetBrushColor(Index<Completed ? TwinPalette::Accent() : TwinPalette::Line());
    FString Stage=Completed ? FString(Steps[Completed-1])+TEXT(" 완료") : TEXT("시작 전");
    ProgressText->SetText(FText::FromString(FString::Printf(TEXT("%s · %d/6"),*Stage,Completed)));
}

void UTwinWaitingOrderRow::NativeOnInitialized()
{
    Super::NativeOnInitialized();
    CancelButton->OnClicked.AddUniqueDynamic(this,&UTwinWaitingOrderRow::OpenConfirmation);
    KeepButton->OnClicked.AddUniqueDynamic(this,&UTwinWaitingOrderRow::KeepOrder);
    ConfirmButton->OnClicked.AddUniqueDynamic(this,&UTwinWaitingOrderRow::ConfirmCancellation);
}

void UTwinWaitingOrderRow::SetOrder(const FTwinOrder& Order,int32 Position)
{
    ShowOrder(Order);
    OrderId=Order.OrderId;
    QueueNumber->SetText(FText::FromString(FString::Printf(TEXT("%02d"),Position)));
    KeepOrder();
}

void UTwinWaitingOrderRow::OpenConfirmation()
{
    CancelButton->SetVisibility(ESlateVisibility::Collapsed);
    ConfirmActions->SetVisibility(ESlateVisibility::Visible);
}

void UTwinWaitingOrderRow::KeepOrder()
{
    ConfirmActions->SetVisibility(ESlateVisibility::Collapsed);
    CancelButton->SetVisibility(ESlateVisibility::Visible);
}

void UTwinWaitingOrderRow::ConfirmCancellation()
{
    OnCancelRequested.ExecuteIfBound(OrderId);
}
