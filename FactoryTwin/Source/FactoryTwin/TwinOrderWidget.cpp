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
#include "Widgets/Text/STextBlock.h"

namespace P=TwinPalette;
using Data=UTwinOrderSubsystem;

namespace
{
    FString ListKey(const TArray<FTwinOrder>& List)
    {
        FString Key;
        for(const FTwinOrder& Order : List) Key+=Order.Key();
        return Key;
    }
    // 주문 줄 아래에 붙는 설명 한 줄
    TSharedRef<SWidget> NoteLine(const FString& Text,const FSlateFontInfo& Font,const FLinearColor& Color)
    {
        return SNew(STextBlock).Text(FText::FromString(Text)).Font(Font).ColorAndOpacity(FSlateColor(Color)).AutoWrapText(true);
    }
    FLinearColor NoteColor(const FTwinOrder& Order)
    {
        // 불합격은 장비 이상(빨강)과 구분해 진한 글자로, 검사 못 함과 중단은 주황으로
        return Order.Result==EInspectionResult::Ok ? P::AccentText() : Order.Result==EInspectionResult::Ng ? P::Text() : P::WarnText();
    }
}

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
    Orders->OnNotice.AddUObject(this,&UTwinOrderWidget::ShowNotice);
    RunningKey=WaitingKey=TEXT("?");     // 처음에는 꼭 그린다
    RefreshStatus();
}
void UTwinOrderWidget::NativeDestruct()
{
    if(Orders)
    {
        Orders->OnOrdersChanged.RemoveAll(this);
        Orders->OnNotice.RemoveAll(this);
    }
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
    Notice=TEXT("주문을 등록하는 중입니다");
    Orders->RegisterOrder(Model.GetValue(),Color.GetValue());     // 결과는 ShowNotice로 온다
    RefreshSelection();
}
void UTwinOrderWidget::ShowNotice(bool bRegistered,const FString& Text)
{
    if(bRegistered){Model.Reset(); Color.Reset();}     // 실패하면 고른 사양을 그대로 둔다
    Notice=Text;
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
    // 생산 중인 차가 한 칸 갈 때마다 대기 줄까지 다시 만들면 취소 확인 버튼이 닫힌다. 바뀐 쪽만 만든다
    const FSlateFontInfo NoteFont=Feedback->GetFont();
    const FString NewRunning=ListKey(Orders->GetRunning());
    if(RunningKey!=NewRunning)
    {
        RunningKey=NewRunning;
        auto Running=SNew(SVerticalBox);
        RunningRows->SetContent(Running);
        RunningCount->SetText(FText::FromString(FString::Printf(TEXT("생산 중     %02d"),Orders->GetRunning().Num())));
        if(auto* CardClass=RunningCardClass.LoadSynchronous())
        {
            for(const FTwinOrder& Order : Orders->GetRunning())
            {
                auto* Card=CreateWidget<UTwinRunningOrderCard>(this,CardClass);
                Card->SetOrder(Order);
                Running->AddSlot().AutoHeight()[Card->TakeWidget()];
                if(!Order.Note.IsEmpty()) Running->AddSlot().AutoHeight().Padding(4.f,4.f)[NoteLine(Order.Note,NoteFont,NoteColor(Order))];
            }
        }
    }
    const FString NewWaiting=ListKey(Orders->GetWaiting())+TEXT("/")+ListKey(Orders->GetDone());
    if(WaitingKey!=NewWaiting)
    {
        WaitingKey=NewWaiting;
        WaitingCount->SetText(FText::FromString(FString::Printf(TEXT("생산 대기     %02d"),Orders->GetWaiting().Num())));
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
                if(!Order.Note.IsEmpty()) List->AddSlot().Padding(28.f,0.f,4.f,8.f)[NoteLine(Order.Note,NoteFont,NoteColor(Order))];
            }
        }
        if(Orders->GetDone().Num()>0)
        {
            List->AddSlot().Padding(0.f,20.f,0.f,8.f)[NoteLine(TEXT("최근 완료"),WaitingCount->GetFont(),P::Text())];
            for(const FTwinOrder& Order : Orders->GetDone())
            {
                List->AddSlot().Padding(4.f,4.f)[NoteLine(Order.OrderId+TEXT("  ")+Data::Name(Order.Model,true)+TEXT(" · ")
                    +Data::Name(Order.Color,true)+TEXT("  ")+Order.Note,NoteFont,P::TextSub())];
            }
        }
    }
    RefreshSelection();
}

void UTwinOrderWidget::CancelWaitingOrder(FString OrderId)
{
    Orders->CancelOrder(OrderId);
}
