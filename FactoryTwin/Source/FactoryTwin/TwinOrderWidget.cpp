#include "TwinOrderWidget.h"
#include "TwinPalette.h"
#include "Components/Button.h"
#include "Components/TextBlock.h"
#include "Components/Image.h"
#include "Components/NativeWidgetHost.h"
#include "Engine/GameInstance.h"
#include "Engine/Texture2D.h"
#include "TwinOrderRow.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"

namespace P=TwinPalette;
using Data=UTwinOrderSubsystem;

void UTwinOrderWidget::NativeConstruct()
{
    Super::NativeConstruct();
    Orders=GetGameInstance()->GetSubsystem<Data>();
    SuvButton->OnClicked.AddUniqueDynamic(this,&UTwinOrderWidget::SelectSuv);
    SedanButton->OnClicked.AddUniqueDynamic(this,&UTwinOrderWidget::SelectSedan);
    RedButton->OnClicked.AddUniqueDynamic(this,&UTwinOrderWidget::SelectRed);
    BlueButton->OnClicked.AddUniqueDynamic(this,&UTwinOrderWidget::SelectBlue);
    WhiteButton->OnClicked.AddUniqueDynamic(this,&UTwinOrderWidget::SelectWhite);
    BlackButton->OnClicked.AddUniqueDynamic(this,&UTwinOrderWidget::SelectBlack);
    RegisterButton->OnClicked.AddUniqueDynamic(this,&UTwinOrderWidget::Submit);
    Orders->OnOrdersChanged.AddUObject(this,&UTwinOrderWidget::RefreshStatus);
    RefreshStatus();
}
void UTwinOrderWidget::NativeDestruct()
{
    if(Orders) Orders->OnOrdersChanged.RemoveAll(this);
    Super::NativeDestruct();
}
void UTwinOrderWidget::SelectSuv() { Model=ETwinCarModel::Suv; Notice.Empty(); RefreshSelection(); }
void UTwinOrderWidget::SelectSedan() { Model=ETwinCarModel::Sedan; Notice.Empty(); RefreshSelection(); }
void UTwinOrderWidget::SelectRed() { Color=ETwinCarColor::Red; Notice.Empty(); RefreshSelection(); }
void UTwinOrderWidget::SelectBlue() { Color=ETwinCarColor::Blue; Notice.Empty(); RefreshSelection(); }
void UTwinOrderWidget::SelectWhite() { Color=ETwinCarColor::White; Notice.Empty(); RefreshSelection(); }
void UTwinOrderWidget::SelectBlack() { Color=ETwinCarColor::Black; Notice.Empty(); RefreshSelection(); }

void UTwinOrderWidget::Submit()
{
    if(!Model.IsSet() || !Color.IsSet()) return;
    auto M=Model.GetValue(); auto C=Color.GetValue();
    Model.Reset(); Color.Reset();
    FString Id=Orders->RegisterOrder(M,C);
    if(Id.IsEmpty()){Model=M; Color=C;}
    else Notice=Id+TEXT(" 주문을 등록했습니다");
    RefreshSelection();
}
void UTwinOrderWidget::RefreshSelection()
{
    SuvButton->SetBackgroundColor(Model.IsSet() && Model.GetValue()==ETwinCarModel::Suv ? P::Selected() : P::CardBg());
    SedanButton->SetBackgroundColor(Model.IsSet() && Model.GetValue()==ETwinCarModel::Sedan ? P::Selected() : P::CardBg());
    RedButton->SetBackgroundColor(Color.IsSet() && Color.GetValue()==ETwinCarColor::Red ? P::Selected() : P::CardBg());
    BlueButton->SetBackgroundColor(Color.IsSet() && Color.GetValue()==ETwinCarColor::Blue ? P::Selected() : P::CardBg());
    WhiteButton->SetBackgroundColor(Color.IsSet() && Color.GetValue()==ETwinCarColor::White ? P::Selected() : P::CardBg());
    BlackButton->SetBackgroundColor(Color.IsSet() && Color.GetValue()==ETwinCarColor::Black ? P::Selected() : P::CardBg());
    UTexture2D* Texture=nullptr;
    if(Model.IsSet())
    {
        FString Key=Data::Name(Model.GetValue(),false)+TEXT("_")+Data::Name(Color.Get(ETwinCarColor::White),false);
        if(!Textures.Contains(Key))
        {
            auto* Loaded=LoadObject<UTexture2D>(nullptr,*FString::Printf(TEXT("/Game/UI/Twin/Textures/Cars/%s.%s"),*Key,*Key));
            Textures.Add(Key,Loaded);
            if(!Loaded){UE_LOG(LogTemp,Warning,TEXT("[TwinOrder] 이미지 없음: %s"),*Key);}
        }
        Texture=Textures[Key];
    }
    PreviewImage->SetBrushFromTexture(Texture,false);
    PreviewImage->SetRenderOpacity(Color.IsSet()?1.f:.35f);
    PreviewImage->SetVisibility(Texture?ESlateVisibility::HitTestInvisible:ESlateVisibility::Collapsed);
    MissingImage->SetVisibility(Model.IsSet()&&!Texture?ESlateVisibility::HitTestInvisible:ESlateVisibility::Collapsed);
    FText Reason;
    bool Ready=Orders->CanRegister(Reason)&&Model.IsSet()&&Color.IsSet();
    FString Hint=!Model.IsSet()?TEXT("차종을 고르세요"):!Color.IsSet()?TEXT("도장 사양을 고르세요"):Ready?TEXT("가능"):Reason.ToString();
    RegisterButton->SetIsEnabled(Ready);
    SpecName->SetText(FText::FromString((Model.IsSet()?Data::Name(Model.GetValue(),false):TEXT("—"))+TEXT(" / ")+(Color.IsSet()?Data::Name(Color.GetValue(),false):TEXT("—"))));
    QueuePosition->SetText(FText::FromString(FString::Printf(TEXT("등록하면   생산 대기 %d번째"),Orders->GetWaiting().Num()+1)));
    Availability->SetText(FText::FromString(TEXT("등록 가능 여부   ")+Hint));
    Availability->SetColorAndOpacity(Ready?P::AccentText():P::WarnText());
    Feedback->SetText(FText::FromString(Notice));
}
void UTwinOrderWidget::RefreshStatus()
{
    auto Running=SNew(SVerticalBox);
    RunningRows->SetContent(Running);
    RunningCount->SetText(FText::FromString(FString::Printf(TEXT("생산 중     %02d"),Orders->GetRunning().Num())));
    WaitingCount->SetText(FText::FromString(FString::Printf(TEXT("생산 대기     %02d"),Orders->GetWaiting().Num())));
    if(auto* CardClass=RunningCardClass.LoadSynchronous())
    {
        for(const FTwinOrder& Order : Orders->GetRunning())
        {
            auto* Card=CreateWidget<UTwinRunningOrderCard>(this,CardClass);
            Card->SetOrder(Order);
            Running->AddSlot().AutoHeight()[Card->TakeWidget()];
        }
    }
    auto List=SNew(SScrollBox);
    WaitingRows->SetContent(List);
    if(auto* RowClass=WaitingRowClass.LoadSynchronous())
    {
        int32 Position=0;
        for(const FTwinOrder& Order : Orders->GetWaiting())
        {
            auto* Row=CreateWidget<UTwinWaitingOrderRow>(this,RowClass);
            Row->SetOrder(Order,++Position);
            Row->OnCancelRequested.BindUObject(this,&UTwinOrderWidget::CancelWaitingOrder);
            List->AddSlot()[Row->TakeWidget()];
        }
    }
    RefreshSelection();
}

void UTwinOrderWidget::CancelWaitingOrder(FString OrderId)
{
    if(Orders->CancelOrder(OrderId))
    {
        Notice=OrderId+TEXT(" 주문을 취소했습니다");
        RefreshSelection();
    }
}
