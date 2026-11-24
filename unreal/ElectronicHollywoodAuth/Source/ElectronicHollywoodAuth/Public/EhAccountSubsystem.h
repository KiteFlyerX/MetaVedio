#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "EhAccountSubsystem.generated.h"

USTRUCT(BlueprintType)
struct FEhPrivateAssetDraft
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly, Category="Electronic Hollywood")
    FString Id;

    UPROPERTY(BlueprintReadOnly, Category="Electronic Hollywood")
    FString Name;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FEhDraftsLoaded, const TArray<FEhPrivateAssetDraft>&, Drafts);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FEhAccountError, const FText&, Error);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FEhLoginRequired);

UCLASS()
class ELECTRONICHOLLYWOODAUTH_API UEhAccountSubsystem : public UGameInstanceSubsystem
{
    GENERATED_BODY()

public:
    UFUNCTION(BlueprintCallable, Category="Electronic Hollywood")
    void SignIn(const FString& PersonalAccessToken, int32 LocalApiPort = 4000);

    UFUNCTION(BlueprintCallable, Category="Electronic Hollywood")
    void RefreshPrivateAssetDrafts();

    UFUNCTION(BlueprintCallable, Category="Electronic Hollywood")
    void SignOut();

    UPROPERTY(BlueprintAssignable, Category="Electronic Hollywood")
    FEhDraftsLoaded OnDraftsLoaded;

    UPROPERTY(BlueprintAssignable, Category="Electronic Hollywood")
    FEhAccountError OnError;

    UPROPERTY(BlueprintAssignable, Category="Electronic Hollywood")
    FEhLoginRequired OnLoginRequired;

private:
    FString Token;
    int32 ApiPort = 4000;
    uint64 RequestVersion = 0;
};
