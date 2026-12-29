#include "TwinChatSubsystem.h"
#include "FactoryApiSubsystem.h"
#include "Engine/GameInstance.h"
#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

namespace
{
    constexpr int32 MaxMessages = 100;
    constexpr int32 MaxQuestionLength = 200;
    // LLM이 답을 쓰는 시간이 있어 /state(1초)나 주문(3초)보다 길게 따로 둔다
    constexpr float AskTimeoutSeconds = 15.0f;

    FString MakeBody(const FString& Question)
    {
        FString Out;
        const auto Writer = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Out);
        Writer->WriteObjectStart();
        Writer->WriteValue(TEXT("q"), Question);
        Writer->WriteObjectEnd();
        Writer->Close();
        return Out;
    }
    // intent·params·rows는 참고용이라 읽지 않는다
    bool ReadAnswer(const FString& Body, FString& OutStatus, FString& OutAnswer)
    {
        TSharedPtr<FJsonObject> Root;
        const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Body);
        if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid()) return false;
        Root->TryGetStringField(TEXT("status"), OutStatus);
        return Root->TryGetStringField(TEXT("answer"), OutAnswer) && !OutAnswer.IsEmpty();
    }
}

void UTwinChatSubsystem::Deinitialize()
{
    if (Pending.IsValid())
    {
        Pending->OnProcessRequestComplete().Unbind();
        Pending->CancelRequest();
        Pending.Reset();
    }
    Super::Deinitialize();
}

bool UTwinChatSubsystem::Send(const FString& Text)
{
    const FString Question = Text.TrimStartAndEnd();
    if (bWaiting || Question.IsEmpty()) return false;

    if (Question.Len() > MaxQuestionLength)
    {
        AddMessage(ETwinChatRole::User, Question.Left(30) + TEXT("…"));
        AddMessage(ETwinChatRole::Notice, TEXT("질문을 200자 안으로 적어 주세요."));
        OnChanged.Broadcast();
        return false;   // 쓴 글은 입력칸에 남겨 고칠 수 있게
    }

    AddMessage(ETwinChatRole::User, Question);
    const UFactoryApiSubsystem* Api = GetGameInstance()->GetSubsystem<UFactoryApiSubsystem>();
    if (!Api || !Api->IsEnabled())
    {
        AddMessage(ETwinChatRole::Notice, TEXT("Mock 모드에서는 답할 수 없습니다. 서버에 연결해 주세요."));
        OnChanged.Broadcast();
        return true;
    }

    const TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = FHttpModule::Get().CreateRequest();
    Request->SetURL(Api->BaseUrl + TEXT("/ask"));
    Request->SetVerb(TEXT("POST"));
    Request->SetHeader(TEXT("Content-Type"), TEXT("application/json"));
    Request->SetHeader(TEXT("Accept"), TEXT("application/json"));
    Request->SetContentAsString(MakeBody(Question));
    Request->SetTimeout(AskTimeoutSeconds);
    Request->OnProcessRequestComplete().BindUObject(this, &UTwinChatSubsystem::HandleReply);
    Pending = Request;
    bWaiting = true;
    OnChanged.Broadcast();
    Request->ProcessRequest();   // 시작에 실패해도 HandleReply가 bOk=false로 온다
    return true;
}

void UTwinChatSubsystem::HandleReply(FHttpRequestPtr Request, FHttpResponsePtr Response, bool bOk)
{
    Pending.Reset();
    bWaiting = false;
    FString Status, Answer;
    // 약속: 못 알아들었거나 AI·DB가 꺼져도 200으로 온다. 200이 아니면 Spring이 꺼진 것
    if (!bOk || !Response.IsValid() || Response->GetResponseCode() != EHttpResponseCodes::Ok)
        AddMessage(ETwinChatRole::Notice, TEXT("서버가 응답하지 않습니다."));
    else if (!ReadAnswer(Response->GetContentAsString(), Status, Answer))
        AddMessage(ETwinChatRole::Notice, TEXT("서버의 답을 읽지 못했습니다."));
    else
        AddMessage(Status == TEXT("LLM_DOWN") || Status == TEXT("DB_DOWN") ? ETwinChatRole::Notice : ETwinChatRole::Bot, Answer);
    OnChanged.Broadcast();
}

void UTwinChatSubsystem::AddMessage(ETwinChatRole Role, const FString& Text)
{
    Messages.Add({Role, Text});
    if (Messages.Num() > MaxMessages) Messages.RemoveAt(0, Messages.Num() - MaxMessages);
}
