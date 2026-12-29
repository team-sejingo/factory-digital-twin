#pragma once
#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "HttpFwd.h"
#include "TwinChatSubsystem.generated.h"

enum class ETwinChatRole : uint8 { User, Bot, Notice };   // Notice = 서버·AI·DB가 답하지 못함
struct FTwinChatMessage
{
    ETwinChatRole Role = ETwinChatRole::User;
    FString Text;
};

// 챗봇 대화와 서버 통신. 화면(UTwinChatWidget)은 여기만 본다.
// - Spring POST {BaseUrl}/ask 로 {"q":"질문"} 을 보내고 answer를 그대로 보여 준다
// - 주소는 FactoryApiSubsystem의 BaseUrl을 같이 쓴다 (DefaultGame.ini)
// - 그쪽 bEnabled가 False(Mock)면 보내지 않고 안내만 한다
UCLASS()
class FACTORYTWIN_API UTwinChatSubsystem : public UGameInstanceSubsystem
{
    GENERATED_BODY()
public:
    virtual void Deinitialize() override;

    // 보냈으면 true. 빈 글, 200자 넘는 글, 답을 기다리는 중이면 false
    bool Send(const FString& Text);
    bool IsWaiting() const { return bWaiting; }
    const TArray<FTwinChatMessage>& GetMessages() const { return Messages; }

    FSimpleMulticastDelegate OnChanged;   // 대화나 기다림 상태가 바뀜
private:
    TArray<FTwinChatMessage> Messages;
    bool bWaiting = false;
    FHttpRequestPtr Pending;

    void AddMessage(ETwinChatRole Role, const FString& Text);
    void HandleReply(FHttpRequestPtr Request, FHttpResponsePtr Response, bool bOk);
};
