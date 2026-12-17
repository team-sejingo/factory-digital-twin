#include "TwinSimulationWidget.h"
#include "SimulationSubsystem.h"
#include "TwinPalette.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/ButtonSlot.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/ProgressBar.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/Slider.h"
#include "Components/SpinBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Brushes/SlateNoResource.h"
#include "TimerManager.h"
#include "Engine/World.h"

namespace
{
const TCHAR* SimulationStationIds[]={TEXT("LOAD"),TEXT("P1"),TEXT("P2"),TEXT("P3"),TEXT("P4"),TEXT("INSP")};
const TCHAR* Labels[]={TEXT("출발"),TEXT("프레스"),TEXT("차체"),TEXT("도장"),TEXT("의장"),TEXT("검사")};
const float Defaults[]={40,65,140,70,75,50};
const float Speeds[]={1,4,8,16,32};
void Add(UVerticalBox* V,UWidget* W,FMargin P=FMargin(0,4)){V->AddChildToVerticalBox(W)->SetPadding(P);}
void Add(UHorizontalBox* H,UWidget* W,bool Fill=false,FMargin P=FMargin(0))
{auto* S=H->AddChildToHorizontalBox(W);S->SetPadding(P);S->SetVerticalAlignment(VAlign_Center);if(Fill)S->SetSize(FSlateChildSize(ESlateSizeRule::Fill));}
}
UTextBlock* UTwinSimulationWidget::Text(const FString& Value,int32 Size,bool Bold)
{
    auto* T=WidgetTree->ConstructWidget<UTextBlock>();T->SetText(FText::FromString(Value));T->SetAutoWrapText(true);
    FSlateFontInfo F=T->GetFont();F.Size=Size;F.TypefaceFontName=Bold?TEXT("SemiBold"):TEXT("Regular");
    F.FontObject=LoadObject<UObject>(nullptr,TEXT("/Game/UI/Fonts/F_Pretendard.F_Pretendard"));T->SetFont(F);T->SetColorAndOpacity(TwinPalette::Text());return T;
}
void UTwinSimulationWidget::StyleButton(UButton* B,bool Active)
{
    FButtonStyle S;
    S.SetNormal(FSlateRoundedBoxBrush(Active?TwinPalette::Accent():FLinearColor::White,4.f,Active?TwinPalette::Accent():TwinPalette::Line(),1.f));
    S.SetHovered(FSlateRoundedBoxBrush(Active?TwinPalette::AccentText():TwinPalette::StepIdleBg(),4.f,TwinPalette::Accent(),1.f));
    S.SetPressed(FSlateRoundedBoxBrush(Active?TwinPalette::AccentDeep():TwinPalette::Selected(),4.f));
    S.SetDisabled(FSlateRoundedBoxBrush(TwinPalette::ChipGreyBg(),4.f,TwinPalette::Line(),1.f));
    S.NormalPadding=FMargin(10,7);S.PressedPadding=S.NormalPadding;B->SetStyle(S);B->SetBackgroundColor(FLinearColor::White);B->SetColorAndOpacity(FLinearColor::White);
    if(auto* T=Cast<UTextBlock>(B->GetContent()))T->SetColorAndOpacity(Active?FLinearColor::White:TwinPalette::Text());
}
UButton* UTwinSimulationWidget::Button(const FString& Value,bool Primary)
{auto* B=WidgetTree->ConstructWidget<UButton>();auto* T=Text(Value,12,true);T->SetJustification(ETextJustify::Center);B->AddChild(T);CastChecked<UButtonSlot>(T->Slot)->SetHorizontalAlignment(HAlign_Fill);StyleButton(B,Primary);return B;}
USpinBox* UTwinSimulationWidget::Input(float Value)
{
    auto* I=WidgetTree->ConstructWidget<USpinBox>();FSpinBoxStyle S=I->GetWidgetStyle();
    S.SetBackgroundBrush(FSlateRoundedBoxBrush(TwinPalette::StepIdleBg(),4.f,TwinPalette::Line(),1.f));
    S.SetHoveredBackgroundBrush(FSlateRoundedBoxBrush(FLinearColor::White,4.f,TwinPalette::Accent(),1.f));
    S.SetActiveBackgroundBrush(FSlateRoundedBoxBrush(FLinearColor::White,4.f,TwinPalette::Accent(),1.f));
    S.SetInactiveFillBrush(FSlateNoResource());S.SetHoveredFillBrush(FSlateNoResource());S.SetActiveFillBrush(FSlateNoResource());
    S.SetForegroundColor(TwinPalette::Text());S.SetTextPadding(FMargin(10,8));I->SetWidgetStyle(S);I->SetForegroundColor(TwinPalette::Text());
    I->SetFont(Text(TEXT(""),12,true)->GetFont());I->SetMinDesiredWidth(70);I->SetMinValue(1);I->SetMaxValue(3600);I->SetMinSliderValue(1);I->SetMaxSliderValue(300);I->SetDelta(1);I->SetValue(Value);I->SetMinFractionalDigits(0);I->SetMaxFractionalDigits(1);return I;
}
void UTwinSimulationWidget::NativeOnInitialized()
{
    Super::NativeOnInitialized();auto* C=WidgetTree->ConstructWidget<UCanvasPanel>();WidgetTree->RootWidget=C;
    C->SetVisibility(ESlateVisibility::SelfHitTestInvisible);SetVisibility(ESlateVisibility::SelfHitTestInvisible);
    auto Card=[&](FAnchors A,FMargin O,bool Scroll=false)
    {
        auto* B=WidgetTree->ConstructWidget<UBorder>();B->SetBrush(FSlateRoundedBoxBrush(FLinearColor::White,5.f,TwinPalette::Line(),1.f));B->SetPadding(FMargin(18,14));
        auto* S=C->AddChildToCanvas(B);S->SetAnchors(A);S->SetOffsets(O);auto* V=WidgetTree->ConstructWidget<UVerticalBox>();
        if(Scroll){auto* Sc=WidgetTree->ConstructWidget<UScrollBox>();Sc->SetScrollbarThickness(FVector2D(3,3));B->AddChild(Sc);Sc->AddChild(V);}else B->AddChild(V);return V;
    };
    // The only scene heading is a centered playback summary between the docks.
    auto* Summary=WidgetTree->ConstructWidget<UVerticalBox>();
    auto* SummarySlot=C->AddChildToCanvas(Summary);SummarySlot->SetAnchors(FAnchors(0,0,1,0));SummarySlot->SetOffsets(FMargin(292,10,376,74));
    Completed=Text(TEXT("검사 완료 0대"),22,true);Completed->SetJustification(ETextJustify::Center);Completed->SetAutoWrapText(false);Completed->SetColorAndOpacity(TwinPalette::AccentText());Add(Summary,Completed,FMargin(0,0,0,6));
    Clock=Text(TEXT("00:00 / 60:00"),12);Clock->SetJustification(ETextJustify::Center);Clock->SetAutoWrapText(false);Clock->SetColorAndOpacity(TwinPalette::TextSub());Add(Summary,Clock,FMargin(0));
    auto* Left=Card(FAnchors(0,0,0,1),FMargin(0,0,276,230));
    Add(Left,Text(TEXT("실험 조건"),14,true),FMargin(0,0,0,6));auto* Hint=Text(TEXT("공정별 작업 시간"),11);Hint->SetColorAndOpacity(TwinPalette::TextSub());Add(Left,Hint,FMargin(0,0,0,10));
    auto* InputScroll=WidgetTree->ConstructWidget<UScrollBox>();InputScroll->SetScrollbarThickness(FVector2D(3,3));
    auto* Inputs=WidgetTree->ConstructWidget<UVerticalBox>();InputScroll->AddChild(Inputs);
    auto* IS=Left->AddChildToVerticalBox(InputScroll);IS->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
    for(int32 I=0;I<6;++I)
    {
        auto* R=WidgetTree->ConstructWidget<UHorizontalBox>();Add(Inputs,R,FMargin(0,10));Add(R,Text(FString::Printf(TEXT("%s %s"),SimulationStationIds[I],Labels[I]),12,true),true);
        auto* Spin=Input(Defaults[I]);Times.Add(Spin);Add(R,Spin);Add(R,Text(TEXT("초"),11),false,FMargin(6,0,0,0));
    }
    auto* Move=WidgetTree->ConstructWidget<UHorizontalBox>();Add(Inputs,Move,FMargin(0,18,0,12));Add(Move,Text(TEXT("구간 이동"),12,true),true);Travel=Input(18);Add(Move,Travel);Add(Move,Text(TEXT("초"),11),false,FMargin(6,0,0,0));
    auto* Mode=Text(TEXT("차량 간격 유지 · 곡선 여유 반영"),11,true);Mode->SetColorAndOpacity(TwinPalette::AccentText());Add(Left,Mode,FMargin(0,6,0,10));
    Run=Button(TEXT("시뮬레이션 실행"),true);Add(Left,Run);Run->OnClicked.AddDynamic(this,&UTwinSimulationWidget::RunClicked);
    Replay=Button(TEXT("기본 결과 불러오기"));Add(Left,Replay);Replay->OnClicked.AddDynamic(this,&UTwinSimulationWidget::ReplayClicked);
    Message=Text(TEXT("조건을 설정하고 실행하세요. 서버 없이 기본 결과도 재생할 수 있습니다."),11);Message->SetColorAndOpacity(TwinPalette::TextSub());Add(Left,Message,FMargin(0,8,0,0));
    auto* Right=Card(FAnchors(1,0,1,1),FMargin(-360,0,360,230),true);
    Add(Right,Text(TEXT("AGV 대수 비교"),14,true),FMargin(0,0,0,8));
    Recommendation=Text(TEXT("추천 대수 —"),20,true);Recommendation->SetColorAndOpacity(TwinPalette::AccentText());Add(Right,Recommendation,FMargin(0,0,0,4));
    RecommendationReason=Text(TEXT("계산 후 적정 대수를 확인하세요"),11);RecommendationReason->SetColorAndOpacity(TwinPalette::TextSub());Add(Right,RecommendationReason,FMargin(0,0,0,12));
    ChartScale=Text(TEXT("시간당 생산량 · 대/시간"),11);ChartScale->SetColorAndOpacity(TwinPalette::TextSub());Add(Right,ChartScale,FMargin(0,3,0,6));
    auto* ChartSize=WidgetTree->ConstructWidget<USizeBox>();ChartSize->SetHeightOverride(300);Add(Right,ChartSize,FMargin(0,0,0,14));
    auto* Chart=WidgetTree->ConstructWidget<UCanvasPanel>();ChartSize->AddChild(Chart);
    auto* Plot=WidgetTree->ConstructWidget<UCanvasPanel>();auto* PlotSlot=Chart->AddChildToCanvas(Plot);PlotSlot->SetAnchors(FAnchors(0,0,1,0));PlotSlot->SetOffsets(FMargin(36,28,8,208));
    for(int32 I=0;I<=4;++I)
    {
        const float Y=28+I*52;
        auto* Tick=Text(TEXT("0"),10);Tick->SetJustification(ETextJustify::Right);Tick->SetAutoWrapText(false);Tick->SetColorAndOpacity(TwinPalette::TextSub());AxisTicks.Add(Tick);
        auto* TS=Chart->AddChildToCanvas(Tick);TS->SetOffsets(FMargin(0,Y-7,28,18));
        auto* Line=WidgetTree->ConstructWidget<UBorder>();Line->SetBrushColor(TwinPalette::Line());Line->SetPadding(FMargin(0));Line->SetVisibility(ESlateVisibility::HitTestInvisible);
        auto* LS=Chart->AddChildToCanvas(Line);LS->SetAnchors(FAnchors(0,0,1,0));LS->SetOffsets(FMargin(36,Y,8,1));LS->SetZOrder(-1);
    }
    for(int32 I=0;I<4;++I)
    {
        const float X1=(I+0.2f)/4.f,X2=(I+0.8f)/4.f;
        auto* Bar=Button(TEXT(""));Bar->ClearChildren();CountButtons.Add(Bar);
        auto* BS=Plot->AddChildToCanvas(Bar);BS->SetAnchors(FAnchors(X1,1,X2,1));BS->SetOffsets(FMargin(0,-2,0,2));BarSlots.Add(BS);
        auto* Value=Text(TEXT("—"),14,true);Value->SetAutoWrapText(false);Value->SetJustification(ETextJustify::Center);Value->SetColorAndOpacity(TwinPalette::TextSub());ResultValues.Add(Value);
        auto* VS=Plot->AddChildToCanvas(Value);VS->SetAnchors(FAnchors(X1,1,X2,1));VS->SetOffsets(FMargin(-8,-26,-8,22));ValueSlots.Add(VS);
        auto* AxisButton=Button(TEXT(""));AxisButton->ClearChildren();AxisButtons.Add(AxisButton);
        auto* Name=Text(FString::Printf(TEXT("%d대"),I+1),11,true);Name->SetJustification(ETextJustify::Center);Name->SetAutoWrapText(false);ResultNames.Add(Name);AxisButton->AddChild(Name);
        auto* AxisSlot=Chart->AddChildToCanvas(AxisButton);AxisSlot->SetAnchors(FAnchors((I+0.f)/4.f,0,(I+1.f)/4.f,0));AxisSlot->SetOffsets(FMargin(0,246,0,44));
    }
    // Align x-axis labels to the same plot bounds as the columns.
    auto* AxisLayer=WidgetTree->ConstructWidget<UCanvasPanel>();auto* AL=Chart->AddChildToCanvas(AxisLayer);AL->SetAnchors(FAnchors(0,0,1,0));AL->SetOffsets(FMargin(36,246,8,44));
    for(int32 I=0;I<4;++I)
    {
        AxisButtons[I]->RemoveFromParent();auto* AS=AxisLayer->AddChildToCanvas(AxisButtons[I]);AS->SetAnchors(FAnchors(I/4.f,0,(I+1)/4.f,1));AS->SetOffsets(FMargin(2,0,2,0));
    }
    CountButtons[0]->OnClicked.AddDynamic(this,&UTwinSimulationWidget::Count1);CountButtons[1]->OnClicked.AddDynamic(this,&UTwinSimulationWidget::Count2);CountButtons[2]->OnClicked.AddDynamic(this,&UTwinSimulationWidget::Count3);CountButtons[3]->OnClicked.AddDynamic(this,&UTwinSimulationWidget::Count4);
    AxisButtons[0]->OnClicked.AddDynamic(this,&UTwinSimulationWidget::Count1);AxisButtons[1]->OnClicked.AddDynamic(this,&UTwinSimulationWidget::Count2);AxisButtons[2]->OnClicked.AddDynamic(this,&UTwinSimulationWidget::Count3);AxisButtons[3]->OnClicked.AddDynamic(this,&UTwinSimulationWidget::Count4);
    auto* Help=Text(TEXT("가로축: AGV 대수 · 막대를 눌러 재생 대수 선택"),10);Help->SetColorAndOpacity(TwinPalette::TextSub());Add(Right,Help,FMargin(0,0,0,16));
    SelectedDetails=Text(TEXT("선택한 대수의 공정 정보를 여기에 표시합니다."),12);Add(Right,SelectedDetails,FMargin(0,0,0,16));
    Conditions=Text(TEXT(""),10);Conditions->SetColorAndOpacity(TwinPalette::TextSub());Add(Right,Conditions,FMargin(0,8,0,0));auto* Foot=Text(TEXT("추천 기준: 비교한 대수 중 최대 생산량을 내는 최소 대수. 비용·실측은 별도 검토."),10);Foot->SetColorAndOpacity(TwinPalette::TextSub());Add(Right,Foot,FMargin(0,8,0,0));
    auto* Bottom=Card(FAnchors(0,1,1,1),FMargin(0,-218,0,218));auto* Controls=WidgetTree->ConstructWidget<UHorizontalBox>();Add(Bottom,Controls,FMargin(0,0,0,12));
    PlayButton=Button(TEXT("재생"),true);PlayLabel=Cast<UTextBlock>(PlayButton->GetContent());Add(Controls,PlayButton,false,FMargin(0,0,8,0));PlayButton->OnClicked.AddDynamic(this,&UTwinSimulationWidget::PlayClicked);
    ResetButton=Button(TEXT("처음으로"));Add(Controls,ResetButton,false,FMargin(0,0,16,0));ResetButton->OnClicked.AddDynamic(this,&UTwinSimulationWidget::ResetClicked);Add(Controls,Text(TEXT("재생 속도"),11),false,FMargin(0,0,8,0));
    for(float Speed:Speeds){auto* B=Button(FString::Printf(TEXT("%.0f×"),Speed));SpeedButtons.Add(B);Add(Controls,B,false,FMargin(0,0,4,0));}
    SpeedButtons[0]->OnClicked.AddDynamic(this,&UTwinSimulationWidget::Speed1);SpeedButtons[1]->OnClicked.AddDynamic(this,&UTwinSimulationWidget::Speed4);SpeedButtons[2]->OnClicked.AddDynamic(this,&UTwinSimulationWidget::Speed8);SpeedButtons[3]->OnClicked.AddDynamic(this,&UTwinSimulationWidget::Speed16);SpeedButtons[4]->OnClicked.AddDynamic(this,&UTwinSimulationWidget::Speed32);
    Timeline=WidgetTree->ConstructWidget<USlider>();Timeline->SetSliderBarColor(TwinPalette::Line());Timeline->SetSliderHandleColor(TwinPalette::Accent());Add(Bottom,Timeline,FMargin(0,0,0,14));Timeline->OnValueChanged.AddDynamic(this,&UTwinSimulationWidget::SeekChanged);
    Add(Bottom,Text(TEXT("공정별 작업 가동률"),12,true),FMargin(0,0,0,10));auto* Utils=WidgetTree->ConstructWidget<UHorizontalBox>();Add(Bottom,Utils,FMargin(0));
    for(int32 I=0;I<6;++I)
    {
        auto* V=WidgetTree->ConstructWidget<UVerticalBox>();Add(Utils,V,true,FMargin(0,0,I==5?0:18,0));auto* R=WidgetTree->ConstructWidget<UHorizontalBox>();Add(V,R,FMargin(0,0,0,8));Add(R,Text(FString::Printf(TEXT("%s %s"),SimulationStationIds[I],Labels[I]),11),true);
        auto* Val=Text(TEXT("—"),12,true);Val->SetColorAndOpacity(TwinPalette::AccentText());UtilValues.Add(Val);Add(R,Val);
        auto* Bar=WidgetTree->ConstructWidget<UProgressBar>();FProgressBarStyle S;S.SetBackgroundImage(FSlateRoundedBoxBrush(TwinPalette::ChipGreyBg(),3.f));S.SetFillImage(FSlateRoundedBoxBrush(FLinearColor::White,3.f));Bar->SetWidgetStyle(S);Bar->SetFillColorAndOpacity(TwinPalette::Accent());
        auto* Size=WidgetTree->ConstructWidget<USizeBox>();Size->SetHeightOverride(6);Size->AddChild(Bar);Add(V,Size,FMargin(0));UtilBars.Add(Bar);
    }
}
void UTwinSimulationWidget::NativeConstruct(){Super::NativeConstruct();if(auto* S=USimulationSubsystem::Get(this))S->OnRequestFailed.AddUniqueDynamic(this,&UTwinSimulationWidget::Failed);GetWorld()->GetTimerManager().SetTimer(RefreshTimer,this,&UTwinSimulationWidget::Refresh,0.1f,true);Refresh();}
void UTwinSimulationWidget::NativeDestruct(){GetWorld()->GetTimerManager().ClearTimer(RefreshTimer);if(auto* S=USimulationSubsystem::Get(this))S->OnRequestFailed.RemoveDynamic(this,&UTwinSimulationWidget::Failed);Super::NativeDestruct();}
void UTwinSimulationWidget::Refresh()
{
    auto* S=USimulationSubsystem::Get(this);if(!S)return;
    if(bWasRequesting&&!S->IsRequesting()&&S->HasResult())Message->SetText(FText::FromString(TEXT("계산 완료 · 오른쪽에서 차량 대수를 선택하세요.")));bWasRequesting=S->IsRequesting();bRefreshing=true;
    Run->SetIsEnabled(!S->IsRequesting());Replay->SetIsEnabled(!S->IsRequesting());PlayButton->SetIsEnabled(S->HasResult());ResetButton->SetIsEnabled(S->HasResult());Timeline->SetIsEnabled(S->HasResult());PlayLabel->SetText(FText::FromString(S->IsPlaying()?TEXT("일시정지"):TEXT("재생")));
    Timeline->SetValue(S->GetDurationSec()>0?S->GetTimeSec()/S->GetDurationSec():0);const int32 T=S->GetTimeSec(),D=S->GetDurationSec();Clock->SetText(FText::FromString(FString::Printf(TEXT("가상 시각 %02d:%02d / %02d:%02d · AGV %d대"),T/60,T%60,D/60,D%60,S->GetSelectedAgvCount())));Completed->SetText(FText::FromString(FString::Printf(TEXT("검사 완료 %d대"),S->CountCompletedAt(S->GetTimeSec()))));
    const auto Results=S->GetAllResults();
    float MaxOutput=0;
    for(const auto& R:Results)MaxOutput=FMath::Max(MaxOutput,R.Throughput);
    const float AxisMax=FMath::Max(4.f,FMath::CeilToFloat(MaxOutput/4.f)*4.f);
    const int32 Recommended=S->GetRecommendedAgvCount();
    FSimResult Reference;const bool HasReference=S->GetResultFor(Recommended>0?Recommended:S->GetSelectedAgvCount(),Reference);
    FName BusyStation=NAME_None;float BusyUtil=-1;
    if(HasReference)for(const TCHAR* Id:SimulationStationIds)if(const float* V=Reference.Utilization.Find(Id);V && *V>BusyUtil){BusyUtil=*V;BusyStation=Id;}
    Recommendation->SetText(FText::FromString(Recommended>0?FString::Printf(TEXT("추천 AGV %d대"),Recommended):TEXT("추천 대수 —")));
    FString Reason=Results.IsEmpty()?TEXT("조건을 계산하면 대수별 생산량을 비교합니다."):TEXT("관측 시간 내 검사 완료 없음 · 조건을 확인하세요.");
    if(Recommended>0)
    {
        int32 NextCount=MAX_int32;float NextOutput=0;
        for(const auto& R:Results)if(R.AgvCount>Recommended && R.AgvCount<NextCount){NextCount=R.AgvCount;NextOutput=R.Throughput;}
        Reason=FString::Printf(TEXT("최대 %.0f대/시간을 내는 최소 대수"),MaxOutput);
        if(NextCount!=MAX_int32 && FMath::IsNearlyEqual(NextOutput,MaxOutput,0.0001f))Reason+=FString::Printf(TEXT("\n%d대와 생산량 동일 · 추가 투입 효과 없음"),NextCount);
    }
    RecommendationReason->SetText(FText::FromString(Reason));
    ChartScale->SetText(FText::FromString(TEXT("시간당 생산량 · 대/시간")));
    for(int32 I=0;I<=4;++I)AxisTicks[I]->SetText(FText::FromString(FString::Printf(TEXT("%.0f"),AxisMax*(4-I)/4.f)));
    for(int32 I=0;I<4;++I)
    {
        const bool Active=S->GetSelectedAgvCount()==I+1, IsRecommended=Recommended==I+1;
        FSimResult R;const bool Found=S->GetResultFor(I+1,R);const float Height=Found?208*R.Throughput/AxisMax:0;
        const FLinearColor Color=IsRecommended?TwinPalette::Accent():TwinPalette::Hex(TEXT("A9BEDF"));
        FButtonStyle St;St.SetNormal(FSlateRoundedBoxBrush(Color,4.f,Active?TwinPalette::AccentDeep():Color,Active?1.5f:0.f));St.SetHovered(FSlateRoundedBoxBrush(TwinPalette::AccentText(),4.f));St.SetPressed(FSlateRoundedBoxBrush(TwinPalette::AccentDeep(),4.f));St.SetDisabled(FSlateRoundedBoxBrush(TwinPalette::ChipGreyBg(),4.f));
        St.NormalPadding=FMargin(0);St.PressedPadding=FMargin(0);CountButtons[I]->SetStyle(St);CountButtons[I]->SetIsEnabled(Found);
        BarSlots[I]->SetOffsets(FMargin(0,-FMath::Max(Height,2.f),0,FMath::Max(Height,2.f)));ValueSlots[I]->SetOffsets(FMargin(-8,-Height-24,-8,22));
        ResultValues[I]->SetText(FText::FromString(Found?FString::Printf(TEXT("%.0f"),R.Throughput):TEXT("—")));ResultValues[I]->SetColorAndOpacity(IsRecommended?TwinPalette::AccentText():TwinPalette::Text());
        ResultNames[I]->SetText(FText::FromString(FString::Printf(TEXT("%d대%s"),I+1,IsRecommended?TEXT("\n추천"):TEXT(""))));ResultNames[I]->SetColorAndOpacity(IsRecommended?TwinPalette::AccentText():TwinPalette::Text());
        StyleButton(AxisButtons[I]);auto AS=AxisButtons[I]->GetStyle();AS.NormalPadding=FMargin(2,2);AS.PressedPadding=AS.NormalPadding;AS.SetNormal(FSlateRoundedBoxBrush(Active?TwinPalette::Selected():FLinearColor::Transparent,4.f));AxisButtons[I]->SetStyle(AS);AxisButtons[I]->SetIsEnabled(!S->HasResult()||Found);
        CountButtons[I]->SetToolTipText(FText::FromString(FString::Printf(TEXT("AGV %d대 · %.0f대/시간"),I+1,R.Throughput)));
    }
    FSimResult Selected;
    if(S->GetResultFor(S->GetSelectedAgvCount(),Selected))
    {
        const float Util=Selected.Utilization.FindRef(BusyStation);
        SelectedDetails->SetText(FText::FromString(FString::Printf(TEXT("선택한 AGV %d대\n%s 작업 가동률 %.1f%% · 대기 %.0f초"),S->GetSelectedAgvCount(),*BusyStation.ToString(),100*Util,Selected.WaitTotalSec.FindRef(BusyStation))));
    }
    else SelectedDetails->SetText(FText::FromString(TEXT("계산 후 막대를 선택하면 공정 정보를 표시합니다.")));
    for(int32 I=0;I<5;++I)StyleButton(SpeedButtons[I],FMath::IsNearlyEqual(S->GetSpeed(),Speeds[I]));FSimResult R;const bool Found=S->GetResultFor(S->GetSelectedAgvCount(),R);
    for(int32 I=0;I<6;++I){const float V=R.Utilization.FindRef(SimulationStationIds[I]);UtilBars[I]->SetPercent(V);UtilValues[I]->SetText(FText::FromString(Found?FString::Printf(TEXT("%.1f%%"),100*V):TEXT("—")));}
    Conditions->SetText(FText::FromString(S->GetResultDescription()));bRefreshing=false;
}
void UTwinSimulationWidget::RunClicked(){if(auto* S=USimulationSubsystem::Get(this)){TMap<FName,float> V;for(int32 I=0;I<6;++I)V.Add(SimulationStationIds[I],Times[I]->GetValue());Message->SetText(FText::FromString(TEXT("차량 1~4대 계산 중…")));S->RequestRun(V,Travel->GetValue(),TEXT("traffic-v2"));Refresh();}}
void UTwinSimulationWidget::ReplayClicked(){if(auto* S=USimulationSubsystem::Get(this))if(S->LoadReplayFile())Message->SetText(FText::FromString(TEXT("기본 결과를 불러왔습니다. 재생을 누르세요.")));Refresh();}
void UTwinSimulationWidget::PlayClicked(){if(auto* S=USimulationSubsystem::Get(this)){if(S->IsPlaying())S->Pause();else S->Play();}Refresh();}
void UTwinSimulationWidget::ResetClicked(){if(auto* S=USimulationSubsystem::Get(this)){S->Pause();S->Seek(0);}Refresh();}
void UTwinSimulationWidget::SeekChanged(float V){if(!bRefreshing)if(auto* S=USimulationSubsystem::Get(this))S->Seek(V*S->GetDurationSec());}
void UTwinSimulationWidget::SelectCount(int32 N){if(auto* S=USimulationSubsystem::Get(this))S->SetSelectedAgvCount(N);Refresh();}
void UTwinSimulationWidget::SelectSpeed(float N){if(auto* S=USimulationSubsystem::Get(this))S->SetSpeed(N);Refresh();}
void UTwinSimulationWidget::Count1(){SelectCount(1);}void UTwinSimulationWidget::Count2(){SelectCount(2);}void UTwinSimulationWidget::Count3(){SelectCount(3);}void UTwinSimulationWidget::Count4(){SelectCount(4);}
void UTwinSimulationWidget::Speed1(){SelectSpeed(1);}void UTwinSimulationWidget::Speed4(){SelectSpeed(4);}void UTwinSimulationWidget::Speed8(){SelectSpeed(8);}void UTwinSimulationWidget::Speed16(){SelectSpeed(16);}void UTwinSimulationWidget::Speed32(){SelectSpeed(32);}
void UTwinSimulationWidget::Failed(const FString& Reason){bWasRequesting=false;Message->SetText(FText::FromString(Reason));}
