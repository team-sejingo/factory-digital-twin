#include "TwinChatWidget.h"
#include "TwinChatSubsystem.h"
#include "TwinPalette.h"
#include "Blueprint/WidgetTree.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/ButtonSlot.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/EditableTextBox.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Overlay.h"
#include "Components/ScrollBox.h"
#include "Components/ScrollBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/GameInstance.h"

namespace
{
    // WBP_TwinRoot 배치와 맞춘 값: 오른쪽 패널은 끝에서 336, 3D 영역의 아래 끝은 248
    constexpr float ChatBottom = 248.0f;
    constexpr float GapDockOpen = 352.0f;
    constexpr float GapDockClosed = 16.0f;
    constexpr float ChatButtonSize = 44.0f;
    constexpr float ChatIconSize = 30.0f;
    constexpr float BarWidth = 300.0f;
    constexpr float AnswerTextWidth = 276.0f;
    constexpr float AnswerMaxHeight = 132.0f;   // 넘치면 안에서 스크롤
    constexpr float FadeSeconds = 0.4f;

    // 긴 답은 읽을 시간을 더 준다
    float ReadSeconds(const FString& Value) { return FMath::Clamp(5.0f + Value.Len() * 0.1f, 8.0f, 30.0f); }

    FButtonStyle FilledButton(float Radius)
    {
        FButtonStyle S;
        S.SetNormal(FSlateRoundedBoxBrush(TwinPalette::Accent(), Radius));
        S.SetHovered(FSlateRoundedBoxBrush(TwinPalette::AccentText(), Radius));
        S.SetPressed(FSlateRoundedBoxBrush(TwinPalette::AccentDeep(), Radius));
        S.SetDisabled(FSlateRoundedBoxBrush(TwinPalette::ClearBar(), Radius));
        S.NormalPadding = S.PressedPadding = FMargin(0);
        return S;
    }
    void CenterContent(UWidget* T)
    {
        UButtonSlot* S = CastChecked<UButtonSlot>(T->Slot);
        S->SetPadding(FMargin(0));
        S->SetHorizontalAlignment(HAlign_Center);
        S->SetVerticalAlignment(VAlign_Center);
    }
}

UTextBlock* UTwinChatWidget::Text(const FString& Value, int32 Size, bool Bold)
{
    UTextBlock* T = WidgetTree->ConstructWidget<UTextBlock>();
    T->SetText(FText::FromString(Value));
    FSlateFontInfo F = T->GetFont();
    F.Size = Size;
    F.TypefaceFontName = Bold ? TEXT("SemiBold") : TEXT("Regular");
    F.FontObject = LoadObject<UObject>(nullptr, TEXT("/Game/UI/Fonts/F_Pretendard.F_Pretendard"));
    T->SetFont(F);
    T->SetColorAndOpacity(TwinPalette::Text());
    return T;
}

void UTwinChatWidget::NativeOnInitialized()
{
    Super::NativeOnInitialized();
    SetVisibility(ESlateVisibility::SelfHitTestInvisible);   // 빈 곳은 3D 클릭을 막지 않음

    UVerticalBox* Root = WidgetTree->ConstructWidget<UVerticalBox>();
    Root->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
    WidgetTree->RootWidget = Root;

    // 답변: 내용만큼만 커지고 AnswerMaxHeight에서 멈춘다
    USizeBox* AnswerSize = WidgetTree->ConstructWidget<USizeBox>();
    AnswerSize->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
    AnswerSize->SetMaxDesiredHeight(AnswerMaxHeight);
    UVerticalBoxSlot* AnswerSlot = Root->AddChildToVerticalBox(AnswerSize);
    AnswerSlot->SetHorizontalAlignment(HAlign_Right);
    AnswerSlot->SetPadding(FMargin(0, 0, 0, 8));
    Answer = WidgetTree->ConstructWidget<UBorder>();
    Answer->SetBrush(FSlateRoundedBoxBrush(TwinPalette::CardBg(), 8.f, TwinPalette::Line(), 1.f));
    Answer->SetPadding(FMargin(12, 9));
    AnswerSize->AddChild(Answer);
    AnswerScroll = WidgetTree->ConstructWidget<UScrollBox>();
    AnswerScroll->SetScrollbarThickness(FVector2D(3, 3));
    Answer->AddChild(AnswerScroll);
    AskedText = Text(FString(), 10);
    AskedText->SetColorAndOpacity(TwinPalette::TextSub());
    AskedText->SetWrapTextAt(AnswerTextWidth);
    AskedText->SetWrappingPolicy(ETextWrappingPolicy::AllowPerCharacterWrapping);
    CastChecked<UScrollBoxSlot>(AnswerScroll->AddChild(AskedText))->SetPadding(FMargin(0, 0, 0, 4));
    AnswerText = Text(FString(), 12);
    AnswerText->SetWrapTextAt(AnswerTextWidth);
    AnswerText->SetWrappingPolicy(ETextWrappingPolicy::AllowPerCharacterWrapping);
    AnswerScroll->AddChild(AnswerText);

    UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>();
    Row->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
    Root->AddChildToVerticalBox(Row)->SetHorizontalAlignment(HAlign_Right);

    // 한 줄 질문창
    Bar = WidgetTree->ConstructWidget<USizeBox>();
    Bar->SetWidthOverride(BarWidth);
    Bar->SetHeightOverride(ChatButtonSize);
    Row->AddChildToHorizontalBox(Bar)->SetPadding(FMargin(0, 0, 8, 0));
    UBorder* Pill = WidgetTree->ConstructWidget<UBorder>();
    Pill->SetBrush(FSlateRoundedBoxBrush(TwinPalette::CardBg(), ChatButtonSize * .5f, TwinPalette::Accent(), 1.f));
    Pill->SetPadding(FMargin(10, 6, 7, 6));
    Bar->AddChild(Pill);
    UHorizontalBox* PillRow = WidgetTree->ConstructWidget<UHorizontalBox>();
    Pill->AddChild(PillRow);

    Input = WidgetTree->ConstructWidget<UEditableTextBox>();
    FEditableTextBoxStyle Style = Input->WidgetStyle;
    const FSlateRoundedBoxBrush Clear(FLinearColor::Transparent, 0.f);
    Style.SetBackgroundImageNormal(Clear);
    Style.SetBackgroundImageHovered(Clear);
    Style.SetBackgroundImageFocused(Clear);
    Style.SetBackgroundImageReadOnly(Clear);
    Style.SetForegroundColor(TwinPalette::Text());
    Style.SetFocusedForegroundColor(TwinPalette::Text());
    Style.SetPadding(FMargin(6, 4));
    Style.SetFont(Text(FString(), 12)->GetFont());
    Input->WidgetStyle = Style;
    Input->SetHintText(FText::FromString(TEXT("예: 2번 주문 어떻게 됐어?")));
    Input->SetClearKeyboardFocusOnCommit(false);   // 보낸 뒤 바로 이어서 쓸 수 있게
    Input->OnTextCommitted.AddDynamic(this, &UTwinChatWidget::InputCommitted);
    UHorizontalBoxSlot* InputSlot = PillRow->AddChildToHorizontalBox(Input);
    InputSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
    InputSlot->SetVerticalAlignment(VAlign_Center);

    USizeBox* SendSize = WidgetTree->ConstructWidget<USizeBox>();
    SendSize->SetWidthOverride(48);
    PillRow->AddChildToHorizontalBox(SendSize)->SetPadding(FMargin(6, 0, 0, 0));
    SendButton = WidgetTree->ConstructWidget<UButton>();
    SendButton->SetStyle(FilledButton(16.f));
    SendButton->OnClicked.AddDynamic(this, &UTwinChatWidget::SendClicked);
    SendSize->AddChild(SendButton);
    UTextBlock* SendLabel = Text(TEXT("전송"), 12, true);
    SendLabel->SetColorAndOpacity(FLinearColor::White);
    SendButton->AddChild(SendLabel);
    CenterContent(SendLabel);

    // 여닫는 둥근 버튼
    USizeBox* ToggleSize = WidgetTree->ConstructWidget<USizeBox>();
    ToggleSize->SetWidthOverride(ChatButtonSize);
    ToggleSize->SetHeightOverride(ChatButtonSize);
    Row->AddChildToHorizontalBox(ToggleSize);
    ToggleButton = WidgetTree->ConstructWidget<UButton>();
    ToggleButton->SetStyle(FilledButton(ChatButtonSize * .5f));
    ToggleButton->OnClicked.AddDynamic(this, &UTwinChatWidget::ToggleClicked);
    ToggleSize->AddChild(ToggleButton);
    UOverlay* Icons = WidgetTree->ConstructWidget<UOverlay>();
    Icons->SetVisibility(ESlateVisibility::HitTestInvisible);   // 클릭은 버튼이 받는다
    ToggleButton->AddChild(Icons);
    CenterContent(Icons);

    // 로봇 얼굴 (30x30 칸): 안테나, 귀, 머리, 눈, 입
    const FLinearColor White = FLinearColor::White, Ink = TwinPalette::AccentText();
    UCanvasPanel* Bot = MakeIcon(Icons);
    AddShape(Bot, FVector2D(12.5, 1), FVector2D(5, 5), 2.5f, White);
    AddShape(Bot, FVector2D(14, 5), FVector2D(2, 5), 0.f, White);
    AddShape(Bot, FVector2D(0, 14), FVector2D(3, 8), 1.5f, White);
    AddShape(Bot, FVector2D(27, 14), FVector2D(3, 8), 1.5f, White);
    AddShape(Bot, FVector2D(4, 9), FVector2D(22, 18), 6.f, White);
    AddShape(Bot, FVector2D(9, 14), FVector2D(4, 5), 2.f, Ink);
    AddShape(Bot, FVector2D(17, 14), FVector2D(4, 5), 2.f, Ink);
    AddShape(Bot, FVector2D(11, 22), FVector2D(8, 2), 1.f, Ink);
    BotIcon = Bot;

    UCanvasPanel* Close = MakeIcon(Icons);
    AddShape(Close, FVector2D(4, 13.5), FVector2D(22, 3), 1.5f, White, 45.f);
    AddShape(Close, FVector2D(4, 13.5), FVector2D(22, 3), 1.5f, White, -45.f);
    CloseIcon = Close;

    SetOpen(false);
    HideAnswer();
}

void UTwinChatWidget::NativeConstruct()
{
    Super::NativeConstruct();
    if (UTwinChatSubsystem* Chat = GetChat())
    {
        Chat->OnChanged.RemoveAll(this);
        Chat->OnChanged.AddUObject(this, &UTwinChatWidget::Refresh);
        SendButton->SetIsEnabled(!Chat->IsWaiting());
    }
}

void UTwinChatWidget::NativeDestruct()
{
    if (UTwinChatSubsystem* Chat = GetChat()) Chat->OnChanged.RemoveAll(this);
    Super::NativeDestruct();
}

UTwinChatSubsystem* UTwinChatWidget::GetChat() const
{
    const UGameInstance* GI = GetGameInstance();
    return GI ? GI->GetSubsystem<UTwinChatSubsystem>() : nullptr;
}

// ---------------- 자리 ----------------

void UTwinChatWidget::Dock(UTwinPanelWidget* Root, UCanvasPanelSlot* InSlot)
{
    DockRoot = Root;
    DockSlot = InSlot;
    RightGap = TargetGap();
    PlaceDock();
}

float UTwinChatWidget::TargetGap() const
{
    const UTwinPanelWidget* Root = DockRoot.Get();
    return Root && Root->GetRightCardVisibility() == ESlateVisibility::Collapsed ? GapDockClosed : GapDockOpen;
}

void UTwinChatWidget::PlaceDock()
{
    if (!DockSlot) return;
    // 오른쪽 아래를 기준으로 내용만큼만 차지한다
    DockSlot->SetAnchors(FAnchors(1, 1));
    DockSlot->SetAlignment(FVector2D(1, 1));
    DockSlot->SetAutoSize(true);
    DockSlot->SetPosition(FVector2D(-RightGap, -ChatBottom));
}

void UTwinChatWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
    Super::NativeTick(MyGeometry, InDeltaTime);
    const UTwinChatSubsystem* Chat = GetChat();
    if (Answer->IsVisible() && !Answer->IsHovered() && !(Chat && Chat->IsWaiting()))   // 읽는 중이면 그대로 둔다
    {
        AnswerLeft -= InDeltaTime;
        if (AnswerLeft <= 0.0f) HideAnswer();
        else Answer->SetRenderOpacity(FMath::Min(1.0f, AnswerLeft / FadeSeconds));
    }

    const float Target = TargetGap();
    if (RightGap == Target) return;
    RightGap = FMath::FInterpTo(RightGap, Target, InDeltaTime, 14.0f);
    if (FMath::IsNearlyEqual(RightGap, Target, 0.5f)) RightGap = Target;
    PlaceDock();
}

// ---------------- 입력 ----------------

FReply UTwinChatWidget::NativeOnPreviewKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
    // 입력칸이 Esc를 먼저 써 버리므로 그 전에 받는다
    if (InKeyEvent.GetKey() == EKeys::Escape && bOpen)
    {
        SetOpen(false);
        return FReply::Handled();
    }
    return Super::NativeOnPreviewKeyDown(InGeometry, InKeyEvent);
}

FReply UTwinChatWidget::NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
    // 여기서 끝내야 글에 쓴 1~4가 카메라 전환으로 새지 않는다
    return FReply::Handled();
}

FReply UTwinChatWidget::NativeOnMouseWheel(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
    return FReply::Handled();
}

void UTwinChatWidget::ToggleClicked() { SetOpen(!bOpen); }
void UTwinChatWidget::SendClicked() { Submit(); }
void UTwinChatWidget::InputCommitted(const FText& Value, ETextCommit::Type Method)
{
    if (Method == ETextCommit::OnEnter) Submit();
}

void UTwinChatWidget::SetOpen(bool bNewOpen)
{
    const bool bWasOpen = bOpen;
    bOpen = bNewOpen;
    Bar->SetVisibility(bOpen ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
    BotIcon->SetVisibility(bOpen ? ESlateVisibility::Hidden : ESlateVisibility::HitTestInvisible);
    CloseIcon->SetVisibility(bOpen ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden);
    if (bOpen)
    {
        ShowAnswer();   // 지나간 답을 다시 볼 수 있게
        Input->SetKeyboardFocus();
    }
    else if (bWasOpen)
    {
        HideAnswer();
        UWidgetBlueprintLibrary::SetFocusToGameViewport();   // 카메라 단축키가 다시 바로 먹게
    }
}

void UTwinChatWidget::Submit()
{
    UTwinChatSubsystem* Chat = GetChat();
    if (Chat && Chat->Send(Input->GetText().ToString())) Input->SetText(FText::GetEmpty());
    Input->SetKeyboardFocus();
}

// ---------------- 그리기 ----------------

UCanvasPanel* UTwinChatWidget::MakeIcon(UOverlay* Parent)
{
    USizeBox* Box = WidgetTree->ConstructWidget<USizeBox>();
    Box->SetWidthOverride(ChatIconSize);
    Box->SetHeightOverride(ChatIconSize);
    UCanvasPanel* Icon = WidgetTree->ConstructWidget<UCanvasPanel>();
    Box->AddChild(Icon);
    Parent->AddChildToOverlay(Box);
    return Icon;
}

void UTwinChatWidget::AddShape(UCanvasPanel* Icon, FVector2D Pos, FVector2D Size, float Radius, const FLinearColor& Color, float Angle)
{
    UBorder* Shape = WidgetTree->ConstructWidget<UBorder>();
    Shape->SetBrush(FSlateRoundedBoxBrush(Color, Radius));
    Shape->SetPadding(FMargin(0));
    Shape->SetRenderTransformAngle(Angle);
    UCanvasPanelSlot* S = Icon->AddChildToCanvas(Shape);
    S->SetPosition(Pos);
    S->SetSize(Size);
}

void UTwinChatWidget::ShowAnswer()
{
    const UTwinChatSubsystem* Chat = GetChat();
    if (!Chat || Chat->GetMessages().IsEmpty()) return;
    const TArray<FTwinChatMessage>& Messages = Chat->GetMessages();
    const int32 Asked = Messages.FindLastByPredicate([](const FTwinChatMessage& M) { return M.Role == ETwinChatRole::User; });
    AskedText->SetText(FText::FromString(Asked == INDEX_NONE ? FString() : Messages[Asked].Text));

    const FTwinChatMessage& Last = Messages.Last();
    const bool bWaiting = Last.Role == ETwinChatRole::User;
    const FString Shown = bWaiting ? FString(TEXT("답변을 기다리는 중…")) : Last.Text;
    AnswerText->SetText(FText::FromString(Shown));
    AnswerText->SetColorAndOpacity(bWaiting ? TwinPalette::TextSub()
        : Last.Role == ETwinChatRole::Notice ? TwinPalette::WarnText() : TwinPalette::Text());
    AnswerScroll->ScrollToStart();
    AnswerLeft = ReadSeconds(Shown);
    Answer->SetRenderOpacity(1.0f);
    Answer->SetVisibility(ESlateVisibility::Visible);
}

void UTwinChatWidget::HideAnswer()
{
    Answer->SetVisibility(ESlateVisibility::Collapsed);
}

void UTwinChatWidget::Refresh()
{
    const UTwinChatSubsystem* Chat = GetChat();
    if (!Chat) return;
    SendButton->SetIsEnabled(!Chat->IsWaiting());
    ShowAnswer();   // 질문창을 닫은 뒤에 온 답도 보여 준다
}
