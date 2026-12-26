// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameplayTagContainer.h"
#include "LSStatComponent.generated.h"

// 체력 변경 브로드캐스트 (NewCurrent, NewMax)
DECLARE_MULTICAST_DELEGATE_TwoParams(FOnHealthChanged, int32, int32);

// 사망 브로드캐스트
DECLARE_MULTICAST_DELEGATE(FOnStatDeath);


UCLASS( ClassGroup=(Custom), meta=(BlueprintSpawnableComponent) )
class LASTSTAND_API ULSStatComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	ULSStatComponent();

	void InitializeStatByEnemyData(FName EnemyName);

	// 데미지 적용 (서버 권위) — 체력 감소/클램프/사망 처리
	// DamageCauser: 데미지를 넣은 액터 (추후 어그로/타겟 선정용, null 허용)
	void ApplyDamage(int32 Damage, AActor* DamageCauser);

	// 받은 데미지를 계산하고 데미지 UI 이벤트를 브로드캐스트 (로컬 예측용)
	void CalculateDamage(int32 RawDamage);

	// 상태 태그 효과를 반영한 최종 데미지 (서버 적용/로컬 예측 공용)
	int32 GetFinalDamage(int32 RawDamage) const;

	// 상태 태그 추가/제거 (서버 전용, 클라는 복제로 수신)
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Stat")
	void AddStatusTag(FGameplayTag Tag);

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Stat")
	void RemoveStatusTag(FGameplayTag Tag);

	UFUNCTION(BlueprintPure, Category = "Stat")
	bool HasStatusTag(FGameplayTag Tag) const { return StatusTags.HasTag(Tag); }

	int32 GetMaxHealth() const { return MaxHealth; }
	int32 GetCurrentHealth() const { return CurrentHealth; }
	int32 GetAttackDamage() const { return AttackDamage; }

	// 서버: 누적 데미지가 가장 큰 유효 주체 반환 (없거나 모두 파괴됐으면 nullptr)
	AActor* GetTopDamageCauser() const;

	// 체력 변경 시 브로드캐스트 (UI/AI 연동)
	FOnHealthChanged OnHealthChanged;

	// 사망 시 브로드캐스트 (사망 후속 처리 훅)
	FOnStatDeath OnDeath;

protected:
	virtual void BeginPlay() override;

	void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UFUNCTION()
	void OnRep_CurrentHealth();

	// 로컬 플레이어 소유 폰일 때만 UI HealthEvent로 현재/최대 체력 전파 (HUD 소유 클라)
	void BroadcastHealthToUI();

	UPROPERTY(ReplicatedUsing = OnRep_CurrentHealth)
	int32 CurrentHealth = 100;

	UPROPERTY(Replicated)
	int32 MaxHealth = 100;

	UPROPERTY(Replicated)
	int32 AttackDamage = 0;

	// 데미지 계산에 영향을 주는 상태 태그 (에디터에서 지정하면 시작부터 적용)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Replicated, Category = "Stat", meta = (Categories = "State"))
	FGameplayTagContainer StatusTags;

	// 서버: 데미지 주체별 누적 데미지 (주체 파괴 대비 약참조)
	TMap<TWeakObjectPtr<AActor>, int32> DamageCauserMap;
};
