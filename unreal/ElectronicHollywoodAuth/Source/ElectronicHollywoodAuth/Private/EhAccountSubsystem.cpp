#include "EhAccountSubsystem.h"

#include "Dom/JsonObject.h"
#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Modules/ModuleManager.h"
#include "Serialization/JsonSerializer.h"

IMPLEMENT_MODULE(FDefaultModuleImpl, ElectronicHollywoodAuth)

#define LOCTEXT_NAMESPACE "ElectronicHollywoodAuth"

void UEhAccountSubsystem::SignIn(const FString& PersonalAccessToken, int32 LocalApiPort)
{
    SignOut();
    const FString Candidate = PersonalAccessToken.TrimStartAndEnd();
    if (!Candidate.StartsWith(TEXT("ehu_"), ESearchCase::CaseSensitive) || Candidate.Len() != 47 ||
        LocalApiPort < 1 || LocalApiPort > 65535)
    {
        OnError.Broadcast(LOCTEXT("InvalidLogin", "Enter a valid UE personal access token and local API port."));
        OnLoginRequired.Broadcast();
        return;
    }
    for (int32 Index = 4; Index < Candidate.Len(); ++Index)
    {
        const TCHAR Character = Candidate[Index];
        if (!((Character >= 'a' && Character <= 'z') || (Character >= 'A' && Character <= 'Z') ||
              (Character >= '0' && Character <= '9') || Character == '_' || Character == '-'))
        {
            OnError.Broadcast(LOCTEXT("InvalidToken", "Enter a valid UE personal access token."));
            OnLoginRequired.Broadcast();
            return;
        }
    }
    Token = Candidate;
    ApiPort = LocalApiPort;
    RefreshPrivateAssetDrafts();
}

void UEhAccountSubsystem::SignOut()
{
    ++RequestVersion;
    Token.Reset();
    OnDraftsLoaded.Broadcast(TArray<FEhPrivateAssetDraft>());
}

void UEhAccountSubsystem::RefreshPrivateAssetDrafts()
{
    if (Token.IsEmpty())
    {
        OnLoginRequired.Broadcast();
        return;
    }

    const uint64 Version = ++RequestVersion;
    const TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = FHttpModule::Get().CreateRequest();
    Request->SetURL(FString::Printf(TEXT("http://localhost:%d/ue/private-asset-drafts"), ApiPort));
    Request->SetVerb(TEXT("GET"));
    Request->SetHeader(TEXT("Authorization"), TEXT("Bearer ") + Token);
    Request->SetHeader(TEXT("Accept"), TEXT("application/json"));
    Request->SetTimeout(10.0f);
    Request->OnProcessRequestComplete().BindWeakLambda(this,
        [this, Version](FHttpRequestPtr, FHttpResponsePtr Response, bool bConnected)
        {
            if (Version != RequestVersion)
            {
                return;
            }
            if (bConnected && Response.IsValid() && Response->GetResponseCode() == 401)
            {
                SignOut();
                OnError.Broadcast(LOCTEXT("ExpiredLogin", "Your session ended. Generate a new token and sign in again."));
                OnLoginRequired.Broadcast();
                return;
            }
            if (!bConnected || !Response.IsValid() || Response->GetResponseCode() != 200)
            {
                OnError.Broadcast(LOCTEXT("RequestFailed", "Could not load private asset drafts. Check the local API."));
                return;
            }

            TArray<TSharedPtr<FJsonValue>> Items;
            if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Response->GetContentAsString()), Items))
            {
                OnError.Broadcast(LOCTEXT("InvalidResponse", "The local API returned an invalid response."));
                return;
            }

            TArray<FEhPrivateAssetDraft> Drafts;
            for (const TSharedPtr<FJsonValue>& Item : Items)
            {
                const TSharedPtr<FJsonObject>* Object = nullptr;
                FEhPrivateAssetDraft Draft;
                if (!Item.IsValid() || !Item->TryGetObject(Object) || !Object || !Object->IsValid() ||
                    !(*Object)->TryGetStringField(TEXT("id"), Draft.Id) ||
                    !(*Object)->TryGetStringField(TEXT("name"), Draft.Name))
                {
                    OnError.Broadcast(LOCTEXT("InvalidDraft", "The local API returned an invalid asset draft."));
                    return;
                }
                Drafts.Add(MoveTemp(Draft));
            }
            OnDraftsLoaded.Broadcast(Drafts);
        });
    if (!Request->ProcessRequest())
    {
        OnError.Broadcast(LOCTEXT("StartFailed", "Could not connect to the local API."));
    }
}

#undef LOCTEXT_NAMESPACE
